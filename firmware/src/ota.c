// Firmware update from the web page, A/B slots with automatic rollback (see ota.h).
#include "ota.h"

#include <stdio.h>
#include <string.h>

#include "boot/picobin.h"
#include "boot/picoboot_constants.h"
#include "boot/uf2.h"
#include "config.h"
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "hardware/structs/powman.h"
#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/error.h"
#include "pico/flash.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "pt_data.h"   // generated from partition_table.json (pt_embed.cmake)

#ifndef BC250_FW_VERSION
#define BC250_FW_VERSION "v?"
#endif

// Present in every firmware that can take web updates: an uploaded file without it is refused, so an update can
// never install a firmware that can't be updated the same way again.
static const char ota_marker[] = "BC250-POWER-WEB-UPDATE-1";
// v12.6: a firmware with this in it leaves the console on when the Pico restarts into it (main.c, KEEP_MARK)
static const char live_marker[] = "BC250-POWER-KEEPS-CONSOLE-ON-1";

// Update state across the restart. v12.6: in POWMAN scratch 0 (main.c uses 1-2), cleared only by a power cut. Up to v12.5 it was
// in watchdog scratch 3, which the bootrom overwrites on its way into an update: every page update was taken for a USB
// install and kept without its trial.
#define OTA_MARK             powman_hw->scratch[0]
#define OTA_PENDING_MAGIC    0x0DA70001u   // restarting into an update
#define OTA_TRIAL_MAGIC      0x0DA70002u   // the update is running, not kept yet
#define OTA_SLOTS_MAGIC      0x0DA70003u   // the two firmware slots were just set up (ota_setup_slots)
#define OTA_ROLLBACK_MAGIC   0x0DA70004u   // v11: restarting into the previous firmware ("go back")

static int8_t boot_part = -1;    // partition (slot) we booted from: 0 = A, 1 = B, -1 = no partition table
static bool trial;               // bootrom: this firmware is on trial (buy pending)
static bool usb_install;         // ... but it was copied over USB, not sent from the page: keep it at once
static bool just_updated;
static char staged[16];          // v12.6: version of the firmware waiting in the other slot, "" = none
static char msg[120];            // result of the last update, shown on the page
// v11: the firmware in the other slot (the one from before the last update), see "go back" at the end
static struct {
    bool checked, ok, trial, ha;
    uint16_t major, minor;
    uint32_t off, size;
} prev;
static __attribute__((aligned(4))) uint8_t workarea[4096];

static char slot_name(int p) { return p == 0 ? 'A' : p == 1 ? 'B' : '-'; }

// Flash location of partition idx
static bool partition_range(int idx, uint32_t* off, uint32_t* size) {
    uint32_t buf[3];
    int rc = rom_get_partition_table_info(buf, 3, PT_INFO_PARTITION_LOCATION_AND_FLAGS | PT_INFO_SINGLE_PARTITION |
                                                      ((uint32_t)idx << 24));
    if (rc != 3) return false;
    uint32_t first = (buf[1] & PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_BITS) >> PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_LSB;
    uint32_t last = (buf[1] & PICOBIN_PARTITION_LOCATION_LAST_SECTOR_BITS) >> PICOBIN_PARTITION_LOCATION_LAST_SECTOR_LSB;
    *off = first * FLASH_SECTOR_SIZE;
    *size = (last + 1 - first) * FLASH_SECTOR_SIZE;
    return true;
}

// ---- flash writes (interrupts off while the flash is busy, as for the settings)
typedef struct {
    uint32_t off;
    const uint8_t* data;
    uint32_t len;
    bool erase;
} fop_t;

static void fop_fn(void* p) {
    fop_t* f = p;
    if (f->erase) flash_range_erase(f->off, f->len);
    else flash_range_program(f->off, f->data, f->len);
}

static bool flash_erase(uint32_t off, uint32_t len) {
    fop_t f = {off, NULL, len, true};
    return flash_safe_execute(fop_fn, &f, 1000) == PICO_OK;
}

static bool flash_prog(uint32_t off, const uint8_t* d, uint32_t len) {
    fop_t f = {off, d, len, false};
    return flash_safe_execute(fop_fn, &f, 1000) == PICO_OK;
}

// ================================================================== boot: trial, buy, rollback
void ota_boot_init(void) {
    boot_info_t bi;
    if (rom_get_boot_info(&bi)) {
        boot_part = bi.partition;
        trial = (bi.tbyb_and_update_info & BOOT_TBYB_AND_UPDATE_FLAG_BUY_PENDING) != 0;
    }
    if (boot_part > 1) boot_part = -1;   // not an A/B slot
    rom_load_partition_table(workarea, sizeof(workarea), false);   // after a watchdog start it isn't loaded yet
    uint32_t s = OTA_MARK;

    if (boot_part >= 0)
        printf("bc250: firmware %s in slot %c (web update ready)\n", BC250_FW_VERSION, slot_name(boot_part));
    else
        printf("bc250: firmware %s, old flash layout - web update needs one USB update first (README: Flash it)\n",
               BC250_FW_VERSION);

    if (trial && s != OTA_PENDING_MAGIC) {
        // Copied onto the Pico over USB (BOOTSEL). Keep it right away: people unplug the Pico soon after copying,
        // and a firmware still on trial would not start at the next power-up.
        usb_install = true;
        printf("bc250: firmware %s installed over USB\n", BC250_FW_VERSION);
    } else if (trial) {
        just_updated = true;
        printf("bc250: update: firmware %s started on trial - kept once Bluetooth runs (%lu s), otherwise the Pico "
               "goes back to the old firmware\n", BC250_FW_VERSION, (unsigned long)(OTA_BUY_AFTER_MS / 1000));
        snprintf(msg, sizeof(msg), "Starting %s…", BC250_FW_VERSION);
        OTA_MARK = OTA_TRIAL_MAGIC;
        return;
    }
    if (s == OTA_SLOTS_MAGIC && boot_part >= 0) {
        just_updated = true;
        printf("bc250: firmware slots set up - running from slot %c, updates from the page work now\n",
               slot_name(boot_part));
        snprintf(msg, sizeof(msg), "Firmware slots set up ✓ - updates from this page work now.");
    }
    if (s == OTA_ROLLBACK_MAGIC && boot_part >= 0) {
        just_updated = true;
        printf("bc250: went back to the previous firmware %s (slot %c)\n", BC250_FW_VERSION, slot_name(boot_part));
        snprintf(msg, sizeof(msg), "Went back to %s ✓", BC250_FW_VERSION);
    }
    if (s == OTA_PENDING_MAGIC || s == OTA_TRIAL_MAGIC) {
        just_updated = true;
        printf("bc250: update: the new firmware %s - back on %s (slot %c)\n",
               s == OTA_PENDING_MAGIC ? "did not start (rejected by the bootrom)" : "did not run properly",
               BC250_FW_VERSION, slot_name(boot_part));
        snprintf(msg, sizeof(msg), "The update didn't %s, so the Pico went back to %s.",
                 s == OTA_PENDING_MAGIC ? "start" : "run properly", BC250_FW_VERSION);
    }
    OTA_MARK = 0;
}

bool ota_just_updated(void) { return just_updated; }
bool ota_trial(void) { return trial; }

// After a buy: make sure this firmware is also the one a normal start picks (the bootrom prefers the higher
// version number; reinstalling the same version must not leave the older copy in charge).
static void keep_this_slot(void) {
    if (boot_part < 0) return;
    int pick = rom_pick_ab_partition(workarea, sizeof(workarea), 0, 0);
    if (pick < 0 || pick == boot_part) return;
    uint32_t off, size;
    if (!partition_range(pick, &off, &size)) return;
    printf("bc250: update: slot %c has an equal or newer version number - clearing it so %s stays\n", slot_name(pick),
           BC250_FW_VERSION);
    flash_erase(off, FLASH_SECTOR_SIZE);
    prev.checked = false;   // v11: the other slot changed
}

void ota_task(uint32_t t, bool bt_ready) {
    if (!trial) return;
    bool buy = boot_part < 0 /* no slots: nothing to go back to */ || usb_install || (t >= OTA_BUY_AFTER_MS && bt_ready);
    if (!buy) {
        if (t >= OTA_BUY_DEADLINE_MS) {
            printf("bc250: update: Bluetooth didn't start within %lu s - going back to the old firmware\n",
                   (unsigned long)(OTA_BUY_DEADLINE_MS / 1000));
            stdio_flush();
            app_before_restart();
            watchdog_reboot(0, 0, 10);   // normal start: the bootrom never picks an image still on trial
            while (true) tight_loop_contents();
        }
        return;
    }
    int rc = rom_explicit_buy(workarea, sizeof(workarea));
    trial = false;
    OTA_MARK = 0;
    if (rc) {
        printf("bc250: update: keeping the firmware failed (%d)\n", rc);
        snprintf(msg, sizeof(msg), "Updated to %s, but keeping it failed (%d) - it may go back on the next restart.",
                 BC250_FW_VERSION, rc);
        return;
    }
    printf("bc250: update: firmware %s %s - kept (slot %c)\n", BC250_FW_VERSION,
           usb_install ? "installed over USB" : "runs fine", slot_name(boot_part));
    if (!usb_install) snprintf(msg, sizeof(msg), "Updated to %s ✓", BC250_FW_VERSION);
    keep_this_slot();
}

// ================================================================== upload
static struct {
    bool active;
    uint32_t part_off, part_size;   // target slot in flash
    uint32_t len, got;              // file size, bytes received
    uint8_t blk[512];
    uint32_t fill;
    uint32_t nblocks, done;         // UF2 blocks of the RP2350 (Arm) firmware
    bool wrote, marker, live;
    uint8_t erased[(2048 * 1024 / FLASH_SECTOR_SIZE) / 8];
    uint8_t tail[sizeof(live_marker)];   // the longer of the two
    uint32_t tail_n;
    uint32_t last_pct;
} up;

static int up_fail(char* err, int en, const char* m) {
    snprintf(err, (size_t)en, "%s", m);
    snprintf(msg, sizeof(msg), "Update failed: %s", m);
    printf("bc250: update: failed - %s\n", m);
    ota_cancel();
    return -1;
}


void ota_cancel(void) {
    if (up.active && up.wrote) flash_erase(up.part_off, FLASH_SECTOR_SIZE);   // a partial image must never look bootable
    up.active = false;
}

int ota_begin(uint32_t len, char* err, int en) {
    if (up.active) return snprintf(err, (size_t)en, "another update is running"), -1;
    if (boot_part < 0)
        return snprintf(err, (size_t)en, "This Pico still has the old flash layout. Update it once over USB (README: "
                                         "Flash it), after that updates work from here."), -1;
    if (trial) return snprintf(err, (size_t)en, "the last update is still starting - try again in a minute"), -1;
    memset(&up, 0, sizeof(up));
    staged[0] = 0;   // v12.6: it is overwritten now
    prev.checked = false;
    resident_partition_t part;
    rom_flash_flush_cache();
    if (rom_get_uf2_target_partition(workarea, sizeof(workarea), RP2350_ARM_S_FAMILY_ID, &part) < 0)
        return snprintf(err, (size_t)en, "no free firmware slot found"), -1;
    uint32_t first = (part.permissions_and_location & PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_BITS) >>
                     PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_LSB;
    uint32_t last = (part.permissions_and_location & PICOBIN_PARTITION_LOCATION_LAST_SECTOR_BITS) >>
                    PICOBIN_PARTITION_LOCATION_LAST_SECTOR_LSB;
    up.part_off = first * FLASH_SECTOR_SIZE;
    up.part_size = (last + 1 - first) * FLASH_SECTOR_SIZE;
    uint32_t own_off, own_size;
    if (partition_range(boot_part, &own_off, &own_size) && own_off == up.part_off)
        return snprintf(err, (size_t)en, "the free slot is the running one - refusing"), -1;
    if (up.part_size > sizeof(up.erased) * 8 * FLASH_SECTOR_SIZE)
        return snprintf(err, (size_t)en, "firmware slot larger than expected"), -1;
    if (!len || len % 512 || len / 2 > up.part_size + 4096)
        return snprintf(err, (size_t)en, "that's not a firmware file (.uf2) for this Pico"), -1;
    up.len = len;
    up.active = true;
    printf("bc250: update: receiving %lu KB into slot %c\n", (unsigned long)(len / 1024), slot_name(1 - boot_part));
    snprintf(msg, sizeof(msg), "Receiving the update…");
    return 0;
}

static bool has_text(const uint8_t* d, uint32_t n, const char* text, uint32_t m) {
    for (uint32_t i = 0; i + m <= n; i++)
        if (d[i] == (uint8_t)text[0] && memcmp(d + i, text, m) == 0) return true;
    return false;
}

static void marker_scan(const uint8_t* d, uint32_t n) {
    uint8_t buf[sizeof(up.tail) + 256];
    uint32_t k = up.tail_n;
    memcpy(buf, up.tail, k);
    memcpy(buf + k, d, n);
    k += n;
    if (!up.marker) up.marker = has_text(buf, k, ota_marker, sizeof(ota_marker) - 1);
    if (!up.live) up.live = has_text(buf, k, live_marker, sizeof(live_marker) - 1);
    const uint32_t keep = sizeof(live_marker) - 2;
    up.tail_n = k < keep ? k : keep;
    memcpy(up.tail, buf + k - up.tail_n, up.tail_n);
}

static int block(char* err, int en) {
    const struct uf2_block* b = (const struct uf2_block*)up.blk;
    if (b->magic_start0 != UF2_MAGIC_START0 || b->magic_start1 != UF2_MAGIC_START1 || b->magic_end != UF2_MAGIC_END)
        return up_fail(err, en, "that's not a .uf2 firmware file (or it's damaged)");
    // Only the RP2350 Arm firmware itself is written; the file may also hold other blocks (e.g. the
    // "absolute" block picotool adds for chip erratum E10).
    if ((b->flags & UF2_FLAG_NOT_MAIN_FLASH) || !(b->flags & UF2_FLAG_FAMILY_ID_PRESENT) ||
        b->file_size != RP2350_ARM_S_FAMILY_ID)
        return 0;
    if (!up.nblocks) up.nblocks = b->num_blocks;
    if (b->block_no != up.done || b->num_blocks != up.nblocks) return up_fail(err, en, "the file is damaged (block order)");
    if (b->payload_size != 256 || (b->target_addr & 255)) return up_fail(err, en, "unexpected .uf2 layout");
    if (b->target_addr < XIP_BASE || b->target_addr - XIP_BASE + 256 > up.part_size)
        return up_fail(err, en, "the firmware doesn't fit the slot");
    uint32_t rel = b->target_addr - XIP_BASE;
    uint32_t sec = rel / FLASH_SECTOR_SIZE;
    if (!(up.erased[sec / 8] & (1u << (sec % 8)))) {
        if (!flash_erase(up.part_off + sec * FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE))
            return up_fail(err, en, "flash erase failed");
        up.erased[sec / 8] |= (uint8_t)(1u << (sec % 8));
    }
    up.wrote = true;
    if (!flash_prog(up.part_off + rel, b->data, 256)) return up_fail(err, en, "flash write failed");
    marker_scan(b->data, 256);
    up.done++;
    return 0;
}

int ota_write(const uint8_t* d, uint32_t n, char* err, int en) {
    if (!up.active) return snprintf(err, (size_t)en, "no update running"), -1;
    if (up.got + n > up.len) return up_fail(err, en, "more data than announced");
    up.got += n;
    while (n) {
        uint32_t take = sizeof(up.blk) - up.fill;
        if (take > n) take = n;
        memcpy(up.blk + up.fill, d, take);
        up.fill += take;
        d += take;
        n -= take;
        if (up.fill == sizeof(up.blk)) {
            up.fill = 0;
            if (block(err, en)) return -1;
        }
    }
    uint32_t pct = (uint32_t)((uint64_t)up.got * 100 / up.len);
    if (pct / 25 != up.last_pct / 25) printf("bc250: update: %lu %%\n", (unsigned long)pct);
    up.last_pct = pct;
    return 0;
}

int ota_end(char* m, int mn) {
    if (!up.active) return snprintf(m, (size_t)mn, "no update running"), -1;
    if (up.got != up.len || up.fill) return up_fail(m, mn, "the file arrived incomplete");
    if (!up.nblocks) return up_fail(m, mn, "this .uf2 isn't for the Pico 2 W (RP2350, Arm)");
    if (up.done != up.nblocks) return up_fail(m, mn, "the file is incomplete");
    if (!up.marker)
        return up_fail(m, mn, "this isn't BC-250 power controller firmware with web update (v9 or newer)");
    up.active = false;
    printf("bc250: update: %lu blocks written to slot %c\n", (unsigned long)up.done,
           slot_name(1 - boot_part));
    snprintf(m, (size_t)mn, "Firmware received. The Pico restarts into it now (about 20 s).");
    snprintf(msg, sizeof(msg), "Restarting into the update…");
    return 0;
}

bool ota_live(void) { return up.live; }

void ota_stage(const char* version) {
    snprintf(staged, sizeof(staged), "%s", version);
    printf("bc250: update: %s is ready - starts when the console goes off\n", staged);
    snprintf(msg, sizeof(msg), "The new firmware is ready. It starts when you turn the console off.");
}
bool ota_staged(void) { return staged[0] != 0; }

void ota_reboot(void) {
    OTA_MARK = OTA_PENDING_MAGIC;
    stdio_flush();
    app_before_restart();   // v12.6: a running console stays on
    rom_reboot(REBOOT2_FLAG_REBOOT_TYPE_FLASH_UPDATE, 100, XIP_BASE + up.part_off, 0);
    while (true) tight_loop_contents();
}

int ota_prev_json(char* b, int n);

int ota_status_json(char* b, int n) {
    // msg is ours (no quotes/backslashes in it)
    int k = snprintf(b, (size_t)n, "\"fw\":{\"version\":\"%s\",\"staged\":\"%s\",\"slot\":\"%c\",\"web_update\":%s,\"trial\":%s,\"busy\":%s,"
                                   "\"msg\":\"%s\",",
                     BC250_FW_VERSION, staged, slot_name(boot_part), boot_part >= 0 ? "true" : "false", trial ? "true" : "false",
                     up.active ? "true" : "false", msg);
    if (k > 0 && k < n - 1) k += ota_prev_json(b + k, n - k);   // v11
    if (k > 0 && k < n - 1) k += snprintf(b + k, (size_t)(n - k), "}");
    return k;
}

// ================================================================== one-time: set up the two slots (v9)
// A firmware copied over USB onto a Pico without slots lands at the start of flash (like v8). On its first start it
// copies itself into slot B, checks the copy, then writes the partition table over the start of flash and restarts:
// the Pico then runs from slot B, with A free for the next update. Settings / pairing keys (end of flash) stay.
// Only the last step (about 50 ms) can't be undone; power lost during it = copy the firmware over USB again.
extern char __flash_binary_end;
static uint8_t copy_buf[FLASH_SECTOR_SIZE];
static uint8_t pt_ram[PT_BLOCKS][256];
static uint32_t pt_off_ram[PT_BLOCKS];
static rom_reboot_fn reboot_rom;

// Runs from RAM with interrupts off: the start of flash (where this firmware's own code also is) is replaced,
// so nothing may run from flash any more. Ends with a restart.
static void __no_inline_not_in_flash_func(write_pt_and_restart)(void) {
    save_and_disable_interrupts();
    flash_range_erase(0, FLASH_SECTOR_SIZE);
    for (int i = 0; i < PT_BLOCKS; i++) flash_range_program(pt_off_ram[i], pt_ram[i], 256);
    reboot_rom(REBOOT2_FLAG_REBOOT_TYPE_NORMAL, 10, 0, 0);
    while (true) __asm volatile("wfi");
}

static void slots_skip(const char* why) {
    printf("bc250: slots: not set up - %s\n", why);
    snprintf(msg, sizeof(msg), "Firmware slots not set up: %s.", why);
}

void ota_setup_slots(void) {
    if (boot_part >= 0) return;   // already running from a slot
    // Running from the very start of flash? Then the start of flash (no address translation) holds exactly what this
    // firmware sees at its own start. Running from a slot, the start of flash holds the partition table instead.
    if (memcmp((const void*)XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE, (const void*)XIP_NOCACHE_NOALLOC_BASE,
               FLASH_SECTOR_SIZE) != 0) {
        slots_skip("not running from the start of flash");
        return;
    }
    uint32_t info[3];
    int rc = rom_get_partition_table_info(info, 3, PT_INFO_PT_INFO);
    printf("bc250: slots: none yet (boot %d, partition table info %d / 0x%lx)\n", boot_part, rc,
           rc >= 2 ? (unsigned long)info[1] : 0ul);
    // (no further check on that info: this firmware's own start is at the start of flash, so no partition table
    //  can be there)
    uint32_t size = (uint32_t)((uintptr_t)&__flash_binary_end - XIP_BASE) + 8192;   // + end block / margin
    size = (size + FLASH_SECTOR_SIZE - 1) & ~(FLASH_SECTOR_SIZE - 1);
    if (size > SLOT_B_SIZE || size > SLOT_B_OFFSET) {
        slots_skip("firmware too large for a slot");
        return;
    }
    if (trial) {   // keep this firmware first (the copy must be the kept version)
        if (rom_explicit_buy(workarea, sizeof(workarea))) {
            slots_skip("keeping the firmware failed");
            return;
        }
        trial = false;
    }
    printf("bc250: setting up the two firmware slots (one time, a few seconds) - copying %lu KB into slot B\n",
           (unsigned long)(size / 1024));
    const uint8_t* src = (const uint8_t*)XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE;
    const uint8_t* dst = src + SLOT_B_OFFSET;
    uint32_t erase = (size + 0xFFFFu) & ~0xFFFFu;   // whole 64 KB blocks (fast); slot B is 64 KB aligned
    if (erase > SLOT_B_SIZE) erase = size;
    if (!flash_erase(SLOT_B_OFFSET, erase)) {
        slots_skip("flash erase failed");
        return;
    }
    for (uint32_t off = 0; off < size; off += FLASH_SECTOR_SIZE) {
        memcpy(copy_buf, src + off, FLASH_SECTOR_SIZE);
        if (!flash_prog(SLOT_B_OFFSET + off, copy_buf, FLASH_SECTOR_SIZE)) {
            slots_skip("flash write failed");
            flash_erase(SLOT_B_OFFSET, FLASH_SECTOR_SIZE);
            return;
        }
        watchdog_update();
    }
    if (memcmp(dst, src, size) != 0) {
        slots_skip("the copy didn't match");
        flash_erase(SLOT_B_OFFSET, FLASH_SECTOR_SIZE);
        return;
    }
    printf("bc250: slots: copy checked - writing the partition table and restarting\n");
    for (int i = 0; i < PT_BLOCKS; i++) {
        memcpy(pt_ram[i], pt_data[i], 256);
        pt_off_ram[i] = pt_offset[i];
    }
    reboot_rom = (rom_reboot_fn)rom_func_lookup(ROM_FUNC_REBOOT);
    OTA_MARK = OTA_SLOTS_MAGIC;
    stdio_flush();
    sleep_ms(20);   // let the UART finish
    write_pt_and_restart();
}

// ================================================================== v11: go back to the previous firmware
// After an update the other slot still holds the firmware from before it (until the next update overwrites it).
// Going back: check that image (BC-250 firmware with web update, RP2350 Arm, kept = not on trial), then erase the
// first sector of the running slot - the bootrom finds no image there any more - and restart into the other slot.
// The newer firmware is gone after that; install it again from its .uf2 to return to it.


static bool find_in(const uint8_t* p, uint32_t n, const char* s) {
    size_t m = strlen(s);
    while (n >= m) {
        const uint8_t* h = memchr(p, s[0], n - m + 1);
        if (!h) return false;
        if (memcmp(h, s, m) == 0) return true;
        n -= (uint32_t)(h + 1 - p);
        p = h + 1;
    }
    return false;
}

static void prev_scan(void) {
    memset(&prev, 0, sizeof(prev));
    prev.checked = true;
    if (boot_part < 0 || !partition_range(1 - boot_part, &prev.off, &prev.size)) return;
    const uint8_t* s = (const uint8_t*)(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE + prev.off);
    const uint32_t* w = (const uint32_t*)s;
    const int words = FLASH_SECTOR_SIZE / 4;   // the first block must start in the first 4 KB
    int at = -1;
    for (int i = 0; i < words; i++)
        if (w[i] == PICOBIN_BLOCK_MARKER_START) { at = i; break; }
    if (at < 0) return;   // empty / erased slot
    // v12.1.1: follow the block loop and judge by its LAST image block, as the bootrom does. Our images have two: one
    // at the start and the hashed one at the end. Only the last one's trial flag is cleared when a firmware is kept;
    // up to v12.1.0 the first one was read here, so "go back" always said "never started properly".
    bool exe = false, ver = false;
    const int total = (int)(prev.size / 4);
    int b = at;
    for (int hops = 0; hops < 8; hops++) {
        if (b < 0 || b >= total - 4 || w[b] != PICOBIN_BLOCK_MARKER_START) return;   // damaged
        bool b_exe = false, b_trial = false, b_ver = false;
        uint16_t major = 0, minor = 0;
        int32_t link = 0;
        bool closed = false;
        int end = b + (int)(PICOBIN_MAX_BLOCK_SIZE / 4);
        if (end > total - 3) end = total - 3;
        for (int i = b + 1; i < end;) {
            uint32_t h = w[i];
            uint8_t t = (uint8_t)h;
            uint32_t sz = (t & 0x80) ? ((h >> 8) & 0xffffu) : ((h >> 8) & 0xffu);
            if (t == PICOBIN_BLOCK_ITEM_2BS_LAST) {
                link = (int32_t)w[i + 1];   // bytes from this block to the next one
                closed = w[i + 2] == PICOBIN_BLOCK_MARKER_END;
                break;
            }
            if (!sz) break;
            if (t == PICOBIN_BLOCK_ITEM_1BS_IMAGE_TYPE) {
                uint16_t f = (uint16_t)(h >> 16);
                b_exe = (f & PICOBIN_IMAGE_TYPE_IMAGE_TYPE_BITS) == PICOBIN_IMAGE_TYPE_IMAGE_TYPE_EXE &&
                        ((f & PICOBIN_IMAGE_TYPE_EXE_CPU_BITS) >> PICOBIN_IMAGE_TYPE_EXE_CPU_LSB) == PICOBIN_IMAGE_TYPE_EXE_CPU_ARM &&
                        ((f & PICOBIN_IMAGE_TYPE_EXE_CHIP_BITS) >> PICOBIN_IMAGE_TYPE_EXE_CHIP_LSB) == PICOBIN_IMAGE_TYPE_EXE_CHIP_RP2350;
                b_trial = (f & PICOBIN_IMAGE_TYPE_EXE_TBYB_BITS) != 0;   // never kept: the bootrom won't start it
            } else if (t == PICOBIN_BLOCK_ITEM_1BS_VERSION && sz >= 2) {
                minor = (uint16_t)(w[i + 1] & 0xffffu);
                major = (uint16_t)(w[i + 1] >> 16);
                b_ver = true;
            }
            i += (int)sz;
        }
        if (!closed) return;   // damaged
        if (b_exe) {
            exe = true;
            prev.trial = b_trial;
            ver = b_ver;
            prev.major = major;
            prev.minor = minor;
        }
        if (!link || (link & 3)) break;
        b += link / 4;
        if (b == at) break;   // back at the first block: done
    }
    if (!exe || !ver || !find_in(s, prev.size, ota_marker)) return;
    char ha[24];   // built at run time, so this firmware's own text doesn't contain it
    snprintf(ha, sizeof(ha), "%s/%s/", "homeassistant", "switch");
    prev.ha = prev.major < 12 && find_in(s, prev.size, ha);   // v12+: one file, Home Assistant always built in
    prev.ok = true;
}

static int prev_name(char* b, int n) {
    if (!prev.checked) prev_scan();
    if (!prev.ok) return snprintf(b, (size_t)n, "%s", "");
    if (prev.major >= 12)   // v12.0.0+: image minor = MINOR * 100 + PATCH (CMakeLists.txt)
        return snprintf(b, (size_t)n, "v%u.%u.%u", prev.major, prev.minor / 100u, prev.minor % 100u);
    return prev.minor ? snprintf(b, (size_t)n, "v%u.%u%s", prev.major, prev.minor, prev.ha ? "-ha" : "")
                      : snprintf(b, (size_t)n, "v%u%s", prev.major, prev.ha ? "-ha" : "");
}

int ota_prev_json(char* b, int n) {
    char name[24];
    prev_name(name, sizeof(name));
    const char* why = boot_part < 0 ? "no firmware slots yet"
                      : !prev.ok      ? "no previous firmware in the other slot"
                      : prev.trial    ? "the previous firmware never started properly"
                                      : "";
    return snprintf(b, (size_t)n, "\"prev\":{\"version\":\"%s\",\"slot\":\"%c\",\"ok\":%s,\"why\":\"%s\"}", name,
                    slot_name(boot_part < 0 ? -1 : 1 - boot_part), prev.ok && !prev.trial ? "true" : "false", why);
}

static uint32_t rb_own_off;

// Runs from RAM with interrupts off: the running slot's first sector is erased, so nothing may run from flash.
static void __no_inline_not_in_flash_func(erase_self_and_restart)(uint32_t other_addr) {
    save_and_disable_interrupts();
    flash_range_erase(rb_own_off, FLASH_SECTOR_SIZE);
    reboot_rom(REBOOT2_FLAG_REBOOT_TYPE_FLASH_UPDATE, 100, other_addr, 0);
    while (true) __asm volatile("wfi");
}

int ota_rollback_check(char* m, int mn) {
    prev_scan();   // fresh look, right before acting
    char name[24];
    prev_name(name, sizeof(name));
    if (boot_part < 0) return snprintf(m, (size_t)mn, "No firmware slots yet - nothing to go back to"), -1;
    if (up.active || staged[0]) return snprintf(m, (size_t)mn, "An update is running"), -1;
    if (trial) return snprintf(m, (size_t)mn, "This firmware is still starting - try again in a minute"), -1;
    if (!prev.ok) return snprintf(m, (size_t)mn, "No previous firmware in the other slot"), -1;
    if (prev.trial) return snprintf(m, (size_t)mn, "The previous firmware never started properly - install a .uf2 instead"), -1;
    snprintf(m, (size_t)mn, "Going back to %s. The Pico restarts (about 20 s).", name);
    snprintf(msg, sizeof(msg), "Going back to %s…", name);
    return 0;
}

void ota_rollback_now(void) {
    uint32_t own_size;
    if (boot_part < 0 || !prev.ok || prev.trial || !partition_range(boot_part, &rb_own_off, &own_size)) return;
    char name[24];
    prev_name(name, sizeof(name));
    printf("bc250: going back to the previous firmware %s (slot %c) - %s in slot %c is removed\n", name,
           slot_name(1 - boot_part), BC250_FW_VERSION, slot_name(boot_part));
    reboot_rom = (rom_reboot_fn)rom_func_lookup(ROM_FUNC_REBOOT);
    OTA_MARK = OTA_ROLLBACK_MAGIC;
    stdio_flush();
    sleep_ms(20);
    erase_self_and_restart(XIP_BASE + prev.off);
}
