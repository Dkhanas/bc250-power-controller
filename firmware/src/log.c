#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "bt_bridge.h"
#include "net.h"
#include "settings.h"
#include "config.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/btstack_flash_bank.h"
#include "pico/flash.h"
#include "pt_data.h"   // firmware slot layout (the kept lines live after slot B)
#include "pico/stdio/driver.h"
#include "pico/stdlib.h"
#include "tusb.h"

#define LOG_MAGIC 0xB0C25005u

typedef struct {
    uint32_t magic;
    uint32_t total;          // bytes ever written (ring position = total % LOG_SIZE)
    uint32_t boots;          // starts since the ring was created
    bool line_start;
    char buf[LOG_SIZE];
} log_ring_t;

// Not cleared at reset, so the log survives a watchdog / self restart (cleared at power-on)
static log_ring_t __uninitialized_ram(ring);

static void (*status_fn)(void);

static void put(char c) {
    ring.buf[ring.total % LOG_SIZE] = c;
    ring.total++;
}

static void keep_line(const char* stamp, const char* text);
static void keep_load(void);
static char cur_line[160];   // v11: the line being printed (without its time stamp), for the kept lines
static uint16_t cur_len;
static char cur_stamp[24];

static void log_out_chars(const char* s, int len) {
    char stamp[24];
    uint32_t save = save_and_disable_interrupts();
    for (int i = 0; i < len; i++) {
        if (ring.line_start && s[i] != '\n') {
            uint64_t us = time_us_64();
            int n = snprintf(stamp, sizeof(stamp), "[%6lu.%03lu] ", (unsigned long)(us / 1000000),
                             (unsigned long)((us / 1000) % 1000));
            for (int k = 0; k < n; k++) put(stamp[k]);
            memcpy(cur_stamp, stamp, (size_t)n + 1);
            cur_len = 0;
            ring.line_start = false;
        }
        put(s[i]);
        if (s[i] == '\n') {
            ring.line_start = true;
            cur_line[cur_len] = 0;
            keep_line(cur_stamp, cur_line);
            cur_len = 0;
        } else if (cur_len < sizeof(cur_line) - 1) {
            cur_line[cur_len++] = s[i];
        }
    }
    restore_interrupts(save);
}

static stdio_driver_t log_driver = {
    .out_chars = log_out_chars,
    .crlf_enabled = false,
};

void log_init(bool keep_old) {
    if (!keep_old || ring.magic != LOG_MAGIC || ring.total > 0x7FFFFFFFu) {
        memset(&ring, 0, sizeof(ring));
        ring.magic = LOG_MAGIC;
        ring.line_start = true;
    } else if (!ring.line_start) {
        log_out_chars("\n", 1);
    }
    ring.boots++;
    keep_load();   // v11: important lines from before (flash)
    stdio_set_driver_enabled(&log_driver, true);
}

// v12.6: Bluepad32 prints lines for every Bluetooth device in the neighbourhood (phones, TVs ...). They pushed everything
// useful out of the log. Replaces Bluepad32's own (weak) function.
void uni_logv(const char* fmt, va_list args) {
    if (strncmp(fmt, "Advertising Data Type", 21) == 0 || strncmp(fmt, "class of device", 15) == 0) return;
    vprintf(fmt, args);
}

void log_set_status_fn(void (*fn)(void)) { status_fn = fn; }

// ------------------------------------------------------------------ v11: kept lines (flash)
// One 4 KB flash sector after firmware slot B, outside both slots and outside the Bluetooth / settings storage.
// Firmware updates (page or USB) don't touch it. Only important lines go there, and writes are rate-limited:
// a burst of lines is written 3 s after its last line, at most once a minute (once an hour after 20 writes since
// the Pico started); repeats of the same line only bump a counter (written at most hourly).
#define KEEP_OFFSET  (PICO_FLASH_SIZE_BYTES - 16u * 1024u)
#define KEEP_MAGIC   0xB0C2A11Fu
_Static_assert(KEEP_OFFSET >= SLOT_B_OFFSET + SLOT_B_SIZE, "kept-lines sector overlaps firmware slot B");
_Static_assert(KEEP_OFFSET + FLASH_SECTOR_SIZE <= PICO_FLASH_BANK_STORAGE_OFFSET,
               "kept-lines sector overlaps the Bluetooth / settings storage");

typedef struct {
    uint32_t magic, writes, len;
    char text[FLASH_SECTOR_SIZE - 12];
} keep_t;
_Static_assert(sizeof(keep_t) == FLASH_SECTOR_SIZE, "keep_t must be one sector");

static keep_t keep;          // RAM copy (aligned to a page for programming)
static uint32_t keep_last;   // offset of the newest line (for repeats)
static uint32_t keep_rep;    // how often the newest line repeated
static bool keep_dirty, keep_soft;   // new line (write soon) / only a repeat or start note (write hourly)
static uint32_t keep_dirty_at, keep_soft_at, keep_written_at, keep_writes_now;
static bool keep_loaded;

// Which lines are worth keeping: problems, restarts, power on/off, updates. The periodic status line isn't
// (it contains "bt_restarts=" and would match).
static bool notable(const char* t, bool* soft) {
    *soft = false;
    if (strstr(t, "status up=")) return false;
    if (strstr(t, "power controller starting")) { *soft = true; return true; }
    static const char* const keys[] = {"restart", "watchdog", "fail", "error", "refused", "could not", "couldn't",
                                       "didn't", "did not", "not running", "dead", "gave up", "GAVE-UP", "lost",
                                       "PSU on", "PSU off", "update:", "going back", "went back", "key guard",
                                       "lost the SteamOS page", "cannot", "can't", "auto-off: not used", "panic", "hard fault"};
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (strstr(t, keys[i])) return true;
    return false;
}

static void keep_load(void) {
    // v12 fix: read the real flash address. XIP_BASE is translated to the start of the running firmware slot (A/B),
    // so XIP_BASE + KEEP_OFFSET pointed past the slot: a bus fault at start-up, i.e. a firmware that never starts
    // (seen: page update v11 -> v12 went back to v11). BTstack's own flash store reads the same way.
    const keep_t* f = (const keep_t*)(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE + KEEP_OFFSET);
    if (f->magic == KEEP_MAGIC && f->len <= sizeof(keep.text)) {
        memcpy(&keep, f, sizeof(keep));
    } else {
        memset(&keep, 0, sizeof(keep));
        keep.magic = KEEP_MAGIC;
    }
    keep_last = keep.len;
    keep_loaded = true;
}

static void keep_append(const char* s, uint32_t n) {
    if (n > sizeof(keep.text)) return;
    while (keep.len + n > sizeof(keep.text)) {   // drop the oldest whole lines
        char* nl = memchr(keep.text, '\n', keep.len);
        uint32_t cut = nl ? (uint32_t)(nl + 1 - keep.text) : keep.len;
        memmove(keep.text, keep.text + cut, keep.len - cut);
        keep.len -= cut;
        keep_last = keep_last >= cut ? keep_last - cut : 0;
    }
    memcpy(keep.text + keep.len, s, n);
    keep.len += n;
}

// Called with interrupts off (from log_out_chars): RAM work only, the flash write happens in log_keep_task
static void keep_line(const char* stamp, const char* text) {
    if (!keep_loaded) return;
    bool soft;
    if (!text[0] || !notable(text, &soft)) return;
    const char* t = strncmp(text, "bc250: ", 7) == 0 ? text + 7 : text;
    char line[220];
    // same text as the newest kept line: replace it, with a counter
    if (keep_last < keep.len) {
        const char* prev = memchr(keep.text + keep_last, ']', keep.len - keep_last);
        if (prev && prev + 2 <= keep.text + keep.len) {
            size_t tl = strlen(t);
            const char* pt = prev + 2;
            if ((size_t)(keep.text + keep.len - pt) >= tl && memcmp(pt, t, tl) == 0 &&
                (pt[tl] == '\n' || pt[tl] == ' ')) {
                keep_rep++;
                keep.len = keep_last;
                int n = snprintf(line, sizeof(line), "%s%s (%lu times)\n", stamp, t, (unsigned long)keep_rep + 1);
                keep_append(line, (uint32_t)(n < (int)sizeof(line) ? n : (int)sizeof(line) - 1));
                if (!keep_soft) keep_soft_at = (uint32_t)(time_us_64() / 1000);
                keep_soft = true;
                return;
            }
        }
    }
    int n = snprintf(line, sizeof(line), "%s%s\n", stamp, t);
    if (n >= (int)sizeof(line)) n = sizeof(line) - 1, line[n - 1] = '\n';
    keep_rep = 0;
    keep_last = keep.len;
    keep_append(line, (uint32_t)n);
    if (keep_last > keep.len) keep_last = 0;
    if (soft) {
        if (!keep_soft) keep_soft_at = (uint32_t)(time_us_64() / 1000);
        keep_soft = true;
    } else {
        keep_dirty = true;
        keep_dirty_at = (uint32_t)(time_us_64() / 1000);
    }
}

typedef struct {
    const uint8_t* data;
} keep_op_t;
static void keep_fn(void* p) {
    keep_op_t* o = p;
    flash_range_erase(KEEP_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(KEEP_OFFSET, o->data, FLASH_SECTOR_SIZE);
}

static __attribute__((aligned(4))) keep_t keep_out;
void log_keep_flush(void) {
    if (!keep_loaded || (!keep_dirty && !keep_soft)) return;
    uint32_t save = save_and_disable_interrupts();
    keep.writes++;
    memcpy(&keep_out, &keep, sizeof(keep_out));
    keep_dirty = keep_soft = false;
    restore_interrupts(save);
    keep_op_t o = {(const uint8_t*)&keep_out};
    if (flash_safe_execute(keep_fn, &o, 1000) == PICO_OK) {
        keep_written_at = (uint32_t)(time_us_64() / 1000);
        keep_writes_now++;
    } else {
        keep_dirty = true;   // try again later
    }
}

void log_keep_task(uint32_t t) {
    if (!keep_loaded) return;
    if (keep_dirty) {   // a new important line: write 3 s after the burst, at most once a minute (hourly after 20)
        if (t - keep_dirty_at < 3000) return;
        if (keep_writes_now && t - keep_written_at < (keep_writes_now < 20 ? 60000u : 3600000u)) return;
    } else if (keep_soft) {   // only a start note or a repeat count: no hurry, at most hourly
        if (t - keep_soft_at < 3600000u) return;
        if (keep_writes_now && t - keep_written_at < 3600000u) return;
    } else {
        return;
    }
    log_keep_flush();
}

uint32_t log_kept(char* out, uint32_t max) {
    if (!keep_loaded) return 0;
    uint32_t save = save_and_disable_interrupts();
    uint32_t n = keep.len < max ? keep.len : max;
    memcpy(out, keep.text, n);
    restore_interrupts(save);
    return n;
}

void log_keep_clear(void) {
    if (!keep_loaded) return;
    uint32_t save = save_and_disable_interrupts();
    keep.len = 0;
    keep_last = 0;
    keep_rep = 0;
    keep_dirty = true;
    keep_dirty_at = 0;
    restore_interrupts(save);
    log_keep_flush();
}

uint32_t log_snapshot(char* out, uint32_t max) {
    uint32_t save = save_and_disable_interrupts();
    uint32_t total = ring.total;
    uint32_t n = total < LOG_SIZE ? total : LOG_SIZE;
    if (n > max) n = max;
    uint32_t start = total - n;   // oldest byte still in the ring
    uint32_t first = LOG_SIZE - (start % LOG_SIZE);
    if (first > n) first = n;
    memcpy(out, &ring.buf[start % LOG_SIZE], first);
    memcpy(out + first, ring.buf, n - first);
    restore_interrupts(save);
    // start at a whole line when the ring has wrapped
    uint32_t skip = 0;
    if (total > LOG_SIZE) {
        while (skip < n && out[skip] != '\n') skip++;
        if (skip < n) skip++;
        else skip = 0;
        memmove(out, out + skip, n - skip);
    }
    return n - skip;
}

// ------------------------------------------------------------------ USB serial port
static bool was_connected;
// v12.2: a line for whoever has the port open that doesn't belong in the log: the greeting, or the answer to a program.
// Programs (SteamOS page service) send "@ID http ..." and get "#ID ...", see net_usb_http().
static char reply[3200];
static uint32_t rep_len, rep_pos;
static const uint8_t* ext;   // v12.6: body sent right after the reply (page file, log), not copied
static uint32_t ext_left;
static void reply_drop(void) {
    rep_len = rep_pos = 0;
    if (ext_left) {
        ext_left = 0;
        net_usb_http_done();
    }
}
static uint32_t pos;   // next byte of the ring to send

static void help(void) {
    printf("bc250: log commands: s = status, p = open pairing window, r = restart Bluetooth now (test), c = clear log, h = help\n");
    printf("bc250: settings: wifi NETWORK|PASSWORD, wifi off, mqtt HOST[:PORT] [USER|PASSWORD], mqtt off, pin 1234, pin off, autooff MINUTES, autooff off, busy, net\n");
    printf("bc250: also: mqtt on|off (Home Assistant), sound loud|medium|quiet|off, beep (test), buzzer (check again), buzzer on|auto\n");
}

void log_task(void) {
    bool conn = tud_cdc_connected();
    if (conn && !was_connected) {
        pos = ring.total > LOG_SIZE ? ring.total - LOG_SIZE : 0;   // send the whole ring first
        // v12.2: not into the log any more (it filled up with these lines)
        rep_len = (uint32_t)snprintf(reply, sizeof(reply), "# bc250: log port opened (firmware %s, %lu starts since power-on) - h = help\n",
                                     BC250_FW_VERSION, (unsigned long)ring.boots);
        rep_pos = 0;
        if (ext_left) ext_left = 0, net_usb_http_done();
    }
    was_connected = conn;

    // commands: one per line ("s", "p", ... or "wifi ...", "mqtt ...", "pin ...", "net")
    // v10: read them even when no one holds the port open (DTR low), so a one-shot
    // `echo r | sudo tee /dev/ttyACM0` works without `cat` running; the answers go to the log.
    static char line[1200];   // v12.6: was 160 (page requests)
    static uint16_t ll;
    if (!tud_mounted()) ll = 0;   // v12.1: re-plugged (a controller joined / left) - drop a half-received line
    while (rep_len == 0 && ext_left == 0 && tud_cdc_available()) {   // v12.2: one answer at a time
        int c = tud_cdc_read_char();
        if (c < 0) break;
        if (c != '\r' && c != '\n') {
            if (ll < sizeof(line) - 1) line[ll++] = (char)c;
            continue;
        }
        if (!ll) continue;
        line[ll] = 0;
        ll = 0;
        if (line[0] == '[' || line[0] == '#') continue;   // v10: our own log line echoed back by the host's tty - ignore quietly
        if (line[0] == '@') {   // v12.2: a request from a program (the SteamOS page service)
            const char* cmd = strchr(line, ' ');
            if (!cmd || cmd - line > 12) continue;
            rep_len = (uint32_t)snprintf(reply, sizeof(reply), "#%.*s ", (int)(cmd - line - 1), line + 1);
            if (strncmp(cmd + 1, "http ", 5) != 0) {
                rep_len = 0;
                continue;
            }
            // v12.6: "@ID http GET /api/status - " -> "#ID 200 LEN TYPE\n" + LEN bytes
            rep_len += (uint32_t)net_usb_http(cmd + 6, reply + rep_len, (int)(sizeof(reply) - rep_len), &ext, &ext_left);
            rep_pos = 0;
            memset(line, 0, sizeof(line));   // may hold a password
            continue;
        }
        if (strcmp(line, "busy") == 0) {   // v11: "console in use" (SSH helper on the BC-250) - quiet, every minute
            app_note_use();
            continue;
        }
        if (strcmp(line, "ready") == 0) {   // v12.5: "network and SSH are up" (same helper), a few times after each start
            app_note_ready();
            continue;
        }
        if (strncmp(line, "page ", 5) == 0) {   // v12.6: SteamOS serves the phone page (every few seconds)
            net_page(line + 5);
            continue;
        }
        if (settings_command(line)) continue;   // never echoes the line (passwords)
        if (line[1] == 0) {
            switch (line[0]) {
                case 's': case 'S':
                    if (status_fn) status_fn();
                    break;
                case 'p': case 'P':
                    bt_pairing_start();
                    break;
                case 'r': case 'R':
                    printf("bc250: Bluetooth restart requested\n");
                    bt_restart_now();
                    break;
                case 'c': case 'C': {
                    uint32_t save = save_and_disable_interrupts();
                    ring.total = 0;
                    ring.line_start = true;
                    pos = 0;
                    restore_interrupts(save);
                    printf("bc250: log cleared\n");
                    break;
                }
                case 'h': case 'H': case '?':
                    help();
                    break;
                default:
                    printf("bc250: unknown command (h = help)\n");
                    break;
            }
        } else {
            printf("bc250: unknown command (h = help)\n");
        }
    }

    if (!conn) {   // nobody reading: keep the log for the next `cat`
        reply_drop();
        return;
    }

    // stream new log bytes
    uint32_t total = ring.total;
    if (total - pos > LOG_SIZE) pos = total - LOG_SIZE;   // fell behind: skip what was overwritten
    while (pos != total && rep_pos == 0 && (rep_len || !ext_left)) {   // v12.2: never in the middle of an answer
        uint32_t room = tud_cdc_write_available();
        if (!room) break;
        uint32_t idx = pos % LOG_SIZE;
        uint32_t n = total - pos;
        if (n > LOG_SIZE - idx) n = LOG_SIZE - idx;   // up to the end of the ring buffer
        if (n > room) n = room;
        n = tud_cdc_write(&ring.buf[idx], n);
        if (!n) break;
        pos += n;
    }
    if (rep_len && (pos == total || rep_pos) && tud_cdc_write_available()) {
        if (rep_pos == 0 && !ring.line_start) tud_cdc_write_char('\n');   // start on a line of its own
        rep_pos += tud_cdc_write(reply + rep_pos, rep_len - rep_pos);
        if (rep_pos >= rep_len) rep_len = rep_pos = 0;
    }
    while (ext_left && !rep_len) {   // v12.6: the body, nothing in between
        uint32_t n = tud_cdc_write_available();
        if (!n) break;
        n = tud_cdc_write(ext, n < ext_left ? n : ext_left);
        if (!n) break;
        ext += n;
        ext_left -= n;
        if (!ext_left) net_usb_http_done();
    }
    tud_cdc_write_flush();
}
