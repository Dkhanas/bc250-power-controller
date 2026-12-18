#include "bt_bridge.h"

#include <stdio.h>
#include <string.h>
#include <btstack.h>
#include "btstack_tlv.h"
#include "net.h"
#include "ble/le_device_db.h"
#include "ble/gatt-service/device_information_service_client.h"
#include <uni.h>

#include "config.h"
#include "pico/cyw43_arch.h"
#include "pico/time.h"

#include "sdkconfig.h"

#ifndef CONFIG_BLUEPAD32_PLATFORM_CUSTOM
#error "Pico W must use BLUEPAD32_PLATFORM_CUSTOM"
#endif
#if CONFIG_BLUEPAD32_MAX_DEVICES < MAX_PADS
#error "CONFIG_BLUEPAD32_MAX_DEVICES (sdkconfig.h) must be >= MAX_PADS (config.h)"
#endif

volatile uint32_t bt_ev_connected, bt_ev_system_button, bt_ev_activity, bt_ev_input;

// Per slot Bluetooth-side state
typedef struct {
    uni_hid_device_t* dev;
    uint32_t prev_buttons;
    int32_t used_axes[6];   // v11: sticks + triggers when last counted as "used" (auto-off)
    report_parse_input_report_fn_t orig_input;
    report_parse_feature_report_fn_t orig_feature;
    // feature-report fetching
    const uint8_t* fetch_list;
    uint8_t fetch_n, fetch_i, fetch_tries;
    bool fetch_sent;
    uint32_t fetch_sent_at;
    uint8_t ds5_seq;
    uint32_t combo_since;   // v12: Wi-Fi combo held since (0 = not held)
    bool combo_done;        // fired for this hold (fires once until released)
} bt_slot_t;

static bt_slot_t bs[MAX_PADS];

static volatile uint32_t h_ready_events;     // health check: a controller became ready
static volatile bool h_acl_pending;          // link up, controller not ready yet
static volatile uint32_t h_acl_up_at;
static volatile hci_con_handle_t h_le_pending = HCI_CON_HANDLE_INVALID;   // v10: BLE link not ready yet
static volatile uint8_t h_le_fails;          // v10: BLE links in a row that dropped before ready
// v10: reset BTstack's Device Information client, deferred to the BTstack run loop so every handler of the
// current disconnect event (GATT client included) has finished. Resetting it from inside the event could make a
// GATT "query complete" for the old link reach a client that no longer knows the handle (NULL -> crash).
static btstack_context_callback_registration_t dis_reset_cb;
static void dis_reset_now(void* ctx) {
    ARG_UNUSED(ctx);
    device_information_service_client_init();
}
static void dis_reset_later(void) {
    dis_reset_cb.callback = dis_reset_now;
    btstack_run_loop_execute_on_main_thread(&dis_reset_cb);   // ignored if already queued
}

static void bt_note_ready(void) {
    h_ready_events++;
    h_acl_pending = false;                   // v10: was never cleared, so a good connect looked "stuck"
    h_le_pending = HCI_CON_HANDLE_INVALID;
    h_le_fails = 0;
}

// ------------------------------------------------------------------ pairing window (v7)
static bool pair_on;
static uint32_t pair_until;
static bd_addr_t pair_addr;
static bool pair_addr_set;
static bd_addr_t ign_addr;      // rate-limit the "ignored" log line
static uint32_t pair_seq;       // v8: bumped when a pairing window ends (paired / timed out)
static char pair_res[8];        // "paired" / "timeout"
static char pair_name[24];
static uint32_t ign_logged_at;

static uint32_t pw_now(void) { return to_ms_since_boot(get_absolute_time()); }

void bt_pairing_start(void) {
    pair_on = true;
    pair_until = pw_now() + PAIRING_WINDOW_MS;
    pair_addr_set = false;
    pair_res[0] = 0;
    logi("bc250: pairing window open for %lu s - put the new controller in pairing mode now\n",
         (unsigned long)(PAIRING_WINDOW_MS / 1000));
}

bool bt_pairing_active(void) {
    if (pair_on && (int32_t)(pw_now() - pair_until) >= 0) {
        pair_on = false;
        snprintf(pair_res, sizeof(pair_res), "timeout");
        pair_name[0] = 0;
        pair_seq++;
        logi("bc250: pairing window closed (time up)\n");
    }
    return pair_on;
}

// Bonded Bluetooth LE controller (e.g. Xbox): it reconnects by advertising, so it comes through discovery
static bool le_bonded(bd_addr_t addr) {
    int max = le_device_db_max_count();
    for (int i = 0; i < max; i++) {
        int type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        sm_key_t irk;
        le_device_db_info(i, &type, a, irk);
        if (type != BD_ADDR_TYPE_UNKNOWN && bd_addr_cmp(a, addr) == 0) return true;
    }
    return false;
}
static void kb_note_ready(uni_hid_device_t* d);
static uint8_t ctype_of(uni_hid_device_t* d);
static const char* ctype_name(uint8_t t);

static const uint8_t fetch_ds5[] = {0x09, 0x20, 0x05};   // pairing (MAC), firmware, calibration
static const uint8_t fetch_ds4[] = {0x05, 0xA3};         // calibration (BT layout), firmware

static int slot_of(const uni_hid_device_t* d) {
    for (int i = 0; i < MAX_PADS; i++)
        if (bs[i].dev == d) return i;
    return -1;
}

static void xi_neutral(xinput_report_t* r) {
    memset(r, 0, sizeof(*r));
    r->length = 0x14;
}

// ------------------------------------------------------------------ Xbox 360 conversion

static int16_t axis(int32_t v, bool invert) {   // Bluepad32 -512..511 -> -32768..32767
    if (invert) v = -v - 1;
    v *= 64;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}

static uint8_t trigger(int32_t analog, bool digital) {   // 0..1023 -> 0..255
    int32_t v = analog >> 2;
    if (v <= 0 && digital) v = 255;
    if (v > 255) v = 255;
    if (v < 0) v = 0;
    return (uint8_t)v;
}

static void to_xinput(const uni_gamepad_t* gp, xinput_report_t* r) {
    xi_neutral(r);
    uint16_t b = 0;
    if (gp->dpad & DPAD_UP) b |= XI_DPAD_UP;
    if (gp->dpad & DPAD_DOWN) b |= XI_DPAD_DOWN;
    if (gp->dpad & DPAD_LEFT) b |= XI_DPAD_LEFT;
    if (gp->dpad & DPAD_RIGHT) b |= XI_DPAD_RIGHT;
    if (gp->misc_buttons & MISC_BUTTON_START) b |= XI_START;
    if (gp->misc_buttons & MISC_BUTTON_SELECT) b |= XI_BACK;
    if (gp->misc_buttons & MISC_BUTTON_SYSTEM) b |= XI_GUIDE;
    if (gp->buttons & BUTTON_THUMB_L) b |= XI_LS;
    if (gp->buttons & BUTTON_THUMB_R) b |= XI_RS;
    if (gp->buttons & BUTTON_SHOULDER_L) b |= XI_LB;
    if (gp->buttons & BUTTON_SHOULDER_R) b |= XI_RB;
    if (gp->buttons & BUTTON_A) b |= XI_A;
    if (gp->buttons & BUTTON_B) b |= XI_B;
    if (gp->buttons & BUTTON_X) b |= XI_X;
    if (gp->buttons & BUTTON_Y) b |= XI_Y;
    r->buttons = b;
    r->lt = trigger(gp->brake, gp->buttons & BUTTON_TRIGGER_L);
    r->rt = trigger(gp->throttle, gp->buttons & BUTTON_TRIGGER_R);
    r->lx = axis(gp->axis_x, false);
    r->ly = axis(gp->axis_y, true);    // Bluepad32: down = +, XInput: up = +
    r->rx = axis(gp->axis_rx, false);
    r->ry = axis(gp->axis_ry, true);
}

// ------------------------------------------------------------------ native passthrough taps

static pkt_t* feature_slot(pad_t* p, uint8_t id) {
    if (p->kind == NAT_DS5) {
        if (id == 0x05) return &p->feat_calib;
        if (id == 0x09) return &p->feat_pairing;
        if (id == 0x20) return &p->feat_firmware;
    } else if (p->kind == NAT_DS4) {
        if (id == 0x05) return &p->feat_calib;
        if (id == 0xA3) return &p->feat_firmware;
    }
    return NULL;
}

// Every raw input report: let Bluepad32 parse it, and keep a USB-layout copy
static void wrap_input(uni_hid_device_t* d, const uint8_t* r, uint16_t len) {
    int i = slot_of(d);
    if (i < 0) return;
    if (bs[i].orig_input) bs[i].orig_input(d, r, len);
    pad_t* p = &pads[i];
    if (!p->used || p->fetching || len < 1) return;

    uint8_t u[64] = {0};
    switch (p->kind) {
        case NAT_DS5:   // BT 0x31: id, seq, <USB report body>
            if (r[0] != 0x31 || len < 2 + 63) return;
            u[0] = 0x01;
            memcpy(&u[1], &r[2], 63);
            break;
        case NAT_DS4:   // BT 0x11: id, 2 header bytes, <USB report body>
            if (r[0] != 0x11 || len < 3 + 63) return;
            u[0] = 0x01;
            memcpy(&u[1], &r[3], 63);
            break;
        case NAT_SWITCH:   // same report over BT and USB; USB pads it to 64
            if (r[0] == 0x3F) return;   // simple-HID mode, not used over USB
            memcpy(u, r, len > 64 ? 64 : len);
            break;
        default:
            return;
    }
    ring_push(&p->to_usb, u, 64);
}

static void wrap_feature(uni_hid_device_t* d, const uint8_t* r, uint16_t len) {
    int i = slot_of(d);
    if (i < 0) return;
    bt_slot_t* s = &bs[i];
    pad_t* p = &pads[i];
    if (p->fetching && s->fetch_sent && len >= 1 && r[0] == s->fetch_list[s->fetch_i]) {
        pkt_t* f = feature_slot(p, r[0]);
        if (f) {
            f->len = (uint8_t)(len > 64 ? 64 : len);
            memcpy(f->data, r, f->len);
        }
        s->fetch_i++;
        s->fetch_sent = false;
        s->fetch_tries = 0;
        return;   // our request - don't feed a repeated answer to the Bluepad32 parser
    }
    if (s->orig_feature) s->orig_feature(d, r, len);
}

static uint32_t crc_ps(const uint8_t* buf, uint16_t len) {   // buf starts with the 0xA2 header
    return ~uni_crc32_le(0xffffffff, buf, len);
}

static void send_native_output(int i, const pkt_t* pk) {
    uni_hid_device_t* d = bs[i].dev;
    uint8_t b[79] = {0};
    switch (pads[i].kind) {
        case NAT_DS5: {   // USB 02 <47 common> -> BT A2 31 <seq> 10 <47 common> ... crc
            b[0] = 0xA2;
            b[1] = 0x31;
            b[2] = (uint8_t)(bs[i].ds5_seq << 4);
            bs[i].ds5_seq = (uint8_t)((bs[i].ds5_seq + 1) & 0x0F);
            b[3] = 0x10;
            memcpy(&b[4], &pk->data[1], 47);
            uint32_t crc = crc_ps(b, 75);
            memcpy(&b[75], &crc, 4);
            uni_hid_device_send_intr_report(d, b, 79);
            break;
        }
        case NAT_DS4: {   // USB 05 <common> -> BT A2 11 C4 00 <common> ... crc
            b[0] = 0xA2;
            b[1] = 0x11;
            b[2] = 0xC4;
            b[3] = 0x00;
            memcpy(&b[4], &pk->data[1], 31);
            uint32_t crc = crc_ps(b, 75);
            memcpy(&b[75], &crc, 4);
            uni_hid_device_send_intr_report(d, b, 79);
            break;
        }
        case NAT_SWITCH: {   // same report, 49 bytes over BT
            b[0] = 0xA2;
            memcpy(&b[1], pk->data, pk->len > 49 ? 49 : pk->len);
            uni_hid_device_send_intr_report(d, b, 50);
            break;
        }
        default:
            break;
    }
}

void bt_native_task(uint32_t t) {
    for (int i = 0; i < MAX_PADS; i++) {
        bt_slot_t* s = &bs[i];
        pad_t* p = &pads[i];
        if (!p->used || !s->dev) continue;

        if (p->fetching) {
            if (s->fetch_i >= s->fetch_n) {
                p->fetching = false;
                logi("bc250: slot %d ready for passthrough (kind %d)\n", i, p->kind);
            } else if (!s->fetch_sent || t - s->fetch_sent_at > 400) {
                if (s->fetch_sent && ++s->fetch_tries >= 3) {   // no answer: skip this report
                    s->fetch_i++;
                    s->fetch_tries = 0;
                    s->fetch_sent = false;
                    continue;
                }
                uint8_t req[2] = {(HID_MESSAGE_TYPE_GET_REPORT << 4) | HID_REPORT_TYPE_FEATURE, s->fetch_list[s->fetch_i]};
                uni_hid_device_send_ctrl_report(s->dev, req, sizeof(req));
                s->fetch_sent = true;
                s->fetch_sent_at = t;
            }
            continue;
        }

        pkt_t pk;
        while (ring_pop(&p->to_bt, &pk)) send_native_output(i, &pk);
    }
}

// ------------------------------------------------------------------ platform callbacks

static void p_init(int argc, const char** argv) {
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
}

static void p_on_init_complete(void) {
    // Paired controllers are kept in flash; they reconnect when you press their PS/Xbox/Home button.
    // Scanning stays on, but controllers in pairing mode are only taken while the pairing window
    // is open (v7; v9: double-click the case button); bonded BLE pads need scanning to reconnect.
    // v12.1.2: BTstack's defaults, except the link timeout (0.72 s there)
    gap_set_connection_parameters(0x0060, 0x0030, 0x0008, 0x0018, 4, BT_LE_LINK_TIMEOUT_MS / 10, 0, 0);
    uni_bt_list_keys_unsafe();
    uni_bt_start_scanning_and_autoconnect_unsafe();
}

static uni_error_t p_on_device_discovered(bd_addr_t addr, const char* name, uint16_t cod, uint8_t rssi) {
    ARG_UNUSED(rssi);
    uint16_t minor = cod & UNI_BT_COD_MINOR_MASK;
    if ((minor & UNI_BT_COD_MINOR_KEYBOARD) == UNI_BT_COD_MINOR_KEYBOARD ||
        (minor & UNI_BT_COD_MINOR_MICE) == UNI_BT_COD_MINOR_MICE)
        return UNI_ERROR_IGNORE_DEVICE;   // gamepads only

    // v7: a controller found by scanning is in pairing mode (or is a bonded BLE pad reconnecting).
    // Only take it while the pairing window is open, so pairing it with a phone/PC isn't hijacked.
    if (bt_pairing_active()) {
        bd_addr_copy(pair_addr, addr);
        pair_addr_set = true;
        logi("bc250: pairing window: connecting to %s '%s'\n", bd_addr_to_str(addr), name ? name : "");
        return UNI_ERROR_SUCCESS;
    }
    if (le_bonded(addr)) return UNI_ERROR_SUCCESS;   // known BLE controller reconnecting
    uint32_t t = pw_now();
    if (bd_addr_cmp(addr, ign_addr) != 0 || t - ign_logged_at > 30000) {
        bd_addr_copy(ign_addr, addr);
        ign_logged_at = t;
        logi("bc250: ignoring %s '%s' in pairing mode (pairing window closed: double-click the case button to open it)\n",
             bd_addr_to_str(addr), name ? name : "");
    }
    return UNI_ERROR_IGNORE_DEVICE;
}

static void p_on_device_connected(uni_hid_device_t* d) { ARG_UNUSED(d); }

static void kb_note_battery(int slot);   // v12.3: below, with the controller registry

static void p_on_device_disconnected_slot(int i) {
    if (pads[i].used) kb_note_battery(i);   // before the slot is cleared
    pads[i].used = false;
    pads[i].fetching = false;
    ring_clear(&pads[i].to_usb);
    memset(&bs[i], 0, sizeof(bs[i]));
    logi("bc250: controller in slot %d disconnected\n", i);
}

static void p_on_device_disconnected(uni_hid_device_t* d) {
    int i = slot_of(d);
    if (i < 0) return;
    p_on_device_disconnected_slot(i);
}

static uni_error_t p_on_device_ready(uni_hid_device_t* d) {
    int i = slot_of(NULL);
    if (i < 0) return UNI_ERROR_NO_SLOTS;
    bt_slot_t* s = &bs[i];
    pad_t* p = &pads[i];
    memset(s, 0, sizeof(*s));
    s->dev = d;

    p->kind = NAT_NONE;
    if (d->controller_type == CONTROLLER_TYPE_PS5Controller) p->kind = NAT_DS5;
    else if (d->controller_type == CONTROLLER_TYPE_PS4Controller) p->kind = NAT_DS4;
    else if (d->controller_type == CONTROLLER_TYPE_SwitchProController) p->kind = NAT_SWITCH;
    p->pid = d->product_id;
    p->battery = 0;   // v11: no value from a controller that used this slot before
    p->bat_level = 0;
    p->charging = p->usb_power = false;
    uni_bt_conn_get_address(&d->conn, p->mac);
    memset(&p->feat_calib, 0, sizeof(pkt_t));
    memset(&p->feat_pairing, 0, sizeof(pkt_t));
    memset(&p->feat_firmware, 0, sizeof(pkt_t));
    xi_neutral(&p->xi);
    p->xi_dirty = true;
    ring_clear(&p->to_usb);

    if (p->kind == NAT_DS5) {
        s->fetch_list = fetch_ds5;
        s->fetch_n = sizeof(fetch_ds5);
    } else if (p->kind == NAT_DS4) {
        s->fetch_list = fetch_ds4;
        s->fetch_n = sizeof(fetch_ds4);
    }
    p->fetching = s->fetch_n > 0;

    // Tap the raw report stream (the Bluepad32 parsers still get everything)
    s->orig_input = d->report_parser.parse_input_report;
    s->orig_feature = d->report_parser.parse_feature_report;
    if (s->orig_input) d->report_parser.parse_input_report = wrap_input;
    d->report_parser.parse_feature_report = wrap_feature;

    p->used = true;
    bt_ev_connected++;
    bt_note_ready();
    if (pair_on && pair_addr_set && bd_addr_cmp(pair_addr, d->conn.btaddr) == 0) {
        pair_on = false;
        snprintf(pair_res, sizeof(pair_res), "paired");
        snprintf(pair_name, sizeof(pair_name), "%s", d->name[0] ? d->name : ctype_name(ctype_of(d)));
        pair_seq++;
        logi("bc250: new controller %s paired - pairing window closed\n", bd_addr_to_str(d->conn.btaddr));
    }
    kb_note_ready(d);   // v6/v8: remember this controller and back up its pairing key
    logi("bc250: controller ready in slot %d (kind %d, pid %04x)\n", i, p->kind, p->pid);
    return UNI_ERROR_SUCCESS;
}

static void p_on_controller_data(uni_hid_device_t* d, uni_controller_t* ctl) {
    if (ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD) return;
    int i = slot_of(d);
    if (i < 0) return;
    const uni_gamepad_t* gp = &ctl->gamepad;
    // v8: battery. v11: Bluepad32 clears its data before every report, and the Xbox sends its battery only now and
    // then (report 4), so keep the last real value. And Xbox's "battery strength" byte isn't 0-255 but flags
    // (O R E C M M L L: online, -, error, charging, power source, level 0-3), see xpadneo docs/reports.
    if (d->controller_type == CONTROLLER_TYPE_XBoxOneController) {
        uint8_t f = ctl->battery;
        if (f & 0x80) {   // online bit: this was the battery report
            static const uint8_t pct[4] = {10, 40, 70, 100};   // Microsoft's mapping of the four levels
            uint8_t mode = (f >> 2) & 3, lvl = f & 3;
            pads[i].charging = (f & 0x10) != 0;
            pads[i].usb_power = mode == 0;
            pads[i].bat_level = mode == 0 ? 0 : (uint8_t)(lvl + 1);
            pads[i].battery = mode == 0 ? 0 : (uint8_t)(1 + pct[lvl] * 250 / 100);
        }
    } else if (ctl->battery) {
        pads[i].battery = ctl->battery;
    }
    uint32_t now_buttons = ((uint32_t)gp->buttons) | ((uint32_t)gp->misc_buttons << 16) | ((uint32_t)gp->dpad << 24);
    if (now_buttons & ~bs[i].prev_buttons) {   // a new press
        bt_ev_activity++;
        bt_ev_input++;
    }
    bs[i].prev_buttons = now_buttons;
    // v12: Wi-Fi combo: PS/Xbox/Home + Options/Menu/+, or (controllers without a usable Home button, e.g. Switch
    // Pro, some generic pads) Share/View/- + Options/Menu/+. Only the start of the hold is noted here: some
    // controllers (Xbox) send reports only when something changes, so the hold time is checked in bt_wifi_combo_task().
    const uint8_t combo1 = MISC_BUTTON_SYSTEM | MISC_BUTTON_START, combo2 = MISC_BUTTON_SELECT | MISC_BUTTON_START;
    if ((gp->misc_buttons & combo1) == combo1 || (gp->misc_buttons & combo2) == combo2) {
        if (!bs[i].combo_since) bs[i].combo_since = to_ms_since_boot(get_absolute_time()) | 1u;
    } else {
        bs[i].combo_since = 0;
        bs[i].combo_done = false;
    }
    // v11: a stick or trigger moved clearly (not just noise / drift) also counts as "used"
    const int32_t ax[6] = {gp->axis_x, gp->axis_y, gp->axis_rx, gp->axis_ry, gp->brake, gp->throttle};
    for (int k = 0; k < 6; k++) {
        int32_t dlt = ax[k] - bs[i].used_axes[k];
        if (dlt > AUTO_OFF_AXIS_MOVE || dlt < -AUTO_OFF_AXIS_MOVE) {
            memcpy(bs[i].used_axes, ax, sizeof(ax));
            bt_ev_input++;
            break;
        }
    }

    xinput_report_t r;
    to_xinput(gp, &r);
    if (memcmp(&r, &pads[i].xi, sizeof(r)) != 0) {
        pads[i].xi = r;
        pads[i].xi_dirty = true;
    }
}

static const uni_property_t* p_get_property(uni_property_idx_t idx) {
    ARG_UNUSED(idx);
    return NULL;
}

static void p_on_oob_event(uni_platform_oob_event_t event, void* data) {
    ARG_UNUSED(data);
    if (event == UNI_PLATFORM_OOB_GAMEPAD_SYSTEM_BUTTON) bt_ev_system_button++;
}

static struct uni_platform platform = {
    .name = "BC-250 power controller",
    .init = p_init,
    .on_init_complete = p_on_init_complete,
    .on_device_discovered = p_on_device_discovered,
    .on_device_connected = p_on_device_connected,
    .on_device_disconnected = p_on_device_disconnected,
    .on_device_ready = p_on_device_ready,
    .on_oob_event = p_on_oob_event,
    .on_controller_data = p_on_controller_data,
    .get_property = p_get_property,
};

// ------------------------------------------------------------------ controller registry + pairing key guard (v6/v8)
// Bluepad32 deletes a controller's stored link key whenever opening its L2CAP channel fails once
// (uni_bt_bredr.c, on_l2cap_channel_opened). After that the controller keeps reconnecting with its
// key, the Pico has none, and only re-pairing helps. We keep our own copy of every key that worked
// (in the same flash TLV store, under our own tags) and put it back as soon as it disappears.
// v8: the same table remembers each controller's name and type for the web page's controller list,
// including Bluetooth LE controllers (no classic key to guard; their bond is in BTstack's LE device db).

#define KEYBK_MAX 8
#define KEYBK_TAG(i) (0x42434B00u | (uint32_t)(i))   // 'B' 'C' 'K' + index

typedef struct {   // v6 layout (24 bytes), still read
    bd_addr_t addr;
    link_key_t key;
    uint8_t type;
    uint8_t valid;
} keybk_v6_t;

typedef struct {
    bd_addr_t addr;
    link_key_t key;
    uint8_t type;
    uint8_t valid;
    char name[24];
    uint8_t le;       // 1 = Bluetooth LE controller (no classic key)
    uint8_t ctype;    // 1 DualShock 4, 2 DualSense, 3 Switch Pro, 4 Xbox, 5 8BitDo, 0 other
    uint8_t last_bat;   // v12.3: battery when it was last connected, % + 1, 0 = unknown (spare byte before v12.3)
    uint8_t last_lvl;   // v12.3: same as Xbox level 1-4 (critical .. full), 0 = exact % / unknown
} keybk_t;

static keybk_t kb[KEYBK_MAX];
static bool kb_loaded;
static uint32_t kb_checked_at, kb_restores;
static uint8_t kb_next;   // round-robin slot for a new controller when all are used

static bool kb_tlv(const btstack_tlv_t** impl, void** ctx) {
    *impl = NULL;
    *ctx = NULL;
    btstack_tlv_get_instance(impl, ctx);
    return *impl != NULL;
}

static void kb_load(void) {
    const btstack_tlv_t* impl;
    void* ctx;
    if (!kb_tlv(&impl, &ctx)) return;
    int n = 0;
    for (int i = 0; i < KEYBK_MAX; i++) {
        memset(&kb[i], 0, sizeof(kb[i]));
        keybk_t e;
        int got = impl->get_tag(ctx, KEYBK_TAG(i), (uint8_t*)&e, sizeof(e));
        if (got == (int)sizeof(e) && e.valid == 1) {
            e.name[sizeof(e.name) - 1] = 0;
            kb[i] = e;
            n++;
        } else if (got == (int)sizeof(keybk_v6_t)) {   // backup from v6/v7: no name yet
            keybk_v6_t o;
            if (impl->get_tag(ctx, KEYBK_TAG(i), (uint8_t*)&o, sizeof(o)) == (int)sizeof(o) && o.valid == 1) {
                bd_addr_copy(kb[i].addr, o.addr);
                memcpy(kb[i].key, o.key, sizeof(o.key));
                kb[i].type = o.type;
                kb[i].valid = 1;
                n++;
            }
        }
    }
    kb_loaded = true;
    logi("bc250: key guard: %d controller(s) known\n", n);
}

static void kb_save(int i) {
    const btstack_tlv_t* impl;
    void* ctx;
    if (!kb_tlv(&impl, &ctx)) return;
    if (kb[i].valid) impl->store_tag(ctx, KEYBK_TAG(i), (const uint8_t*)&kb[i], sizeof(kb[i]));
    else impl->delete_tag(ctx, KEYBK_TAG(i));
}

static uint8_t ctype_of(uni_hid_device_t* d) {
    switch (d->controller_type) {
        case CONTROLLER_TYPE_PS4Controller: return 1;
        case CONTROLLER_TYPE_PS5Controller: return 2;
        case CONTROLLER_TYPE_SwitchProController: return 3;
        case CONTROLLER_TYPE_XBoxOneController: return 4;
        case CONTROLLER_TYPE_8BitdoController: return 5;
        default: return 0;
    }
}

static const char* ctype_name(uint8_t t) {
    static const char* const n[] = {"Controller", "DualShock 4", "DualSense", "Switch Pro", "Xbox", "8BitDo"};
    return t < sizeof(n) / sizeof(n[0]) ? n[t] : n[0];
}

static bool le_bonded(bd_addr_t addr);

// A controller became ready: remember it (and back up its classic key). Flash write only if something changed.
static void kb_note_ready(uni_hid_device_t* d) {
    if (!kb_loaded) kb_load();
    if (!kb_loaded) return;
    bd_addr_t addr;
    bd_addr_copy(addr, d->conn.btaddr);
    link_key_t key;
    link_key_type_t type = (link_key_type_t)0;
    bool classic = gap_get_link_key_for_bd_addr(addr, key, &type);
    bool le = !classic && le_bonded(addr);
    if (!classic && !le) return;   // not bonded (shouldn't happen for a ready controller)
    if (!classic) memset(key, 0, sizeof(key));

    int slot = -1;
    for (int i = 0; i < KEYBK_MAX && slot < 0; i++)
        if (kb[i].valid && bd_addr_cmp(kb[i].addr, addr) == 0) slot = i;
    keybk_t e;
    memset(&e, 0, sizeof(e));
    if (slot >= 0) e = kb[slot];
    bd_addr_copy(e.addr, addr);
    memcpy(e.key, key, sizeof(key));
    e.type = (uint8_t)type;
    e.valid = 1;
    e.le = le ? 1 : 0;
    uint8_t ct = ctype_of(d);
    if (ct) e.ctype = ct;
    if (d->name[0]) snprintf(e.name, sizeof(e.name), "%s", d->name);
    if (slot >= 0 && memcmp(&e, &kb[slot], sizeof(e)) == 0) return;   // nothing new
    for (int i = 0; i < KEYBK_MAX && slot < 0; i++)
        if (!kb[i].valid) slot = i;
    if (slot < 0) {
        slot = kb_next;
        kb_next = (uint8_t)((kb_next + 1) % KEYBK_MAX);
    }
    kb[slot] = e;
    kb_save(slot);
    logi("bc250: key guard: saved %s %s (slot %d)\n", e.name[0] ? e.name : ctype_name(e.ctype), bd_addr_to_str(addr), slot);
}

static int bat_pct(uint8_t b) {   // Bluepad32 1..251+ -> %, -1 = unknown
    if (!b) return -1;
    int p = ((int)b - 1) * 100 / 250;
    return p > 100 ? 100 : p;
}

// v12.3: a controller disconnects: keep its battery level for the web page. Flash write only if it changed. A
// controller that reported nothing (too short, or running on the cable) keeps the older value.
static void kb_note_battery(int slot) {
    int p = bat_pct(pads[slot].battery);
    if (!kb_loaded || p < 0) return;
    for (int i = 0; i < KEYBK_MAX; i++) {
        if (!kb[i].valid || bd_addr_cmp(kb[i].addr, pads[slot].mac) != 0) continue;
        uint8_t bat = (uint8_t)(p + 1), lvl = pads[slot].bat_level;
        if (kb[i].last_bat == bat && kb[i].last_lvl == lvl) return;
        kb[i].last_bat = bat;
        kb[i].last_lvl = lvl;
        kb_save(i);
        return;
    }
}

// Put back any backed-up classic key that Bluepad32 has deleted
static void kb_task(uint32_t t) {
    if (!kb_loaded) {
        kb_load();
        if (!kb_loaded) return;
    }
    if (t - kb_checked_at < KEY_GUARD_CHECK_MS) return;
    kb_checked_at = t;
    for (int i = 0; i < KEYBK_MAX; i++) {
        if (!kb[i].valid || kb[i].le) continue;
        link_key_t key;
        link_key_type_t type;
        if (gap_get_link_key_for_bd_addr(kb[i].addr, key, &type)) continue;
        gap_store_link_key_for_bd_addr(kb[i].addr, kb[i].key, (link_key_type_t)kb[i].type);
        kb_restores++;
        logi("bc250: key guard: pairing key for %s was deleted - restored it (%lu so far)\n",
             bd_addr_to_str(kb[i].addr), (unsigned long)kb_restores);
    }
}

// ---- v12: controller combo for "Wi-Fi on"
int bt_wifi_combo_task(uint32_t now) {
    for (int i = 0; i < MAX_PADS; i++) {
        if (!pads[i].used || !bs[i].combo_since || bs[i].combo_done) continue;
        if (now - bs[i].combo_since < WIFI_COMBO_MS) continue;
        bs[i].combo_done = true;
        logi("bc250: controller %d: Wi-Fi combo held %lu s\n", i + 1, (unsigned long)(WIFI_COMBO_MS / 1000));
        return i;
    }
    return -1;
}

// ---- controller list + pairing status for the web page (v8)
void bt_pairing_info(bt_pair_info_t* pi) {
    pi->active = bt_pairing_active();
    pi->left_s = pi->active ? (int)((pair_until - pw_now()) / 1000) : 0;
    pi->seq = pair_seq;
    snprintf(pi->result, sizeof(pi->result), "%s", pair_res);
    snprintf(pi->name, sizeof(pi->name), "%s", pair_name);
}

static int lel_signal(const bd_addr_t addr);   // v12.2: below, with the Bluetooth LE links

int bt_controllers(bt_ctrl_info_t* out, int max) {
    if (!kb_loaded) kb_load();
    int n = 0;
    for (int i = 0; i < KEYBK_MAX && n < max; i++) {
        if (!kb[i].valid) continue;
        bt_ctrl_info_t* c = &out[n++];
        memset(c, 0, sizeof(*c));
        snprintf(c->addr, sizeof(c->addr), "%s", bd_addr_to_str(kb[i].addr));
        snprintf(c->name, sizeof(c->name), "%s", kb[i].name[0] ? kb[i].name : ctype_name(kb[i].ctype));
        c->battery = -1;
        static const char* const lv[] = {"", "critical", "low", "medium", "full"};
        c->last = (int)kb[i].last_bat - 1;   // v12.3
        snprintf(c->last_level, sizeof(c->last_level), "%s", lv[kb[i].last_lvl < 5 ? kb[i].last_lvl : 0]);
        for (int s = 0; s < MAX_PADS; s++) {
            if (pads[s].used && bs[s].dev && bd_addr_cmp(bs[s].dev->conn.btaddr, kb[i].addr) == 0) {
                c->connected = true;
                if (pads[s].battery) {
                    int p = ((int)pads[s].battery - 1) * 100 / 250;
                    c->battery = p > 100 ? 100 : p;
                }
                snprintf(c->level, sizeof(c->level), "%s", lv[pads[s].bat_level < 5 ? pads[s].bat_level : 0]);
                c->charging = pads[s].charging;
                c->usb = pads[s].usb_power;
                c->signal = lel_signal(kb[i].addr);
            }
        }
    }
    return n;
}

bool bt_forget(const char* addr_str) {
    bd_addr_t addr;
    if (!sscanf_bd_addr(addr_str, addr)) return false;
    if (!kb_loaded) kb_load();
    bool found = false;
    for (int i = 0; i < KEYBK_MAX; i++) {   // remove our backup first, or the guard would restore the key
        if (kb[i].valid && bd_addr_cmp(kb[i].addr, addr) == 0) {
            kb[i].valid = 0;
            kb_save(i);
            found = true;
        }
    }
    for (int s = 0; s < MAX_PADS; s++)
        if (bs[s].dev && bd_addr_cmp(bs[s].dev->conn.btaddr, addr) == 0) uni_hid_device_disconnect(bs[s].dev);
    gap_drop_link_key_for_bd_addr(addr);   // classic bond
    int max = le_device_db_max_count();     // LE bond(s)
    for (int i = 0; i < max; i++) {
        int type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        sm_key_t irk;
        le_device_db_info(i, &type, a, irk);
        if (type != BD_ADDR_TYPE_UNKNOWN && bd_addr_cmp(a, addr) == 0) {
            gap_delete_bonding((bd_addr_type_t)type, a);
            found = true;
        }
    }
    logi("bc250: controller %s forgotten%s\n", bd_addr_to_str(addr), found ? "" : " (wasn't known)");
    return found;
}

// ------------------------------------------------------------------ health check + recovery (v5)
// Every BT_HEALTH_PERIOD_MS we send HCI "Read Scan Enable" (harmless). The answer proves the radio is
// alive AND tells whether page scan is on, i.e. whether a paired controller can connect at all.
// We also watch incoming connection attempts: a controller that keeps knocking but never becomes
// ready means the stack is stuck even though the radio answers.
// Recovery = restart only Bluetooth: power the BTstack stack off, reset the CYW43 chip (reloads its
// firmware), run Bluepad32's setup again. The PSU line (GP15) is never touched, so the board keeps running.

#define OPC_READ_SCAN_ENABLE HCI_OPCODE(OGF_CONTROLLER_BASEBAND, 0x19)
static const hci_cmd_t cmd_read_scan_enable = {OPC_READ_SCAN_ENABLE, ""};

static btstack_packet_callback_registration_t health_cb_reg;
static volatile uint32_t h_answers;          // command-complete for our ping
static volatile uint8_t h_scan;              // last scan-enable value (bit 1 = page scan)
static volatile uint32_t h_conn_events;      // incoming connection requests / completions
static volatile uint32_t h_conn_failed;      // completions with error, or ACL dropped before ready

static uint32_t h_seen_answers, h_sent_at, h_last_try, h_last_ok, h_not_ready_since;
static bool h_waiting;
static uint8_t h_misses, h_page_off_count;
static uint32_t h_pings, h_fails_total;

// connection-attempt window
static uint32_t h_win_start, h_win_events0, h_win_failed0, h_win_ready0;

// recovery state
typedef enum { REC_IDLE, REC_HALTING, REC_STARTING } rec_state_t;
static rec_state_t rec = REC_IDLE;
static uint32_t rec_since, rec_window_start;
static uint8_t rec_in_window;
static uint32_t rec_total, rec_ok_total;
static bool bt_gave_up;
static const char* rec_reason = "";

static uint32_t ms_now(void) { return to_ms_since_boot(get_absolute_time()); }

// ---- v12.1.2: Bluetooth LE links (Xbox): longer timeout + signal strength
// A link counts as lost when nothing is heard for the "supervision timeout". BTstack's default is only 720 ms, so a
// short gap in the signal dropped the controller for 4-10 s (seen 17 Dec 2026, reason 0x08). We ask for
// BT_LE_LINK_TIMEOUT_MS instead, and once more if the controller has set a shorter one itself.
typedef struct {
    hci_con_handle_t h;        // HCI_CON_HANDLE_INVALID = free
    bd_addr_t addr;
    uint16_t interval, latency, timeout;   // units: 1.25 ms, events, 10 ms
    uint8_t asked;             // how often we asked for the longer timeout
    int8_t rssi, rssi_min;     // dBm, 0 = not measured yet
    uint32_t changed_at;
    int bat;                   // last battery level in %, -1 = unknown
    uint32_t bat_at;           // v12.3.1: battery last asked for, 0 = not yet
} le_link_t;
static le_link_t lel[MAX_PADS] = {[0 ... MAX_PADS - 1] = {.h = HCI_CON_HANDLE_INVALID}};

static le_link_t* lel_find(hci_con_handle_t h) {
    for (int i = 0; i < MAX_PADS; i++)
        if (lel[i].h == h) return &lel[i];
    return NULL;
}

static int lel_signal(const bd_addr_t addr) {   // v12.2
    for (int i = 0; i < MAX_PADS; i++)
        if (lel[i].h != HCI_CON_HANDLE_INVALID && bd_addr_cmp(lel[i].addr, addr) == 0) return lel[i].rssi;
    return 0;
}

static void lel_clear(void) {
    for (int i = 0; i < MAX_PADS; i++) lel[i].h = HCI_CON_HANDLE_INVALID;
}

static void lel_set(le_link_t* l, uint16_t interval, uint16_t latency, uint16_t timeout) {
    l->interval = interval;
    l->latency = latency;
    l->timeout = timeout;
    l->changed_at = ms_now();
}

static void lel_up(hci_con_handle_t h, const bd_addr_t addr, uint16_t interval, uint16_t latency, uint16_t timeout) {
    le_link_t* l = lel_find(h);
    if (!l) l = lel_find(HCI_CON_HANDLE_INVALID);
    if (!l) return;
    memset(l, 0, sizeof(*l));
    l->h = h;
    l->bat = -1;
    bd_addr_copy(l->addr, addr);
    lel_set(l, interval, latency, timeout);
}

static void lel_down(hci_con_handle_t h, uint8_t reason) {
    if (h == HCI_CON_HANDLE_INVALID) return;
    le_link_t* l = lel_find(h);
    if (!l) return;
    char bat[16] = "unknown";
    if (l->bat >= 0) snprintf(bat, sizeof(bat), "%d %%", l->bat);
    logi("bc250: BLE link %s %s: signal last %d dBm, weakest %d dBm, battery %s, timeout %u ms\n", bd_addr_to_str(l->addr),
         reason == ERROR_CODE_CONNECTION_TIMEOUT ? "lost (controller not heard any more)" : "ended", l->rssi, l->rssi_min,
         bat, l->timeout * 10u);
    l->h = HCI_CON_HANDLE_INVALID;
}

// v12.3.1: over Bluetooth LE the battery isn't in the controller's own reports (that was Xbox firmware before 5.x), it
// is in the standard "Battery Level" characteristic (0x2A19, in %), which has to be read.
#define UUID_BATTERY_LEVEL 0x2A19

static void lel_battery_handler(uint8_t packet_type, uint16_t channel, uint8_t* packet, uint16_t size) {
    ARG_UNUSED(channel);
    ARG_UNUSED(size);
    if (packet_type != HCI_EVENT_PACKET) return;
    if (hci_event_packet_get_type(packet) == GATT_EVENT_QUERY_COMPLETE) {
        uint8_t st = gatt_event_query_complete_get_att_status(packet);
        // "attribute not found" also ends a good read
        if (st && st != ATT_ERROR_ATTRIBUTE_NOT_FOUND) logi("bc250: battery level not read, status 0x%02x\n", st);
        return;
    }
    if (hci_event_packet_get_type(packet) != GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT) return;
    hci_con_handle_t h = gatt_event_characteristic_value_query_result_get_handle(packet);
    le_link_t* l = h == HCI_CON_HANDLE_INVALID ? NULL : lel_find(h);
    if (!l || gatt_event_characteristic_value_query_result_get_value_length(packet) < 1) return;
    int pct = gatt_event_characteristic_value_query_result_get_value(packet)[0];
    if (pct < 1 || pct > 100) return;   // 0 with a running controller = not known (e.g. no battery, on the cable)
    for (int s = 0; s < MAX_PADS; s++) {
        if (!pads[s].used || bd_addr_cmp(pads[s].mac, l->addr) != 0) continue;
        pads[s].battery = (uint8_t)(1 + (pct * 250 + 99) / 100);   // same scale as the other controllers, gives pct back
        pads[s].bat_level = 0;                                     // an exact %, not one of the four steps
    }
    if (l->bat != pct) logi("bc250: %s battery %d %%\n", bd_addr_to_str(l->addr), pct);
    l->bat = pct;
}

static void lel_task(uint32_t t) {
    static uint32_t last;
    if (t - last < BT_LE_RSSI_PERIOD_MS) return;
    // Keep clear of the health ping: only one HCI command can be on its way, and a ping that can't be sent counts as
    // a miss (three misses restart Bluetooth).
    if (h_waiting || t - h_last_try < 2000 || t - h_last_try > BT_HEALTH_PERIOD_MS - 2000) return;
    last = t;
    for (int i = 0; i < MAX_PADS; i++) {
        le_link_t* l = &lel[i];
        if (l->h == HCI_CON_HANDLE_INVALID || l->h == h_le_pending) continue;   // not while it is still being set up
        for (int s = 0; s < MAX_PADS; s++)
            if (pads[s].used && pads[s].battery && bd_addr_cmp(pads[s].mac, l->addr) == 0) {
                int p = ((int)pads[s].battery - 1) * 100 / 250;
                l->bat = p > 100 ? 100 : p;
            }
        // the controller asked for a shorter timeout after connecting: ask for ours (at most twice per link)
        if (l->timeout < BT_LE_LINK_TIMEOUT_MS / 10 && l->asked < 2 && t - l->changed_at >= 3000 && l->interval &&
            (1u + l->latency) * l->interval * 5u / 2u < BT_LE_LINK_TIMEOUT_MS) {
            l->asked++;
            l->changed_at = t;
            gap_update_connection_parameters(l->h, l->interval, l->interval, l->latency, BT_LE_LINK_TIMEOUT_MS / 10);
            continue;   // signal next time
        }
        gap_read_rssi(l->h);
        if (!l->bat_at || t - l->bat_at >= BT_LE_BATTERY_PERIOD_MS) {   // busy = try again next time
            if (gatt_client_read_value_of_characteristics_by_uuid16(lel_battery_handler, l->h, 0x0001, 0xFFFF,
                                                                    UUID_BATTERY_LEVEL) == ERROR_CODE_SUCCESS)
                l->bat_at = t ? t : 1;
        }
    }
}

static void health_hci_handler(uint8_t packet_type, uint16_t channel, uint8_t* packet, uint16_t size) {
    ARG_UNUSED(channel);
    ARG_UNUSED(size);
    if (packet_type != HCI_EVENT_PACKET) return;
    bd_addr_t a;
    switch (hci_event_packet_get_type(packet)) {
        case HCI_EVENT_COMMAND_COMPLETE:
            if (hci_event_command_complete_get_command_opcode(packet) == OPC_READ_SCAN_ENABLE) {
                const uint8_t* r = hci_event_command_complete_get_return_parameters(packet);
                h_scan = (r[0] == 0) ? r[1] : 0xFF;
                h_answers++;
            }
            break;
        case HCI_EVENT_CONNECTION_REQUEST:
            hci_event_connection_request_get_bd_addr(packet, a);
            h_conn_events++;
            logi("bc250: BT connection request from %s\n", bd_addr_to_str(a));
            break;
        case HCI_EVENT_CONNECTION_COMPLETE: {
            uint8_t st = hci_event_connection_complete_get_status(packet);
            hci_event_connection_complete_get_bd_addr(packet, a);
            h_conn_events++;
            if (st) {
                h_conn_failed++;
                logi("bc250: BT connection from %s failed, status 0x%02x\n", bd_addr_to_str(a), st);
            } else {
                h_acl_pending = true;
                h_acl_up_at = ms_now();
                logi("bc250: BT link up with %s\n", bd_addr_to_str(a));
            }
            break;
        }
        case HCI_EVENT_LE_META:   // v10: Bluetooth LE controllers (Xbox) connect this way
            if (hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_UPDATE_COMPLETE) {   // v12.1.2
                le_link_t* l = lel_find(hci_subevent_le_connection_update_complete_get_connection_handle(packet));
                uint8_t st = hci_subevent_le_connection_update_complete_get_status(packet);
                if (!l || l->h == HCI_CON_HANDLE_INVALID) break;
                if (st) {
                    logi("bc250: BLE link settings not changed, status 0x%02x\n", st);
                    break;
                }
                lel_set(l, hci_subevent_le_connection_update_complete_get_conn_interval(packet),
                        hci_subevent_le_connection_update_complete_get_conn_latency(packet),
                        hci_subevent_le_connection_update_complete_get_supervision_timeout(packet));
                logi("bc250: BLE link settings now: every %u.%02u ms, latency %u, timeout %u ms\n", l->interval * 5u / 4u,
                     l->interval * 125u % 100u, l->latency, l->timeout * 10u);
                break;
            }
            if (hci_event_le_meta_get_subevent_code(packet) != HCI_SUBEVENT_LE_CONNECTION_COMPLETE) break;
            hci_subevent_le_connection_complete_get_peer_address(packet, a);
            h_conn_events++;
            if (hci_subevent_le_connection_complete_get_status(packet)) {
                h_conn_failed++;
                logi("bc250: BLE connection to %s failed, status 0x%02x\n", bd_addr_to_str(a),
                     hci_subevent_le_connection_complete_get_status(packet));
            } else {
                h_le_pending = hci_subevent_le_connection_complete_get_connection_handle(packet);
                h_acl_pending = true;
                h_acl_up_at = ms_now();
                lel_up(h_le_pending, a, hci_subevent_le_connection_complete_get_conn_interval(packet),
                       hci_subevent_le_connection_complete_get_conn_latency(packet),
                       hci_subevent_le_connection_complete_get_supervision_timeout(packet));
                logi("bc250: BLE link up with %s (timeout %u ms)\n", bd_addr_to_str(a),
                     hci_subevent_le_connection_complete_get_supervision_timeout(packet) * 10u);
            }
            break;
        case GAP_EVENT_RSSI_MEASUREMENT: {   // v12.1.2
            hci_con_handle_t h = gap_event_rssi_measurement_get_con_handle(packet);
            le_link_t* l = h == HCI_CON_HANDLE_INVALID ? NULL : lel_find(h);
            int8_t r = (int8_t)gap_event_rssi_measurement_get_rssi(packet);
            if (!l || r >= 20) break;   // 127 = not available
            l->rssi = r;
            if (!l->rssi_min || r < l->rssi_min) l->rssi_min = r;
            break;
        }
        case HCI_EVENT_DISCONNECTION_COMPLETE: {
            hci_con_handle_t h = hci_event_disconnection_complete_get_connection_handle(packet);
            lel_down(h, hci_event_disconnection_complete_get_reason(packet));
            logi("bc250: BT link closed, reason 0x%02x\n", hci_event_disconnection_complete_get_reason(packet));
            if (h_acl_pending) h_conn_failed++;   // dropped before the controller became ready
            h_acl_pending = false;
            if (h != HCI_CON_HANDLE_INVALID && h == h_le_pending) {
                // v10: a BLE link dropped before the controller was ready. If that happened during the
                // device-info read, BTstack's single Device Information client keeps this handle and refuses
                // every later query (0x0C), and the next link usually gets the same handle -> the controller
                // never gets ready again. Reset that client. Only one BLE controller is set up at a time
                // (Bluepad32 stops scanning meanwhile), so no other query is cut off.
                h_le_pending = HCI_CON_HANDLE_INVALID;
                dis_reset_later();
                h_le_fails++;
                logi("bc250: BLE controller dropped before it was ready (%u in a row) - device-info client reset\n",
                     h_le_fails);
            }
            break;
        }
        default:
            break;
    }
}

static void health_reset_counters(uint32_t t) {
    h_waiting = false;
    h_misses = 0;
    h_page_off_count = 0;
    h_last_ok = t;
    h_last_try = t;
    h_not_ready_since = 0;
    h_acl_pending = false;
    h_le_pending = HCI_CON_HANDLE_INVALID;
    h_le_fails = 0;
    h_win_start = 0;
    lel_clear();
}

bool bt_restarting(void) { return rec != REC_IDLE; }

bool bt_stack_ready(void) { return uni_bt_setup_is_ready() && hci_get_state() == HCI_STATE_WORKING; }

// ---- v12: radio time for Wi-Fi
// The CYW43 has one radio for Wi-Fi and Bluetooth. Bluepad32 looks for new controllers all the time: a BR/EDR
// periodic inquiry (3.84 s of every 4-5 s) plus a BLE scan with window = interval (100 %). Wi-Fi then gets almost no
// air time: the page stalls for ~3 s every few seconds, firmware uploads break off ("connection idle"), rejoining
// fails with "network not found". New controllers are only taken while the pairing window is open anyway, so:
//  - pairing window open: full search, as Bluepad32 does it;
//  - closed: no inquiry (paired Classic controllers - DualSense, DS4, Switch Pro - reconnect by paging the Pico, which
//    is page scan and stays on), and the BLE scan at BT_LE_SCAN_IDLE_WINDOW / _INTERVAL (~10 %): enough to see a
//    bonded Xbox controller advertising when its button is pressed.
// Re-applied after every Bluetooth (re)start, because Bluepad32 starts the full search again then.
void bt_radio_task(uint32_t t) {
    static int applied = -1;   // 1 = full search (pairing), 0 = idle, -1 = not applied since the stack came up
    static uint32_t ready_since, checked;
    if (t - checked < 200) return;
    checked = t;
    if (!bt_stack_ready() || rec != REC_IDLE) {
        ready_since = 0;
        applied = -1;
        return;
    }
    if (!ready_since) ready_since = t | 1u;
    if (t - ready_since < 1000) return;   // let Bluepad32 finish starting its own search first
    int want = bt_pairing_active() ? 1 : 0;
    if (want == applied) return;
    applied = want;
    if (want) {
        gap_set_scan_parameters(0, 48, 48);   // Bluepad32's own values (30 ms every 30 ms)
        uni_bt_bredr_scan_start();
        logi("bc250: radio: searching for new controllers (pairing window)\n");
    } else {
        uni_bt_bredr_scan_stop();
        gap_set_scan_parameters(0, BT_LE_SCAN_IDLE_INTERVAL, BT_LE_SCAN_IDLE_WINDOW);
        logi("bc250: radio: search for new controllers off - more air time for Wi-Fi (paired controllers still reconnect)\n");
    }
}

static void bt_restart(uint32_t t, const char* why) {
    if (rec != REC_IDLE || bt_gave_up) return;
    if (!rec_window_start || t - rec_window_start >= BT_RESTART_WINDOW_MS) {
        rec_window_start = t;
        rec_in_window = 0;
    }
    if (rec_in_window >= BT_RESTART_MAX_IN_WINDOW) {
        logi("bc250: BT restart: %s - but already restarted %u times recently, giving up (Pico restarts after power-off)\n",
             why, rec_in_window);
        bt_gave_up = true;
        return;
    }
    rec_in_window++;
    rec_total++;
    rec_reason = why;
    logi("bc250: BT restart #%lu: %s - stopping Bluetooth\n", (unsigned long)rec_total, why);
    for (int i = 0; i < MAX_PADS; i++)
        if (bs[i].dev) uni_hid_device_disconnect(bs[i].dev);
    hci_power_control(HCI_POWER_OFF);
    rec = REC_HALTING;
    rec_since = t;
}

void bt_restart_now(void) { bt_restart(ms_now(), "requested over the log port"); }

static bool health_fail(const char* why) {
    h_fails_total++;
    bt_restart(ms_now(), why);
    return !bt_gave_up;
}

// Returns false once Bluetooth is beyond self-repair (main.c then restarts the Pico, PSU off only).
bool bt_health_task(uint32_t t) {
    // ---- recovery in progress
    if (rec == REC_HALTING) {
        if (hci_get_state() == HCI_STATE_OFF) {
            logi("bc250: BT restart: stack off after %lu ms, resetting the radio chip\n", (unsigned long)(t - rec_since));
            cyw43_deinit(&cyw43_state);   // WL_REG_ON low; next use powers it up and reloads the firmware
            net_radio_was_reset();        // v8: Wi-Fi went down with the chip; rejoin afterwards
            for (int i = 0; i < MAX_PADS; i++)   // in case a disconnect callback never came
                if (pads[i].used || bs[i].dev) p_on_device_disconnected_slot(i);
            uni_bt_setup();               // Bluepad32 setup again (supports repeated calls) -> HCI power on
            rec = REC_STARTING;
            rec_since = t;
        } else if (t - rec_since >= BT_RESTART_STOP_MS) {
            logi("bc250: BT restart: stack did not stop within %u ms - giving up\n", BT_RESTART_STOP_MS);
            rec = REC_IDLE;
            bt_gave_up = true;
        }
        return !bt_gave_up;
    }
    if (rec == REC_STARTING) {
        if (uni_bt_setup_is_ready() && hci_get_state() == HCI_STATE_WORKING) {
            rec = REC_IDLE;
            rec_ok_total++;
            logi("bc250: BT restart: Bluetooth is back after %lu ms\n", (unsigned long)(t - rec_since));
            health_reset_counters(t);
        } else if (t - rec_since >= BT_RESTART_START_MS) {
            logi("bc250: BT restart: Bluetooth did not come back within %u ms - giving up\n", BT_RESTART_START_MS);
            rec = REC_IDLE;
            bt_gave_up = true;
        }
        return !bt_gave_up;
    }
    if (bt_gave_up) return false;

    // ---- stack must be up (Bluepad32 treats any HCI event as "next setup step", so no pings before)
    if (!uni_bt_setup_is_ready() || hci_get_state() != HCI_STATE_WORKING) {
        if (!h_not_ready_since) h_not_ready_since = t ? t : 1;
        if (t - h_not_ready_since >= BT_HEALTH_NOT_READY_MS) {
            h_not_ready_since = 0;
            return health_fail("stack not running");
        }
        return true;
    }
    h_not_ready_since = 0;
    if (!h_last_ok) h_last_ok = t;
    kb_task(t);   // v6: put back pairing keys Bluepad32 deleted
    lel_task(t);   // v12.1.2

    // ---- ping answers
    if (h_waiting) {
        if (h_answers != h_seen_answers) {
            h_seen_answers = h_answers;
            h_waiting = false;
            h_misses = 0;
            h_last_ok = t;
            int connected = 0;
            for (int i = 0; i < MAX_PADS; i++) connected += pads[i].used;
            if (h_scan != 0xFF && !(h_scan & 0x02) && connected < MAX_PADS) {
                h_page_off_count++;
                logi("bc250: BT health: page scan is OFF (scan_enable=0x%02x) - controllers can't connect\n", h_scan);
                if (h_page_off_count == 1) {
                    gap_connectable_control(1);   // cheap fix first
                } else {
                    h_page_off_count = 0;
                    return health_fail("page scan stayed off");
                }
            } else {
                h_page_off_count = 0;
            }
        } else if (t - h_sent_at >= BT_HEALTH_TIMEOUT_MS) {
            h_waiting = false;
            h_misses++;
            logi("bc250: BT health: no answer (%u in a row)\n", h_misses);
        }
    }
    if (!h_waiting && t - h_last_try >= BT_HEALTH_PERIOD_MS) {
        h_last_try = t;
        if (hci_can_send_command_packet_now() && hci_send_cmd(&cmd_read_scan_enable) == ERROR_CODE_SUCCESS) {
            h_seen_answers = h_answers;
            h_waiting = true;
            h_sent_at = t;
            h_pings++;
        } else {
            h_misses++;
            logi("bc250: BT health: HCI busy (%u in a row)\n", h_misses);
        }
    }
    if (h_misses >= BT_HEALTH_MAX_MISSES) {
        h_misses = 0;
        return health_fail("radio stopped answering");
    }

    // ---- a controller links up but never becomes ready
    if (h_acl_pending && t - h_acl_up_at >= BT_CONNECT_STUCK_MS) {
        h_acl_pending = false;
        return health_fail("controller linked up but never became ready");
    }
    // ---- v10: BLE controller keeps dropping before it is ready (no time window: reconnects can be minutes apart)
    if (h_le_fails >= BT_LE_FAILS_MAX) {
        h_le_fails = 0;
        return health_fail("BLE controller keeps dropping before it is ready");
    }
    // ---- a controller keeps knocking without getting in
    if (!h_win_start && (h_conn_events != h_win_events0 || h_conn_failed != h_win_failed0)) {
        h_win_start = t ? t : 1;
        h_win_events0 = h_conn_events;
        h_win_failed0 = h_conn_failed;
        h_win_ready0 = h_ready_events;
    }
    if (h_win_start) {
        if (h_ready_events != h_win_ready0) {
            h_win_start = 0;   // someone got in: fine
            h_win_events0 = h_conn_events;
            h_win_failed0 = h_conn_failed;
        } else if (h_conn_failed - h_win_failed0 >= BT_CONNECT_FAILS_MAX) {
            h_win_start = 0;
            h_win_events0 = h_conn_events;
            h_win_failed0 = h_conn_failed;
            return health_fail("controller keeps trying to connect but fails");
        } else if (t - h_win_start >= BT_CONNECT_WINDOW_MS) {
            h_win_start = 0;
            h_win_events0 = h_conn_events;
            h_win_failed0 = h_conn_failed;
        }
    }
    return true;
}

void bt_health_status(uint32_t t, char* buf, int len) {
    int n = 0;
    for (int i = 0; i < MAX_PADS; i++) n += pads[i].used;
    snprintf(buf, (size_t)len,
             "bt ready=%d hci=%d scan=0x%02x pings=%lu last_ok=%lus ago conn_try=%lu conn_fail=%lu bt_restarts=%lu/%lu keys_restored=%lu%s pads=%d",
             uni_bt_setup_is_ready(), (int)hci_get_state(), h_scan, (unsigned long)h_pings,
             h_last_ok ? (unsigned long)((t - h_last_ok) / 1000) : 0ul, (unsigned long)h_conn_events,
             (unsigned long)h_conn_failed, (unsigned long)rec_ok_total, (unsigned long)rec_total,
             (unsigned long)kb_restores, bt_gave_up ? " GAVE-UP" : "", n);
    for (int i = 0; i < MAX_PADS; i++) {   // v12.1.2
        int k = (int)strlen(buf);
        if (lel[i].h != HCI_CON_HANDLE_INVALID && lel[i].rssi && k < len - 1)
            snprintf(buf + k, (size_t)(len - k), " signal=%ddBm(weakest %d)", lel[i].rssi, lel[i].rssi_min);
    }
}

void bt_health_info(uint32_t t, bt_health_t* h) {
    h->ready = bt_stack_ready();
    h->last_ok_s = h_last_ok ? (t - h_last_ok) / 1000 : 0;
    h->conn_try = h_conn_events;
    h->conn_fail = h_conn_failed;
    h->repairs_ok = rec_ok_total;
    h->repairs = rec_total;
    h->keys_restored = kb_restores;
    h->gave_up = bt_gave_up;
}

// ------------------------------------------------------------------ API

void bt_bridge_start(void) {
    uni_platform_set_custom(&platform);
    uni_init(0, NULL);
    health_cb_reg.callback = health_hci_handler;
    hci_add_event_handler(&health_cb_reg);
}

void bt_disconnect_all(void) {
    for (int i = 0; i < MAX_PADS; i++)
        if (bs[i].dev) uni_hid_device_disconnect(bs[i].dev);
}

void bt_rumble(uint8_t slot, uint8_t strong, uint8_t weak) {
    bt_rumble_ms(slot, strong, weak, (strong || weak) ? RUMBLE_DURATION_MS : 1);
}

void bt_rumble_ms(uint8_t slot, uint8_t strong, uint8_t weak, uint16_t ms) {   // v12: a short confirmation buzz
    if (slot >= MAX_PADS) return;
    uni_hid_device_t* d = bs[slot].dev;
    if (!d || !d->report_parser.play_dual_rumble) return;
    d->report_parser.play_dual_rumble(d, 0, ms, weak, strong);
}
