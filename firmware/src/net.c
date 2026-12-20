#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bt_bridge.h"
#include "buzzer.h"
#include "dhcpd.h"
#include "dnsd.h"
#include "ota.h"
#include "web_assets.h"
#include "lwip/apps/mdns.h"
#include "lwip/apps/mqtt.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/tcp.h"
#include "pico/cyw43_arch.h"
#include "pico/unique_id.h"
#include "settings.h"
#include "log.h"

// v12: one firmware for everyone - Home Assistant is built in and switched on in Settings (was a separate
// bc250_power_ha.uf2 with the version "vN-ha")
#define FW_VERSION BC250_FW_VERSION

// ================================================================== Wi-Fi
// Normal: join the saved network (station). Setup: the Pico's own hotspot "BC250-setup" with a settings page
// at http://192.168.4.1 - when no network is saved yet, or when the saved one has failed for WIFI_FAIL_TO_SETUP_MS
// (then for SETUP_HOTSPOT_MS, after which joining is tried again).
typedef enum { W_OFF, W_CONNECTING, W_UP } wifi_state_t;
static wifi_state_t w = W_OFF;
static uint32_t w_deadline, w_retry_at;
static uint32_t seen_settings = 0xFFFFFFFFu;
static bool sta_enabled, mdns_inited, mdns_on_netif, http_started;
static bool ap_on;                 // setup hotspot running
static uint32_t ap_until;          // 0 = no forced hotspot period
static uint32_t sta_fail_since;    // saved network not reachable since (0 = fine / not trying)
static bool change_pending;
static bool setup_scanned;         // network list taken before opening the hotspot
static uint8_t ap_channel;         // channel the hotspot runs on (0 = not running)
static void wtest_abort(const char* why);
static uint32_t req_until;         // Wi-Fi requested until (0 = no request)

static bool console_on;            // for WIFI_MODE_WHILE_OFF
static uint32_t start_hold_until;  // v12.5: console starting: Wi-Fi on until then (0 = no)

static uint32_t now_ms_net(void) { return to_ms_since_boot(get_absolute_time()); }

const char* net_mode_name(int mode) {
    switch (mode) {
        case WIFI_MODE_ALWAYS: return "always on";
        case WIFI_MODE_WHILE_OFF: return "automatic";   // v12.6 (was "only while the console is off")
        case WIFI_MODE_ON_REQUEST: return "only when turned on";
        default: return "off";
    }
}

void net_wifi_request(void) {
    req_until = now_ms_net() + WIFI_REQUEST_MS;
    if (!req_until) req_until = 1;
    printf("bc250: wifi: turned on for %lu min%s\n", (unsigned long)(WIFI_REQUEST_MS / 60000),
           settings.ssid[0] ? " (after the last use of the page)" : " - join BC250-setup on your phone");
}

// ---- v12.6: the phone page moves between the Pico (console off) and SteamOS (console on, over USB), see config.h
static char page_ip[16];           // SteamOS' address, kept while the console is off: the open page needs both
static char pico_ip[16];           // the Pico's last address, for the same reason
static uint32_t page_at;           // last sign of life
static bool page_seen;             // since the console was switched on
static bool page_lost_logged;
static struct hconn* up_conn;      // the connection uploading a firmware (one at a time)
static uint32_t console_off_at;    // for a firmware that waits for the console to go off (up_task)
static bool stopping;              // shutdown under way
static uint32_t bye_until, prepare_until;   // 0 = no
static void ctest_abort(const char* why);
static uint8_t scan_req;           // search for networks although Wi-Fi is off: 1 = wanted, 2 = running

static bool until(uint32_t t, uint32_t end) { return end && (int32_t)(t - end) < 0; }
static uint32_t at(uint32_t t) { return t ? t : 1; }
static bool page_lost(uint32_t t) { return console_on && page_seen && ms_since(t, page_at) > PAGE_LOST_MS; }

void net_prepare(void) { prepare_until = at(now_ms_net() + WIFI_PREPARE_MS); }

void net_page(const char* a) {
    uint32_t t = now_ms_net();
    ip4_addr_t ip;
    if (strcmp(a, "bye") == 0) {          // SteamOS is shutting down (from its own menu): take the page over
        if (!bye_until) printf("bc250: page: SteamOS is shutting down - Wi-Fi on\n");
        bye_until = at(t + PAGE_BYE_MAX_MS);
        page_seen = false;
        ctest_abort("the console is shutting down");
    } else if (strcmp(a, "off") == 0) {   // service stopped on purpose (update, removed): not a crash
        page_seen = false;
        bye_until = 0;
    } else if (strlen(a) < sizeof(page_ip) && ip4addr_aton(a, &ip)) {
        if (!console_on) return;
        if (!page_seen) printf("bc250: page: SteamOS has it (http://%s)\n", a);
        else if (page_lost_logged) printf("bc250: page: SteamOS answers again\n");
        page_seen = true;
        page_lost_logged = false;
        page_at = t;
        bye_until = 0;
        snprintf(page_ip, sizeof(page_ip), "%s", a);
    }
}

void net_console_state(bool on, bool stop) {
    if (stop || on != console_on) ctest_abort("the console is shutting down");
    stopping = stop;
    if (on != console_on) {
        console_off_at = now_ms_net();
        if (!on && !up_conn) ota_cancel();   // half a firmware over USB: the console is gone
        page_seen = page_lost_logged = false;
        bye_until = prepare_until = 0;
    }
    if (on && !console_on) {   // v12.5.1: stays on until the console is ready, however it was switched on
        start_hold_until = now_ms_net() + READY_WAIT_MS + WIFI_WHILE_OFF_GRACE_MS;
        if (!start_hold_until) start_hold_until = 1;
    }
    console_on = on;
    if (!on) start_hold_until = 0;
}

void net_console_ready(void) {   // long enough for the page to see it
    if (!start_hold_until) return;
    start_hold_until = now_ms_net() + WIFI_WHILE_OFF_GRACE_MS;
    if (!start_hold_until) start_hold_until = 1;
}

static bool req_active(uint32_t t) { return until(t, req_until); }

// May Wi-Fi run right now? A request turns it on in every mode.
static bool wifi_allowed(uint32_t t) {
    if (req_active(t)) return true;
    switch (settings.wifi_mode) {
        case WIFI_MODE_ALWAYS: return true;
        case WIFI_MODE_WHILE_OFF:
            return !console_on || stopping || until(t, start_hold_until) || until(t, bye_until) || until(t, prepare_until) ||
                   page_lost(t);
        default: return false;
    }
}

static char id_hex[8];   // last 3 bytes of the board id, e.g. "a1b2c3"

static struct netif* sta_netif(void) { return &cyw43_state.netif[CYW43_ITF_STA]; }
static struct netif* ap_netif(void) { return &cyw43_state.netif[CYW43_ITF_AP]; }

void net_notify_change(void) { change_pending = true; }

void net_radio_was_reset(void) {
    sta_enabled = false;   // the chip lost its Wi-Fi state; the netifs were removed
    mdns_on_netif = false;
    scan_req = 0;
    ctest_abort("the radio was reset - try again");   // v12.6
    if (ap_on) {
        dhcpd_stop();
        dnsd_stop();
        ap_on = false;      // restarted by wifi_task
        wtest_abort("radio was reset - try again");
    }
    if (w != W_OFF) {
        w = W_CONNECTING;
        w_retry_at = 0;
        w_deadline = 0;
    }
}

static void http_start(void);
static void mqtt_on_wifi(bool up);
static bool scanning;
static void scan_start(uint32_t t);
static void scan_task(uint32_t t);
static int setup_channel(void);
static int json_str(char* out, int n, const char* s);

// v12.6: how the last try to join the saved network ended: "" = not tried since the Pico started, "ok", or what went wrong
static char last_join[64];
static int32_t last_rssi;
static const char* join_error(int ls) {
    return ls == CYW43_LINK_BADAUTH ? "wrong password"
           : ls == CYW43_LINK_NONET ? "network not found (out of range, or 5 GHz only?)"
                                    : "the network refused the connection";
}
static void joined(const char* r) { snprintf(last_join, sizeof(last_join), "%s", r); }

static void sta_stop(void) {
    if (w == W_UP) mqtt_on_wifi(false);
    if (sta_enabled) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        cyw43_arch_disable_sta_mode();
        sta_enabled = false;
        mdns_on_netif = false;
    }
    w = W_OFF;
    w_deadline = 0;
}

static void ap_start(void) {
    sta_stop();
    bool open = SETUP_HOTSPOT_PASSWORD[0] == 0;
    // The radio has one channel: when the Wi-Fi check (below) joins the home network while the hotspot runs, the
    // hotspot has to move to that network's channel and the phone may drop off for a moment. So start it on the
    // channel the home network most likely uses (the saved network, else the strongest one around).
    ap_channel = (uint8_t)setup_channel();
    cyw43_wifi_ap_set_channel(&cyw43_state, ap_channel);
    cyw43_arch_enable_ap_mode(SETUP_HOTSPOT_SSID, open ? NULL : SETUP_HOTSPOT_PASSWORD,
                              open ? CYW43_AUTH_OPEN : CYW43_AUTH_WPA2_AES_PSK);
    dhcpd_start(ap_netif());
    dnsd_start(ap_netif());   // captive portal: every name -> 192.168.4.1
    http_start();
    ap_on = true;
    printf("bc250: wifi: setup hotspot on (channel %u) - join '%s'%s, the setup page opens by itself (or http://192.168.4.1)\n",
           ap_channel, SETUP_HOTSPOT_SSID, open ? "" : " (password " SETUP_HOTSPOT_PASSWORD ")");
}

static void ap_stop(void) {
    if (!ap_on) return;
    wtest_abort("setup hotspot closed");
    dhcpd_stop();
    dnsd_stop();
    cyw43_arch_disable_ap_mode();
    ap_on = false;
    printf("bc250: wifi: setup hotspot off\n");
}

static bool wifi_settings_changed(bool first);

static void wifi_start(uint32_t t) {
    if (!sta_enabled) {
        cyw43_arch_enable_sta_mode();
        sta_enabled = true;
        mdns_on_netif = false;
    }
    int auth = settings.pass[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
    int r = cyw43_arch_wifi_connect_async(settings.ssid, settings.pass[0] ? settings.pass : NULL, auth);
    printf("bc250: wifi: connecting to '%s'%s\n", settings.ssid, r ? " (start failed)" : "");
    w = W_CONNECTING;
    w_deadline = t + 30000;
    w_retry_at = t + 30000;
    if (!sta_fail_since) sta_fail_since = t ? t : 1;
}

// ---- Wi-Fi check during setup (v9)
// The setup page doesn't just save the network: the Pico first joins it *while the hotspot keeps running*
// (the radio can do both at once). Only when that works is the network saved and the hotspot closed - after the
// page has shown the result. Wrong password / network not found: nothing is saved, the hotspot stays, the page
// says what went wrong and you can try again.
typedef enum { WT_IDLE, WT_START, WT_RUNNING, WT_OK, WT_FAIL } wtest_state_t;
static struct {
    wtest_state_t st;
    char ssid[33];
    char pass[64];
    uint32_t deadline;     // give up then
    uint32_t done_at;      // result reached
    bool shown;            // the page has fetched the final result
    uint32_t seq;          // bumped per check, so the page knows which result it sees
    char msg[96];          // failure reason / address on success
} wt;

static void wtest_abort(const char* why) {
    if (wt.st != WT_START && wt.st != WT_RUNNING) return;
    wt.st = WT_FAIL;
    wt.done_at = now_ms_net();
    snprintf(wt.msg, sizeof(wt.msg), "%s", why);
    printf("bc250: wifi: check of '%s' stopped (%s)\n", wt.ssid, why);
}

// Start a check (setup page). Returns false if no hotspot is running.
static bool wtest_begin(const char* ssid, const char* pass) {
    if (!ap_on || !ssid[0]) return false;
    snprintf(wt.ssid, sizeof(wt.ssid), "%s", ssid);
    snprintf(wt.pass, sizeof(wt.pass), "%s", pass);
    wt.st = WT_START;
    wt.shown = false;
    wt.msg[0] = 0;
    wt.seq++;
    return true;
}

static void wtest_task(uint32_t t) {
    if (wt.st == WT_START) {
        if (scanning) return;   // let a running scan finish first
        if (!sta_enabled) {
            cyw43_arch_enable_sta_mode();
            sta_enabled = true;
            mdns_on_netif = false;
        } else {
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        }
        int auth = wt.pass[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
        int r = cyw43_arch_wifi_connect_async(wt.ssid, wt.pass[0] ? wt.pass : NULL, auth);
        printf("bc250: wifi: checking '%s' (setup hotspot stays on)%s\n", wt.ssid, r ? " - start failed" : "");
        if (r) {
            wt.st = WT_FAIL;
            wt.done_at = t;
            snprintf(wt.msg, sizeof(wt.msg), "the radio didn't start the connection - try again");
            return;
        }
        wt.st = WT_RUNNING;
        wt.deadline = t + WIFI_TEST_MS;
        // a fallback hotspot period must not end in the middle of the check
        if (ap_until && (int32_t)(ap_until - (t + WIFI_TEST_MS + WIFI_TEST_SHOW_MS)) < 0)
            ap_until = t + WIFI_TEST_MS + WIFI_TEST_SHOW_MS;
        return;
    }
    if (wt.st != WT_RUNNING) return;

    int ls = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    const char* why = NULL;
    if (ls == CYW43_LINK_UP) {
        snprintf(wt.msg, sizeof(wt.msg), "%s", ip4addr_ntoa(netif_ip4_addr(sta_netif())));
        printf("bc250: wifi: check ok - '%s' works, address %s; saving it\n", wt.ssid, wt.msg);
        wt.st = WT_OK;
        wt.done_at = t;
        // Save it. The station stays connected; wifi_task keeps the hotspot until the page has shown the result.
        snprintf(settings.ssid, sizeof(settings.ssid), "%s", wt.ssid);
        snprintf(settings.pass, sizeof(settings.pass), "%s", wt.pass);
        settings_save();
        memset(wt.pass, 0, sizeof(wt.pass));
        return;
    }
    if (ls == CYW43_LINK_BADAUTH) why = "wrong password";
    else if (ls == CYW43_LINK_NONET) why = "network not found (out of range, or 5 GHz only?)";
    else if (ls == CYW43_LINK_FAIL) why = "the network refused the connection";
    else if ((int32_t)(t - wt.deadline) >= 0)
        why = (ls == CYW43_LINK_JOIN || ls == CYW43_LINK_NOIP) ? "joined, but the router gave no address (DHCP)"
                                                               : "no answer from the network";
    if (!why) return;
    printf("bc250: wifi: check of '%s' failed: %s - nothing saved, setup hotspot stays on\n", wt.ssid, why);
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    wt.st = WT_FAIL;
    wt.done_at = t;
    snprintf(wt.msg, sizeof(wt.msg), "%s", why);
    memset(wt.pass, 0, sizeof(wt.pass));
}

static int wtest_json(char* b, int n) {
    static const char* names[] = {"idle", "checking", "checking", "ok", "failed"};
    char ss[80], m[120];
    json_str(ss, sizeof(ss), wt.ssid);
    json_str(m, sizeof(m), wt.msg);
    if (wt.st == WT_OK || wt.st == WT_FAIL) wt.shown = true;
    return snprintf(b, (size_t)n, "{\"state\":\"%s\",\"seq\":%lu,\"ssid\":%s,\"msg\":%s,\"left\":%ld}", names[wt.st],
                    (unsigned long)wt.seq, ss, m,
                    wt.st == WT_RUNNING ? (long)((int32_t)(wt.deadline - now_ms_net()) / 1000) : 0L);
}

// ---- v12.6: "Test connection" from SteamOS over USB, while the console is on (no hotspot involved)
// Joins the saved network, or a new one that is saved only if joining works; then tries to reach USB_TEST_HOST. Stays
// connected until SteamOS has opened the Pico's page (POST /api/wifi_test_done) or USB_TEST_HOLD_MS.
typedef enum { CT_IDLE, CT_START, CT_JOIN, CT_NET, CT_HOLD } ctest_state_t;
static struct {
    ctest_state_t st;
    bool fresh, ok, retried, sock_done, sock_ok;
    char ssid[33], pass[64], ip[16], msg[96], inet[8];
    uint32_t seq, deadline, retry_at;
    struct tcp_pcb* pcb;
    ip_addr_t host;
} ct;

static void ct_sock_close(void) {
    if (!ct.pcb) return;
    tcp_arg(ct.pcb, NULL);
    tcp_err(ct.pcb, NULL);
    tcp_abort(ct.pcb);
    ct.pcb = NULL;
}

static bool ctest_begin(const char* ssid, const char* pass, const char** err) {
    if (ct.st != CT_IDLE) return *err = "A test is already running", false;
    if (stopping || bye_until) return *err = "The console is shutting down", false;
    if (!ssid[0] && !settings.ssid[0]) return *err = "No network is set", false;
    ct.fresh = ssid[0] != 0;
    snprintf(ct.ssid, sizeof(ct.ssid), "%s", ct.fresh ? ssid : settings.ssid);
    snprintf(ct.pass, sizeof(ct.pass), "%s", ct.fresh ? pass : settings.pass);
    ct.ok = ct.retried = false;
    ct.ip[0] = ct.msg[0] = ct.inet[0] = 0;
    ct.seq++;
    ct.st = CT_START;
    return true;
}

static void ctest_end(bool ok, const char* msg) {   // result; the connection is closed by wifi_task if it isn't needed
    ct_sock_close();
    ct.ok = ok;
    snprintf(ct.msg, sizeof(ct.msg), "%s", msg);
    memset(ct.pass, 0, sizeof(ct.pass));
    ct.st = CT_IDLE;
}

static void ctest_abort(const char* why) {
    if (ct.st == CT_IDLE) return;
    bool ok = ct.st == CT_HOLD;
    if (!ok) printf("bc250: wifi: test stopped (%s)\n", why);
    ctest_end(ok, ok ? "" : why);
    if (!ok) sta_stop();
}

static void ct_connect(uint32_t t) {
    int auth = ct.pass[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
    cyw43_arch_wifi_connect_async(ct.ssid, ct.pass[0] ? ct.pass : NULL, auth);
    ct.retry_at = 0;
    (void)t;
}

static err_t ct_connected(void* arg, struct tcp_pcb* pcb, err_t err) {
    (void)arg;
    (void)pcb;
    ct.sock_ok = err == ERR_OK;
    ct.sock_done = true;   // closed in ctest_task, not inside lwIP's callback
    return ERR_OK;
}
static void ct_error(void* arg, err_t err) {
    (void)arg;
    (void)err;
    ct.pcb = NULL;   // freed by lwIP
    ct.sock_done = true;
}
static void ct_open(void) {
    ct.pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (!ct.pcb) {
        ct.sock_done = true;
        return;
    }
    tcp_err(ct.pcb, ct_error);
    if (tcp_connect(ct.pcb, &ct.host, 80, ct_connected) != ERR_OK) {
        ct_sock_close();
        ct.sock_done = true;
    }
}
static void ct_found(const char* name, const ip_addr_t* ip, void* arg) {
    (void)name;
    if (ct.st != CT_NET || (uint32_t)(uintptr_t)arg != ct.seq) return;   // a late answer to an older test
    if (!ip) {
        ct.sock_done = true;
        return;
    }
    ct.host = *ip;
    ct_open();
}

// Returns true while the test has the radio
static bool ctest_task(uint32_t t) {
    if (ct.st == CT_IDLE) return false;
    if (ct.st == CT_START) {
        if (scanning) return true;
        if (ap_on) ap_stop();
        printf("bc250: wifi: testing '%s'\n", ct.ssid);
        ct.deadline = t + WIFI_TEST_MS;
        ct.st = CT_JOIN;
        if (ct.fresh || w != W_UP) {
            sta_stop();
            cyw43_arch_enable_sta_mode();
            sta_enabled = true;
            mdns_on_netif = false;
            ct_connect(t);
        }
    }
    if (ct.st == CT_JOIN) {
        int ls = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (ls == CYW43_LINK_UP) {
            snprintf(ct.ip, sizeof(ct.ip), "%s", ip4addr_ntoa(netif_ip4_addr(sta_netif())));
            snprintf(pico_ip, sizeof(pico_ip), "%s", ct.ip);
            cyw43_wifi_get_rssi(&cyw43_state, &last_rssi);
            joined("ok");
            http_start();
            if (ct.fresh) {
                snprintf(settings.ssid, sizeof(settings.ssid), "%s", ct.ssid);
                snprintf(settings.pass, sizeof(settings.pass), "%s", ct.pass);
                settings_save();
                seen_settings = settings_version;   // already connected to it: nothing to rejoin
                wifi_settings_changed(false);
            }
            printf("bc250: wifi: test: joined, address %s%s\n", ct.ip, ct.fresh ? " - network saved" : "");
            ct.st = CT_NET;
            ct.sock_done = ct.sock_ok = false;
            ct.deadline = t + USB_TEST_NET_MS;
            err_t e = dns_gethostbyname(USB_TEST_HOST, &ct.host, ct_found, (void*)(uintptr_t)ct.seq);
            if (e == ERR_OK) ct_open();
            else if (e != ERR_INPROGRESS) ct.sock_done = true;
            return true;
        }
        const char* why = NULL;
        bool failed = ls == CYW43_LINK_BADAUTH || ls == CYW43_LINK_NONET || ls == CYW43_LINK_FAIL;
        if (ct.retry_at) {
            if ((int32_t)(t - ct.retry_at) >= 0) {
                ct.retried = true;
                cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
                ct_connect(t);
            }
        } else if (failed && !ct.retried) {   // the first try after switching the radio on often misses the network
            ct.retry_at = at(t + 2000);
        } else if (failed) {
            why = join_error(ls);
        }
        if (!why && (int32_t)(t - ct.deadline) >= 0)
            why = ls == CYW43_LINK_JOIN || ls == CYW43_LINK_NOIP ? "joined, but the router gave no address (DHCP)"
                                                                : "no answer from the network";
        if (!why) return true;
        printf("bc250: wifi: test failed: %s%s\n", why, ct.fresh ? " - nothing saved" : "");
        if (!ct.fresh) joined(why);
        ctest_end(false, why);
        sta_stop();
        w_retry_at = t;
        return true;
    }
    if (ct.st == CT_NET) {
        if (!ct.sock_done && (int32_t)(t - ct.deadline) < 0) return true;
        snprintf(ct.inet, sizeof(ct.inet), "%s", ct.sock_ok ? "ok" : "failed");
        ct_sock_close();
        printf("bc250: wifi: test: %s %s\n", USB_TEST_HOST, ct.sock_ok ? "reached" : "not reached (no internet)");
        ct.st = CT_HOLD;
        ct.deadline = t + USB_TEST_HOLD_MS;
        return true;
    }
    if ((int32_t)(t - ct.deadline) < 0) return true;   // CT_HOLD
    ctest_end(true, "");
    return false;   // wifi_task keeps the connection or closes it, as the mode says
}

static int ctest_json(char* b, int n) {
    char ss[80], m[120];
    json_str(ss, sizeof(ss), ct.ssid);
    json_str(m, sizeof(m), ct.msg);
    bool run = ct.st == CT_START || ct.st == CT_JOIN || ct.st == CT_NET;
    return snprintf(b, (size_t)n, "{\"state\":\"%s\",\"seq\":%lu,\"ssid\":%s,\"msg\":%s,\"ip\":\"%s\",\"inet\":\"%s\",\"fresh\":%s}",
                    !ct.seq ? "idle" : run ? "checking" : ct.ok || ct.st == CT_HOLD ? "ok" : "failed",
                    (unsigned long)ct.seq, ss, m, ct.ip, ct.inet, ct.fresh ? "true" : "false");
}

// v12: settings are saved for many reasons (sound level, auto-off, PIN...). Only a different network name or
// password means rejoining: before, every save dropped Wi-Fi for ~10 s (the page lost the Pico after each change).
static bool wifi_settings_changed(bool first) {
    static char ss[sizeof(settings.ssid)], pw[sizeof(settings.pass)];
    bool changed = first || strcmp(ss, settings.ssid) != 0 || strcmp(pw, settings.pass) != 0;
    memcpy(ss, settings.ssid, sizeof(ss));
    memcpy(pw, settings.pass, sizeof(pw));
    return changed;
}

static void wifi_task(uint32_t t) {
    if (settings_version != seen_settings) {   // new / changed settings
        bool first = seen_settings == 0xFFFFFFFFu;
        seen_settings = settings_version;
        if (!wifi_settings_changed(first)) goto settings_done;   // nothing for Wi-Fi (the mode is checked below)
        joined("");   // v12.6: another network / password: not tried yet
        sta_fail_since = 0;
        if (ap_on && settings.ssid[0] && wt.st == WT_OK && t - wt.done_at < 1000) {
            ap_until = t + WIFI_TEST_SHOW_MS;   // checked + saved: hotspot stays until the page has shown it
        } else if (ap_on && settings.ssid[0]) {
            wtest_abort("settings saved");
            ap_until = t + 3000;   // let the settings page get its answer, then switch to the network
        } else {
            ap_until = 0;
            if (!first && w != W_OFF) sta_stop();
            w_retry_at = t;
        }
    }
settings_done:
    if (bt_restarting()) return;   // the radio chip is being reset
    if (page_lost(t) && !page_lost_logged) {
        page_lost_logged = true;
        printf("bc250: page: lost the SteamOS page for %lu s (frozen?) - Wi-Fi on\n", (unsigned long)(PAGE_LOST_MS / 1000));
    }
    if (ctest_task(t)) return;   // v12.6

    // ---- Wi-Fi allowed at all right now? (Settings: always / only while console off / only when turned on / off)
    if (!wifi_allowed(t)) {
        // v12.6: the Wi-Fi page (through SteamOS) wants the list of networks: radio on just for the search
        if (scan_req) {
            if (!sta_enabled) {
                cyw43_arch_enable_sta_mode();
                sta_enabled = true;
                mdns_on_netif = false;
            }
            if (scan_req == 1) {
                scan_req = 2;
                scan_start(t);
            }
            if (scanning) return;
            scan_req = 0;
        }
        if (ap_on || sta_enabled || w != W_OFF) {
            if (ap_on) ap_stop();
            sta_stop();
            printf("bc250: wifi: off (%s)\n", net_mode_name(settings.wifi_mode));
        }
        req_until = 0;
        sta_fail_since = 0;
        ap_until = 0;
        setup_scanned = false;
        return;
    }

    // ---- which mode?
    bool want_ap = !settings.ssid[0] || (ap_until && (int32_t)(t - ap_until) < 0);
    if (settings.ssid[0] && !ap_on && sta_fail_since && t - sta_fail_since >= WIFI_FAIL_TO_SETUP_MS) {
        printf("bc250: wifi: '%s' not reachable for %lu min - setup hotspot for %lu min\n", settings.ssid,
               (unsigned long)(WIFI_FAIL_TO_SETUP_MS / 60000), (unsigned long)(SETUP_HOTSPOT_MS / 60000));
        ap_until = t + SETUP_HOTSPOT_MS;
        want_ap = true;
    }
    if (want_ap) {
        if (!ap_on) {
            // first look around for networks (needs the station interface), so the setup page can list them
            if (!setup_scanned) {
                if (!scanning) {
                    if (!sta_enabled) {
                        cyw43_arch_enable_sta_mode();
                        sta_enabled = true;
                    }
                    scan_start(t);
                    if (!scanning) setup_scanned = true;   // scan didn't start: go on without a list
                }
                scan_task(t);
                if (scanning) return;
                setup_scanned = true;
            }
            ap_start();
        }
        wtest_task(t);
        // result shown on the phone: close the hotspot a few seconds later
        if (wt.st == WT_OK && wt.shown && ap_until && (int32_t)(ap_until - (t + 4000)) > 0) ap_until = t + 4000;
        return;
    }
    scan_req = 0;
    setup_scanned = false;   // next time the hotspot opens, look again
    if (ap_on) {
        ap_stop();
        ap_until = 0;
        sta_fail_since = 0;
        w_retry_at = t;
    }
    if (!settings.ssid[0]) {
        if (w != W_OFF || sta_enabled) sta_stop();
        sta_fail_since = 0;
        return;
    }

    // ---- station: join the saved network
    int ls = sta_enabled ? cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) : CYW43_LINK_DOWN;
    if (sta_enabled && ls == CYW43_LINK_UP) {
        sta_fail_since = 0;
        static uint32_t rssi_at;
        if (w != W_UP || t - rssi_at >= 30000) {   // v12.6: kept for when Wi-Fi is off again
            rssi_at = t;
            cyw43_wifi_get_rssi(&cyw43_state, &last_rssi);
        }
        if (w != W_UP) {
            w = W_UP;
            joined("ok");
            snprintf(pico_ip, sizeof(pico_ip), "%s", ip4addr_ntoa(netif_ip4_addr(sta_netif())));
            printf("bc250: wifi: connected, address %s - open http://bc250.local (or http://%s)\n",
                   ip4addr_ntoa(netif_ip4_addr(sta_netif())), ip4addr_ntoa(netif_ip4_addr(sta_netif())));
            if (!mdns_inited) {
                mdns_resp_init();
                mdns_inited = true;
            }
            if (!mdns_on_netif) {
                mdns_resp_add_netif(sta_netif(), "bc250");
                mdns_resp_add_service(sta_netif(), "bc250", "_http", DNSSD_PROTO_TCP, 80, NULL, NULL);
                mdns_on_netif = true;
            }
            http_start();
            mqtt_on_wifi(true);
            net_notify_change();
        }
        return;
    }
    if (w == W_UP) {
        printf("bc250: wifi: connection lost (status %d) - reconnecting\n", ls);
        mqtt_on_wifi(false);
        w = W_CONNECTING;
        w_retry_at = t + 5000;
        w_deadline = 0;
        sta_fail_since = t ? t : 1;
        return;
    }
    // connecting, failed or not started yet
    bool failed = (ls == CYW43_LINK_FAIL || ls == CYW43_LINK_NONET || ls == CYW43_LINK_BADAUTH);
    if (failed && w_deadline) {
        // v12.5: in the first minute try again soon (the first search after a start often misses the network)
        uint32_t wait = ls != CYW43_LINK_BADAUTH && ms_since(t, sta_fail_since) < 60000 ? 3000 : 30000;
        printf("bc250: wifi: failed (%s) - retrying in %lu s\n",
               ls == CYW43_LINK_BADAUTH ? "wrong password" : ls == CYW43_LINK_NONET ? "network not found" : "error",
               (unsigned long)(wait / 1000));
        joined(join_error(ls));
        w_deadline = 0;
        w_retry_at = t + wait;
    } else if (w_deadline && (int32_t)(t - w_deadline) >= 0) {
        printf("bc250: wifi: no connection after 30 s - retrying\n");
        joined("no answer from the network");
        w_deadline = 0;
        w_retry_at = t + 5000;
    }
    if (!w_deadline && (int32_t)(t - w_retry_at) >= 0) wifi_start(t);
}

// ================================================================== JSON helpers + status
// JSON-escape s into out (always terminated, quotes included)
static int json_str(char* out, int n, const char* s) {
    int k = 0;
    if (k < n) out[k++] = '"';
    for (; *s && k < n - 3; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            out[k++] = '\\';
            out[k++] = (char)c;
        } else if (c >= 0x20) {
            out[k++] = (char)c;
        }
    }
    if (k < n) out[k++] = '"';
    out[k < n ? k : n - 1] = 0;
    return k;
}

static int status_json(char* b, int n) {
    app_status_t s;
    app_get_status(&s);
    int k = snprintf(b, (size_t)n,
                     "{\"power\":\"%s\",\"state\":\"%s\",\"ready\":%s,\"uptime\":%lu,\"on_s\":%lu,\"pairing\":%s,\"controllers\":%d,\"battery\":",
                     s.psu ? "ON" : "OFF", s.state, s.ready ? "true" : "false", (unsigned long)s.uptime_s, (unsigned long)s.on_s, s.pairing ? "true" : "false", s.pads);
    if (s.battery_min >= 0) k += snprintf(b + k, (size_t)(n - k), "%d", s.battery_min);
    else k += snprintf(b + k, (size_t)(n - k), "null");

    // paired controllers (v8)
    static bt_ctrl_info_t c[8];
    int nc = bt_controllers(c, 8);
    k += snprintf(b + k, (size_t)(n - k), ",\"ctrls\":[");
    for (int i = 0; i < nc && k < n - 700; i++) {
        char nm[60];
        json_str(nm, sizeof(nm), c[i].name);
        k += snprintf(b + k, (size_t)(n - k),
                      "%s{\"addr\":\"%s\",\"name\":%s,\"conn\":%s,\"bat\":%d,\"lvl\":\"%s\",\"chg\":%s,\"usb\":%s,\"sig\":%d,"
                      "\"last\":%d,\"last_lvl\":\"%s\"}",
                      i ? "," : "", c[i].addr, nm, c[i].connected ? "true" : "false", c[i].battery, c[i].level,
                      c[i].charging ? "true" : "false", c[i].usb ? "true" : "false", c[i].signal, c[i].last, c[i].last_level);
    }
    bt_pair_info_t pi;
    bt_pairing_info(&pi);
    char pn[60], ss[80], lj[80];
    json_str(pn, sizeof(pn), pi.name);
    json_str(ss, sizeof(ss), settings.ssid);
    json_str(lj, sizeof(lj), last_join);
    uint32_t t = now_ms_net();
    k += snprintf(b + k, (size_t)(n - k),
                  "],\"pair\":{\"active\":%s,\"left\":%d,\"seq\":%lu,\"result\":\"%s\",\"name\":%s},\"setup\":%s,"
                  "\"wifi\":{\"mode\":%u,\"on\":%s,\"off_in\":%ld,\"ssid\":%s,\"up\":%s,\"last\":%s,\"rssi\":%ld},"
                  "\"hosts\":[\"%s\",\"%s\"],\"frozen\":%s,\"hang_restart\":%s,\"auto_off\":{\"min\":%d,\"in\":%ld},\"version\":\"%s\",",
                  pi.active ? "true" : "false", pi.left_s, (unsigned long)pi.seq, pi.result, pn, ap_on ? "true" : "false",
                  settings.wifi_mode, wifi_allowed(t) ? "true" : "false",
                  (settings.wifi_mode != WIFI_MODE_ALWAYS && req_active(now_ms_net()))
                      ? (long)((req_until - now_ms_net()) / 1000) : -1L,
                  ss, w == W_UP ? "true" : "false", lj, (long)last_rssi, pico_ip, page_ip, page_lost(t) ? "true" : "false", s.hang_restart ? "true" : "false",
                  s.auto_off_min, s.auto_off_in_s,
                  FW_VERSION);
    if (k < n - 1) k += ota_status_json(b + k, n - k);   // v9: firmware slot / update result
    if (k < n - 1) k += snprintf(b + k, (size_t)(n - k), "}");
    return k;
}

// ================================================================== Wi-Fi network list (scan)
#define NET_MAX 16
typedef struct {
    char ssid[33];
    int16_t rssi;
    bool lock;
    uint8_t channel;   // of the strongest access point seen
} wnet_t;
static wnet_t nets[NET_MAX];
static int net_n;
static uint32_t scan_started;

static int scan_cb(void* env, const cyw43_ev_scan_result_t* r) {
    (void)env;
    if (!r || !r->ssid_len || r->ssid_len > 32) return 0;   // hidden network
    char s[33];
    memcpy(s, r->ssid, r->ssid_len);
    s[r->ssid_len] = 0;
    for (int i = 0; i < net_n; i++) {
        if (strcmp(nets[i].ssid, s) == 0) {   // same network seen on another access point / channel
            if (r->rssi > nets[i].rssi) {
                nets[i].rssi = r->rssi;
                nets[i].channel = (uint8_t)r->channel;
            }
            return 0;
        }
    }
    int slot = net_n < NET_MAX ? net_n++ : -1;
    if (slot < 0) {   // full: replace the weakest if this one is stronger
        slot = 0;
        for (int i = 1; i < NET_MAX; i++)
            if (nets[i].rssi < nets[slot].rssi) slot = i;
        if (r->rssi <= nets[slot].rssi) return 0;
    }
    snprintf(nets[slot].ssid, sizeof(nets[slot].ssid), "%s", s);
    nets[slot].rssi = r->rssi;
    nets[slot].lock = r->auth_mode != 0;
    nets[slot].channel = (uint8_t)r->channel;
    return 0;
}

// Hotspot channel: the saved network's, else the strongest network's, else 6
static int setup_channel(void) {
    int best = -1;
    for (int i = 0; i < net_n; i++) {
        if (nets[i].channel < 1 || nets[i].channel > 13) continue;
        if (settings.ssid[0] && strcmp(nets[i].ssid, settings.ssid) == 0) return nets[i].channel;
        if (best < 0 || nets[i].rssi > nets[best].rssi) best = i;
    }
    return best >= 0 ? nets[best].channel : 6;
}

// Start a scan (station interface must be up). Results arrive in scan_cb.
static void scan_start(uint32_t t) {
    if (scanning) return;
    cyw43_wifi_scan_options_t o;
    memset(&o, 0, sizeof(o));
    net_n = 0;
    if (cyw43_wifi_scan(&cyw43_state, &o, NULL, scan_cb) == 0) {
        scanning = true;
        scan_started = t;
    }
}

static void scan_task(uint32_t t) {
    if (scanning && (!cyw43_wifi_scan_active(&cyw43_state) || t - scan_started > 10000)) {
        scanning = false;
        printf("bc250: wifi: %d networks found\n", net_n);
    }
}

static int networks_json(char* b, int n) {
    // strongest first
    int order[NET_MAX];
    for (int i = 0; i < net_n; i++) order[i] = i;
    for (int i = 0; i < net_n; i++)
        for (int j = i + 1; j < net_n; j++)
            if (nets[order[j]].rssi > nets[order[i]].rssi) {
                int x = order[i];
                order[i] = order[j];
                order[j] = x;
            }
    int k = snprintf(b, (size_t)n, "{\"scanning\":%s,\"list\":[", scanning || scan_req ? "true" : "false");
    for (int i = 0; i < net_n && k < n - 90; i++) {
        char s[72];
        json_str(s, sizeof(s), nets[order[i]].ssid);
        k += snprintf(b + k, (size_t)(n - k), "%s{\"ssid\":%s,\"rssi\":%d,\"lock\":%s}", i ? "," : "", s,
                      nets[order[i]].rssi, nets[order[i]].lock ? "true" : "false");
    }
    k += snprintf(b + k, (size_t)(n - k), "]}");
    return k;
}

static bool via_usb;   // v12.6: answering a request that came through SteamOS

static int settings_json(char* b, int n) {
    char ss[80], mh[140], mu[70];
    json_str(ss, sizeof(ss), settings.ssid);
    json_str(mh, sizeof(mh), settings.mqtt_host);
    json_str(mu, sizeof(mu), settings.mqtt_user);
    return snprintf(b, (size_t)n,
                    "{\"setup\":%s,\"usb\":%s,\"ha\":%s,\"ssid\":%s,\"mqtt_host\":%s,\"mqtt_port\":%u,\"mqtt_user\":%s,\"mqtt_pass\":%s,\"pin\":%s,"
                    "\"wifi_mode\":%u,\"auto_off\":%u,\"ha_on\":%s,"
                    "\"sound\":%u,\"buzzer\":{\"mode\":%u,\"found\":%s,\"usable\":%s,\"pin\":%d}}",
                    ap_on && !via_usb ? "true" : "false", via_usb ? "true" : "false", FEATURE_HOME_ASSISTANT ? "true" : "false",
                    ss, mh, settings.mqtt_port, mu, settings.mqtt_pass[0] ? "true" : "false",
                    settings.pin[0] ? "true" : "false", settings.wifi_mode, settings.auto_off_min,
                    settings.ha_on ? "true" : "false", settings.sound, settings.buzzer_mode,
                    buzzer_found() ? "true" : "false", buzzer_usable() ? "true" : "false", BUZZER_PIN);
}

// Copy the url-decoded value of `key` from a x-www-form-urlencoded body. Returns false if the key is absent.
static bool form_get(const char* body, const char* key, char* out, size_t n) {
    size_t kl = strlen(key);
    const char* p = body;
    while (p && *p) {
        if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
            p += kl + 1;
            size_t i = 0;
            while (*p && *p != '&') {
                char c = *p++;
                if (c == '+') c = ' ';
                else if (c == '%' && p[0] && p[1]) {
                    char hx[3] = {p[0], p[1], 0};
                    c = (char)strtol(hx, NULL, 16);
                    p += 2;
                }
                if (i + 1 < n) out[i++] = c;
            }
            out[i] = 0;
            return true;
        }
        p = strchr(p, '&');
        if (p) p++;
    }
    return false;
}

// Apply a settings form. Empty password fields keep the saved password (unless the network name changed).
static void settings_apply(const char* body, char* msg, int mn) {
    char v[80];
    bool wifi_changed = false;
    if (form_get(body, "ssid", v, sizeof(v)) && v[0]) {
        char pw[64] = "";
        bool has_pw = form_get(body, "pass", pw, sizeof(pw)) && pw[0];
        if (strcmp(v, settings.ssid) != 0) {
            snprintf(settings.ssid, sizeof(settings.ssid), "%s", v);
            snprintf(settings.pass, sizeof(settings.pass), "%s", has_pw ? pw : "");
            wifi_changed = true;
        } else if (has_pw) {
            snprintf(settings.pass, sizeof(settings.pass), "%s", pw);
            wifi_changed = true;
        }
    }
    if (form_get(body, "mqtt_host", v, sizeof(v))) {
        snprintf(settings.mqtt_host, sizeof(settings.mqtt_host), "%s", v);
        if (form_get(body, "mqtt_port", v, sizeof(v))) {
            int port = atoi(v);
            settings.mqtt_port = (port > 0 && port < 65536) ? (uint16_t)port : 1883;
        }
        if (form_get(body, "mqtt_user", v, sizeof(v))) {
            snprintf(settings.mqtt_user, sizeof(settings.mqtt_user), "%s", v);
            if (!v[0]) settings.mqtt_pass[0] = 0;
        }
        if (form_get(body, "mqtt_pass", v, sizeof(v)) && v[0])
            snprintf(settings.mqtt_pass, sizeof(settings.mqtt_pass), "%s", v);
    }
    if (form_get(body, "ha_on", v, sizeof(v)) && (v[0] == '0' || v[0] == '1') && !v[1]) settings.ha_on = (uint8_t)(v[0] - '0');
    if (form_get(body, "sound", v, sizeof(v)) && v[0] >= '0' && v[0] <= '3' && !v[1]) settings.sound = (uint8_t)(v[0] - '0');
    if (form_get(body, "buzzer_mode", v, sizeof(v)) && (v[0] == '0' || v[0] == '1') && !v[1])
        settings.buzzer_mode = (uint8_t)(v[0] - '0');
    if (form_get(body, "wifi_mode", v, sizeof(v)) && v[0] >= '0' && v[0] <= '3' && !v[1] &&
        (FEATURE_HOME_ASSISTANT || v[0] == '1' || v[0] == '3')) settings.wifi_mode = (uint8_t)(v[0] - '0');
    if (form_get(body, "auto_off", v, sizeof(v)) && v[0]) {   // v11: minutes, 0 = never
        char* e;
        long m = strtol(v, &e, 10);
        if (!*e && m >= 0 && m <= AUTO_OFF_MAX_MIN) settings.auto_off_min = (uint16_t)m;
    }
    if (form_get(body, "pin_clear", v, sizeof(v)) && v[0] == '1') settings.pin[0] = 0;
    else if (form_get(body, "pin", v, sizeof(v)) && v[0]) {
        size_t l = strlen(v), d = strspn(v, "0123456789");   // v11: digits only, 4-15
        if (d == l && l >= 4 && l < sizeof(settings.pin)) snprintf(settings.pin, sizeof(settings.pin), "%s", v);
        else {
            snprintf(msg, (size_t)mn, "The PIN must be 4-15 digits - nothing saved.");
            return;
        }
    }
    settings_save();
    printf("bc250: settings saved%s\n", wifi_changed ? " (Wi-Fi changed)" : "");
    if (ap_on && !via_usb && settings.ssid[0])
        snprintf(msg, (size_t)mn, "Saved. The BC-250 now joins your network: reconnect your phone to it and open http://bc250.local");
    else if (wifi_changed)
        snprintf(msg, (size_t)mn, "Saved. The BC-250 reconnects to the new network; this page stops answering until you're on it too.");
    else
        snprintf(msg, (size_t)mn, "Saved.");
}

// ================================================================== tiny HTTP server (lwIP raw API)
#define HTTP_CONNS 3
typedef struct hconn {
    struct tcp_pcb* pcb;
    char req[1280];
    uint16_t len;
    bool done;
    bool usb, local;   // v12.6: came over USB from SteamOS (no pcb); from a program on the console (no PIN needed)
    int code;          // ... its answer
    const char* type;
    const char* body;
    int blen;
    uint8_t idle;
    // v11: embedded file still to send (streamed as the send buffer frees up; files can exceed TCP_SND_BUF)
    const uint8_t* out;
    uint32_t out_left;
    // v9: firmware upload (POST /api/update) - the body is streamed into flash by net_task, not kept here
    bool upload;
    struct pbuf* upq;          // received, not yet written (TCP window stays closed until written: flow control)
    uint16_t pre_off, pre_len; // body bytes that arrived with the headers (in req)
    uint32_t body_left;
} hconn_t;
static hconn_t hc[HTTP_CONNS];

static uint32_t reboot_at;      // restart into the new firmware then (0 = no)
static bool reboot_back;        // v11: ... or go back to the previous firmware

static void up_drop(hconn_t* c) {   // stop an upload on this connection (if any)
    if (c->upq) {
        pbuf_free(c->upq);
        c->upq = NULL;
    }
    c->upload = false;
    if (up_conn == c) {
        ota_cancel();   // no-op after a complete upload
        up_conn = NULL;
    }
}

static void h_close(hconn_t* c) {
    up_drop(c);
    c->out = NULL;
    c->out_left = 0;
    if (!c->pcb) return;
    tcp_arg(c->pcb, NULL);
    tcp_recv(c->pcb, NULL);
    tcp_sent(c->pcb, NULL);
    tcp_poll(c->pcb, NULL, 0);
    tcp_err(c->pcb, NULL);
    if (tcp_close(c->pcb) != ERR_OK) tcp_abort(c->pcb);
    c->pcb = NULL;
}

// v12.6: the page stays open while it moves between the Pico and SteamOS, so it asks "the other" address: allowed for
// pages that came from one of our own addresses only.
static int cors(hconn_t* c, char* b, int n) {
    b[0] = 0;
    const char* o = strstr(c->req, "\r\nOrigin: http://");
    if (!o) o = strstr(c->req, "\r\norigin: http://");
    if (!o) return 0;
    o += 17;
    size_t l = strcspn(o, "\r\n");
    const char* ok[] = {"bc250.local", pico_ip, page_ip};
    for (int i = 0; i < 3; i++)
        if (ok[i][0] && l == strlen(ok[i]) && strncmp(o, ok[i], l) == 0)
            return snprintf(b, (size_t)n, "Access-Control-Allow-Origin: http://%s\r\nVary: Origin\r\n", ok[i]);
    return 0;
}

static void h_send_hdr(hconn_t* c, int code, const char* type, int blen, const char* extra) {
    char hdr[460], co[100];
    cors(c, co, sizeof(co));
    const char* msg = code == 200   ? "OK"
                      : code == 204 ? "No Content"
                      : code == 302 ? "Found"
                      : code == 403 ? "Forbidden"
                      : code == 405 ? "Method Not Allowed"
                      : code == 409 ? "Conflict"
                                    : "Not Found";
    int hl = snprintf(hdr, sizeof(hdr), "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n%s%sConnection: close\r\n\r\n",
                      code, msg, type, blen, co, extra ? extra : "Cache-Control: no-store\r\n");
    tcp_write(c->pcb, hdr, (u16_t)hl, TCP_WRITE_FLAG_COPY | (blen ? TCP_WRITE_FLAG_MORE : 0));
}

// Dynamic body (copied)
static void h_send(hconn_t* c, int code, const char* type, const char* body, int blen) {
    if (c->usb) {
        c->code = code;
        c->type = type;
        c->body = body;
        c->blen = blen;
        return;
    }
    h_send_hdr(c, code, type, blen, NULL);
    if (blen) tcp_write(c->pcb, body, (u16_t)blen, TCP_WRITE_FLAG_COPY);
    tcp_output(c->pcb);
    c->done = true;
}

// v11: queue as much of the pending file as the send buffer takes now; h_sent() calls it again as the
// browser acknowledges data. (Before v11 the whole file went in one tcp_write, which fails with ERR_MEM -
// header sent, no body - once a file is bigger than TCP_SND_BUF: the v11 settings page was.)
static void h_pump(hconn_t* c) {
    if (!c->pcb) return;
    bool wrote = false;
    while (c->out_left) {
        u16_t room = tcp_sndbuf(c->pcb);
        if (room == 0 || tcp_sndqueuelen(c->pcb) >= TCP_SND_QUEUELEN - 1) break;
        u16_t n = c->out_left < room ? (u16_t)c->out_left : room;
        if (n > TCP_MSS) n = TCP_MSS;   // one segment per write: keeps the queue length in check
        err_t e = tcp_write(c->pcb, c->out, n, c->out_left > n ? TCP_WRITE_FLAG_MORE : 0);
        if (e == ERR_MEM) break;            // try again on the next ack
        if (e != ERR_OK) { c->out_left = 0; break; }
        c->out += n;
        c->out_left -= n;
        wrote = true;
    }
    if (wrote) tcp_output(c->pcb);
}

// Data that stays put while it is sent (flash, or a buffer kept until the send ends), in pieces
static void h_send_stream(hconn_t* c, const char* type, const uint8_t* d, uint32_t len, const char* extra) {
    if (c->usb) {
        c->code = 200;
        c->type = type;
        c->out = d;
        c->out_left = len;
        return;
    }
    h_send_hdr(c, 200, type, (int)len, extra);
    c->out = d;
    c->out_left = len;
    c->done = true;
    h_pump(c);
    tcp_output(c->pcb);
}

// Embedded file: sent straight from flash (no copy, so several files can load at once), in pieces
static void h_send_asset(hconn_t* c, const web_asset_t* a) {
    h_send_stream(c, a->type, a->data, a->len, "Cache-Control: max-age=60\r\n");
}

static void h_redirect(hconn_t* c, const char* to) {
    char extra[96];
    snprintf(extra, sizeof(extra), "Location: %s\r\nCache-Control: no-store\r\n", to);
    h_send_hdr(c, 302, "text/plain", 0, extra);
    tcp_output(c->pcb);
    c->done = true;
}

static const web_asset_t* asset(const char* path) {
    for (unsigned i = 0; i < WEB_ASSET_COUNT; i++)
        if (strcmp(web_assets[i].path, path) == 0) return &web_assets[i];
    return NULL;
}

static bool pin_ok(const char* req) {
    if (!settings.pin[0]) return true;
    const char* h = strstr(req, "\r\nX-PIN:");
    if (!h) h = strstr(req, "\r\nx-pin:");
    if (!h) return false;
    h += 8;
    while (*h == ' ') h++;
    size_t n = strlen(settings.pin);
    return strncmp(h, settings.pin, n) == 0 && (h[n] == '\r' || h[n] == ' ');
}

// Host header is our hotspot address (anything else on the hotspot = a captive-portal check or a typed name)
static bool host_is_me(const char* req) {
    const char* h = strstr(req, "\r\nHost:");
    if (!h) h = strstr(req, "\r\nhost:");
    if (!h) return true;
    h += 7;
    while (*h == ' ') h++;
    return strncmp(h, "192.168.4.1", 11) == 0 && (h[11] == '\r' || h[11] == ':');
}

// ---- v11: log for the web page (one copy at a time; kept until it has been sent)
static char log_copy[LOG_SIZE];
static bool log_copy_usb;   // v12.6: being sent over USB
static bool log_copy_busy(void) {
    if (log_copy_usb) return true;
    for (int i = 0; i < HTTP_CONNS; i++)
        if (hc[i].pcb && hc[i].out_left && hc[i].out >= (const uint8_t*)log_copy &&
            hc[i].out < (const uint8_t*)log_copy + sizeof(log_copy))
            return true;
    return false;
}

static int mqtt_test_json(char* b, int n);
static bool mqtt_test_start(const char* body, char* err, int en);
static bool mqtt_up(void);

// ---- v11: details for the status page
static int diag_json(char* b, int n) {
    app_status_t s;
    app_get_status(&s);
    uint32_t t = now_ms_net();
    bt_health_t h;
    memset(&h, 0, sizeof(h));
    if (s.bt_on) bt_health_info(t, &h);
    int32_t rssi = 0;
    char ip[20] = "";
    if (w == W_UP) {
        cyw43_wifi_get_rssi(&cyw43_state, &rssi);
        snprintf(ip, sizeof(ip), "%s", ip4addr_ntoa(netif_ip4_addr(sta_netif())));
    }
    char ss[80];
    json_str(ss, sizeof(ss), settings.ssid);
    bool mq_set = settings_ha_active();
    bool mq_ok = mq_set && mqtt_up();
    // warnings for the menu dot: things that need attention, not normal states
    char warn[300] = "";
    int wk = 0;
#define WARN(m) wk += snprintf(warn + wk, sizeof(warn) - (size_t)wk, "%s\"%s\"", wk ? "," : "", m)
    if (!s.bt_on) WARN("Bluetooth didn't start");
    else if (h.gave_up || s.bt_dead) WARN("Bluetooth repairs didn't help - the Pico restarts after the next power-off");
    else if (!h.ready) WARN("Bluetooth isn't ready");
    if (w == W_UP && rssi < -80) WARN("Weak Wi-Fi signal");
    if (w == W_UP && mq_set && !mq_ok) WARN("Home Assistant: not connected to the broker");
#undef WARN
    return snprintf(b, (size_t)n,
                    "{\"uptime\":%lu,\"state\":\"%s\",\"version\":\"%s\",\"restarts\":%lu,"
                    "\"wifi\":{\"mode\":%u,\"ssid\":%s,\"up\":%s,\"ip\":\"%s\",\"rssi\":%ld,\"setup\":%s},"
                    "\"mqtt\":{\"avail\":%s,\"on\":%s,\"set\":%s,\"connected\":%s},"
                    "\"buzzer\":{\"found\":%s,\"usable\":%s,\"sound\":%u},"
                    "\"bt\":{\"on\":%s,\"ready\":%s,\"last_ok\":%lu,\"conn_try\":%lu,\"conn_fail\":%lu,"
                    "\"repairs\":%lu,\"repairs_ok\":%lu,\"keys_restored\":%lu,\"link_us\":%lu,\"gave_up\":%s},"
                    "\"warn\":[%s]}",
                    (unsigned long)s.uptime_s, s.state, FW_VERSION, (unsigned long)s.restarts, settings.wifi_mode, ss,
                    w == W_UP ? "true" : "false", ip, (long)rssi, ap_on ? "true" : "false",
                    FEATURE_HOME_ASSISTANT ? "true" : "false", settings.ha_on ? "true" : "false", mq_set ? "true" : "false", mq_ok ? "true" : "false",
                    buzzer_found() ? "true" : "false", buzzer_usable() ? "true" : "false", settings.sound,
                    s.bt_on ? "true" : "false", h.ready ? "true" : "false", (unsigned long)h.last_ok_s,
                    (unsigned long)h.conn_try, (unsigned long)h.conn_fail, (unsigned long)h.repairs,
                    (unsigned long)h.repairs_ok, (unsigned long)h.keys_restored, (unsigned long)h.link_us,
                    (h.gave_up || s.bt_dead) ? "true" : "false", warn);
}

// v12.6: a firmware arrived completely: restart into it now (true), or once the console is off. With the console on only if it
// is fully up and the new firmware keeps it on.
static bool up_finish(uint32_t t, const char* version) {
    app_status_t st;
    app_get_status(&st);
    if (console_on && (strcmp(st.state, "RUNNING") != 0 || !ota_live())) {
        ota_stage(version);
        return false;
    }
    if (console_on) {
        printf("bc250: update: restarting into it, the console stays on\n");
        app_restart_soon();
    }
    reboot_at = t + 1500 ? t + 1500 : 1;   // let the page get the answer first
    return true;
}

static char resp[3072];   // response buffer (lwIP callbacks run one at a time; keeps it off the small stack)

// ---- v12.6: firmware from SteamOS over USB (bc250-page service), in pieces: fw_begin len=N, fw_data off=N&d=BASE64URL ...,
// fw_end ver=vX.Y.Z&now=1. Into the free slot while everything goes on. now=1: starts right away, the console stays on
// (answer "live":true); without it, or if that firmware can't: once the console is off (ota_stage).
static uint32_t usb_fw_got;
static int b64_val(char ch) {
    return ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52
           : ch == '-' ? 62 : ch == '_' ? 63 : -1;
}
static void h_usb_fw(hconn_t* c, const char* what, const char* body) {
    static char d[1100];
    static uint8_t raw[824];
    char v[20] = "", now[4] = "", err[200] = "";
    bool ok = false, live = false;
    if (up_conn || reboot_at) {
        snprintf(err, sizeof(err), "another update is running");
    } else if (strcmp(what, "begin") == 0) {
        form_get(body, "len", v, sizeof(v));
        ota_cancel();   // a broken-off one
        usb_fw_got = 0;
        ok = ota_begin((uint32_t)strtoul(v, NULL, 10), err, sizeof(err)) == 0;
    } else if (strcmp(what, "data") == 0) {
        form_get(body, "off", v, sizeof(v));
        form_get(body, "d", d, sizeof(d));
        uint32_t off = (uint32_t)strtoul(v, NULL, 10), n = 0, acc = 0;
        int bits = 0;
        for (const char* p = d; *p; p++) {
            int x = b64_val(*p);
            if (x < 0 || n >= sizeof(raw)) break;
            acc = acc << 6 | (uint32_t)x;
            if ((bits += 6) >= 8) raw[n++] = (uint8_t)(acc >> (bits -= 8));
        }
        if (n && off + n == usb_fw_got) ok = true;   // sent again because our answer got lost
        else if (!n || off != usb_fw_got) snprintf(err, sizeof(err), "piece out of order");
        else if (ota_write(raw, n, err, sizeof(err)) == 0) {
            usb_fw_got += n;
            ok = true;
        }
    } else if (strcmp(what, "end") == 0) {
        form_get(body, "ver", v, 16);
        ok = strcmp(v, "new") == 0 || (v[0] == 'v' && strspn(v + 1, "0123456789.") == strlen(v + 1));
        if (!ok) snprintf(err, sizeof(err), "no version");
        else if (ota_end(err, sizeof(err))) ok = false;
        else if (form_get(body, "now", now, sizeof(now)) && now[0] == '1') live = up_finish(now_ms_net(), v);
        else ota_stage(v);
    }
    char js[220];
    json_str(js, sizeof(js), ok ? "" : err);
    h_send(c, ok ? 200 : 409, "application/json", resp, snprintf(resp, sizeof(resp), "{\"ok\":%s,\"live\":%s,\"msg\":%s}", ok ? "true" : "false", live ? "true" : "false", js));
}

static void h_handle(hconn_t* c) {
    bool ap_on_ = ap_on;
#define ap_on (ap_on_ && !c->usb)   // v12.6: a request over USB has nothing to do with the setup hotspot
    char method[8] = "", path[48] = "";
    sscanf(c->req, "%7s %47s", method, path);
    char* q = strchr(path, '?');
    if (q) *q = 0;
    bool get = strcmp(method, "GET") == 0, post = strcmp(method, "POST") == 0;
    const char* body = strstr(c->req, "\r\n\r\n");
    body = body ? body + 4 : "";
    if (strcmp(method, "OPTIONS") == 0) {   // v12.6: the browser asks before a request to "the other" address
        h_send_hdr(c, 204, "text/plain", 0,
                   "Access-Control-Allow-Methods: GET, POST\r\nAccess-Control-Allow-Headers: X-PIN, Content-Type\r\n"
                   "Access-Control-Allow-Private-Network: true\r\nAccess-Control-Max-Age: 600\r\n");
        tcp_output(c->pcb);
        c->done = true;
        return;
    }

    // Somebody is using the page: keeps Wi-Fi on and restarts the auto-off count (v11). v12.5: only opening a page and
    // actions (POST) count, and `busy` from the SSH helper. The page refreshes itself with GET /api/...: that doesn't
    // count, else a forgotten browser tab would keep the console on for good.
    if (ap_on || post || strncmp(path, "/api/", 5) != 0 || strcmp(path, "/api/busy") == 0) {
        if (req_active(now_ms_net())) req_until = now_ms_net() + WIFI_REQUEST_MS;
        if (!ap_on) app_note_use();
    }

    // Setup hotspot: everything that isn't for us goes to the setup page (phones then open it by themselves)
    if (ap_on && !host_is_me(c->req)) {
        h_redirect(c, "http://192.168.4.1/");
        return;
    }

    // ---- pages and files
    if (get && strncmp(path, "/api/", 5) != 0) {
        const web_asset_t* a = NULL;
        if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) a = asset(ap_on ? "/setup.html" : "/index.html");
        else if (strcmp(path, "/settings") == 0) a = asset(ap_on ? "/setup.html" : "/settings.html");
        else if (strncmp(path, "/settings/", 10) == 0 && !strchr(path + 10, '/') && !strchr(path + 10, '.')) {
            char f[64];   // v11: one page per section, /settings/wifi -> settings-wifi.html
            snprintf(f, sizeof(f), "/settings-%s.html", path + 10);
            a = asset(ap_on ? "/setup.html" : f);
        }
        else if (strcmp(path, "/setup") == 0) a = asset("/setup.html");
        else a = asset(path);
        if (a) h_send_asset(c, a);
        else if (ap_on) h_redirect(c, "http://192.168.4.1/");
        else h_send(c, 404, "text/plain", "not found", 9);
        return;
    }

    // ---- read-only API (no PIN)
    if (strcmp(path, "/api/busy") == 0) {   // v11: "console in use" from the BC-250 (SSH helper); counted above
        h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        return;
    }
    if (get && strcmp(path, "/api/status") == 0) {
        h_send(c, 200, "application/json", resp, status_json(resp, sizeof(resp)));
        return;
    }
    if (get && strcmp(path, "/api/wifi_test") == 0) {   // result of the setup Wi-Fi check (no password in it)
        h_send(c, 200, "application/json", resp, c->usb ? ctest_json(resp, sizeof(resp)) : wtest_json(resp, sizeof(resp)));
        return;
    }
    if (get && strcmp(path, "/api/diag") == 0) {   // v11: status page
        h_send(c, 200, "application/json", resp, diag_json(resp, sizeof(resp)));
        return;
    }
    if (get && strcmp(path, "/api/mqtt_test") == 0) {   // v11: result of the Home Assistant connection test
        h_send(c, 200, "application/json", resp, mqtt_test_json(resp, sizeof(resp)));
        return;
    }
    if (get && strcmp(path, "/api/networks") == 0) {
        h_send(c, 200, "application/json", resp, networks_json(resp, sizeof(resp)));
        return;
    }

    // ---- everything else needs POST (settings GET too) and the PIN, if one is set
    bool settings_get = get && strcmp(path, "/api/settings") == 0;
    bool log_get = get && strcmp(path, "/api/log") == 0;   // v11: the log can name networks and controllers
    bool kept_get = get && strcmp(path, "/api/log_kept") == 0;   // v11: important lines kept in flash
    if (!post && !settings_get && !log_get && !kept_get) {
        h_send(c, 405, "text/plain", "use POST", 8);
        return;
    }
    // In setup mode the network form works without the PIN (nothing to protect yet), the rest doesn't
    bool open_ok = ap_on && (strcmp(path, "/api/settings") == 0 || strcmp(path, "/api/wifi_test") == 0) && !settings.ssid[0];
    if (!open_ok && !c->local && !pin_ok(c->req)) {
        h_send(c, 403, "text/plain", "PIN required", 12);
        return;
    }
    if (c->local && strncmp(path, "/api/fw_", 8) == 0) {
        h_usb_fw(c, path + 8, body);
        return;
    }
    if (settings_get) {
        h_send(c, 200, "application/json", resp, settings_json(resp, sizeof(resp)));
        return;
    }
    if (log_get || kept_get) {
        if (log_copy_busy()) {
            h_send(c, 409, "text/plain", "busy - try again", 16);
            return;
        }
        uint32_t len = log_get ? log_snapshot(log_copy, sizeof(log_copy)) : log_kept(log_copy, sizeof(log_copy));
        h_send_stream(c, "text/plain; charset=utf-8", (const uint8_t*)log_copy, len, NULL);
        return;
    }
    if (strcmp(path, "/api/log_kept/clear") == 0) {   // v11
        log_keep_clear();
        printf("bc250: web: kept log lines cleared\n");
        h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        return;
    }
    if (strcmp(path, "/api/mqtt_test") == 0) {   // v11: try the broker with the typed settings (not saved)
        char err[120] = "";
        if (mqtt_test_start(body, err, sizeof(err))) h_send(c, 200, "application/json", resp, mqtt_test_json(resp, sizeof(resp)));
        else {
            char js[140];
            json_str(js, sizeof(js), err);
            h_send(c, 409, "application/json", resp, snprintf(resp, sizeof(resp), "{\"ok\":false,\"msg\":%s}", js));
        }
        return;
    }
    if (strcmp(path, "/api/settings") == 0) {
        char m[200], js[220];
        settings_apply(body, m, sizeof(m));
        json_str(js, sizeof(js), m);
        h_send(c, 200, "application/json", resp, snprintf(resp, sizeof(resp), "{\"ok\":true,\"msg\":%s}", js));
        return;
    }
    if (strcmp(path, "/api/wifi_test") == 0) {   // setup page: check the network, save it only if it works
        char ss[33] = "", pw[64] = "";
        form_get(body, "ssid", ss, sizeof(ss));
        form_get(body, "pass", pw, sizeof(pw));
        const char* err = "";
        if (c->usb) {   // v12.6: without a name = the saved network
            bool ok = ctest_begin(ss, pw, &err);
            if (ok) h_send(c, 200, "application/json", resp, ctest_json(resp, sizeof(resp)));
            else h_send(c, 409, "application/json", resp, snprintf(resp, sizeof(resp), "{\"ok\":false,\"msg\":\"%s\"}", err));
        } else if (wtest_begin(ss, pw)) {
            printf("bc250: web: check Wi-Fi '%s'\n", ss);
            h_send(c, 200, "application/json", resp, wtest_json(resp, sizeof(resp)));
        } else {
            h_send(c, 409, "text/plain", "no setup hotspot", 16);
        }
        memset(pw, 0, sizeof(pw));
        return;
    }
    if (strcmp(path, "/api/networks/scan") == 0) {
        if (!ap_on && sta_enabled && ct.st == CT_IDLE) scan_start(to_ms_since_boot(get_absolute_time()));
        else if (!ap_on && !sta_enabled) scan_req = 1;
        h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        return;
    }
    if (strcmp(path, "/api/wifi_test_done") == 0) {   // v12.6: SteamOS has tried to open the page: no need to stay connected
        if (ct.st == CT_HOLD) ctest_end(true, "");
        h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        return;
    }
    if (strcmp(path, "/api/prepare") == 0) {   // v12.6: the page's power button is being held: get Wi-Fi ready
        net_prepare();
        h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        return;
    }
    if (strcmp(path, "/api/forget") == 0) {
        char addr[24];
        bool ok = form_get(body, "addr", addr, sizeof(addr)) && bt_forget(addr);
        if (ok) h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        else h_send(c, 404, "text/plain", "unknown controller", 18);
        return;
    }
    if (strcmp(path, "/api/rollback") == 0) {   // v11: go back to the firmware from before the last update
        char m[160], js[200];
        app_status_t st;
        app_get_status(&st);
        int code = 200;
        if (ap_on && !settings.pin[0])
            code = 403, snprintf(m, sizeof(m), "Not over the open setup Wi-Fi: connect the Pico to your network first");
        else if (st.psu) code = 409, snprintf(m, sizeof(m), "Switch the console off first (the Pico restarts)");
        else if (up_conn || reboot_at) code = 409, snprintf(m, sizeof(m), "An update is running");
        else if (ota_rollback_check(m, sizeof(m))) code = 409;
        json_str(js, sizeof(js), m);
        h_send(c, code, "application/json", resp,
               snprintf(resp, sizeof(resp), "{\"ok\":%s,\"msg\":%s}", code == 200 ? "true" : "false", js));
        if (code == 200) {
            printf("bc250: web: going back to the previous firmware\n");
            reboot_back = true;
            reboot_at = now_ms_net() + 1500;   // let the page get the answer first
            if (!reboot_at) reboot_at = 1;
        } else {
            printf("bc250: web: going back refused - %s\n", m);
        }
        return;
    }
    if (strcmp(path, "/api/beep") == 0) {   // v12: Settings -> Sounds -> Test (with the chosen, maybe unsaved, volume)
        char v[4];
        int snd = settings.sound;
        if (form_get(body, "sound", v, sizeof(v)) && v[0] >= '0' && v[0] <= '3' && !v[1]) snd = v[0] - '0';
        bool ok = buzzer_usable() && snd != SOUND_OFF;
        if (ok) buzzer_play_at(SND_TEST, snd);
        h_send(c, ok ? 200 : 409, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}", ok ? 11 : 12);
        return;
    }
    if (strcmp(path, "/api/buzzer_check") == 0) {   // v12: look for the buzzer again (after connecting one)
        bool f = buzzer_detect();
        if (f) buzzer_play(SND_TEST);
        h_send(c, 200, "application/json", resp,
               snprintf(resp, sizeof(resp), "{\"ok\":true,\"found\":%s,\"usable\":%s}", f ? "true" : "false",
                        buzzer_usable() ? "true" : "false"));
        return;
    }
    struct {
        const char* p;
        net_req_t r;
    } acts[] = {{"/api/on", NET_REQ_ON}, {"/api/shutdown", NET_REQ_SHUTDOWN}, {"/api/off", NET_REQ_FORCE_OFF}, {"/api/pair", NET_REQ_PAIR}};
    for (unsigned i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        if (strcmp(path, acts[i].p) != 0) continue;
        printf("bc250: web: %s\n", acts[i].p + 5);
        app_request(acts[i].r);
        h_send(c, 200, "application/json", "{\"ok\":true}", 11);
        return;
    }
    h_send(c, 404, "text/plain", "not found", 9);
#undef ap_on
}

// ---- v12.6: the page through SteamOS: the same requests and answers as over Wi-Fi, see net.h
static hconn_t usb_hc;
int net_usb_http(const char* cmd, char* out, int n, const uint8_t** ext, uint32_t* ext_len) {
    char method[8] = "", path[48] = "", pin[20] = "";
    int used = 0;
    hconn_t* c = &usb_hc;
    memset(c, 0, sizeof(*c));
    c->usb = true;
    *ext_len = 0;
    if (sscanf(cmd, "%7s %47s %19s%n", method, path, pin, &used) == 3 &&
        (strcmp(method, "GET") == 0 || strcmp(method, "POST") == 0)) {
        const char* body = cmd + used;
        if (*body == ' ') body++;
        c->local = strcmp(pin, "*") == 0;
        snprintf(c->req, sizeof(c->req), "%s %s HTTP/1.1\r\nX-PIN: %s\r\n\r\n%s", method, path, pin, body);
        via_usb = true;
        h_handle(c);
        via_usb = false;
        memset(c->req, 0, sizeof(c->req));
    } else {
        h_send(c, 404, "text/plain", "bad request", 11);
    }
    if (c->out_left) {
        *ext = c->out;
        *ext_len = c->out_left;
        log_copy_usb = c->out == (const uint8_t*)log_copy;
        return snprintf(out, (size_t)n, "%d %lu %s\n", c->code, (unsigned long)c->out_left, c->type);
    }
    int k = snprintf(out, (size_t)n, "%d %d %s\n", c->code, c->blen, c->type ? c->type : "text/plain");
    if (c->blen > n - k) c->blen = n - k;   // can't happen: resp is smaller than the log port's buffer
    memcpy(out + k, c->body, (size_t)c->blen);
    return k + c->blen;
}
void net_usb_http_done(void) { log_copy_usb = false; }

// ---- v9: firmware upload. The page sends the .uf2 file as the raw body of POST /api/update.
static void up_reply(hconn_t* c, int code, const char* m) {
    char js[200];
    json_str(js, sizeof(js), m);
    up_drop(c);
    if (c->pcb) h_send(c, code, "application/json", resp,
                       snprintf(resp, sizeof(resp), "{\"ok\":%s,\"msg\":%s}", code == 200 ? "true" : "false", js));
}

static void up_start(hconn_t* c, struct pbuf* p, uint16_t n, const char* end) {
    const char* cl = strstr(c->req, "\r\nContent-Length:");
    if (!cl) cl = strstr(c->req, "\r\ncontent-length:");
    long len = cl ? atol(cl + 17) : 0;
    char err[200] = "";
    app_status_t st;
    app_get_status(&st);
    int code = 0;
    if (!pin_ok(c->req)) code = 403, snprintf(err, sizeof(err), "PIN required");
    else if (ap_on && !settings.pin[0])
        code = 403, snprintf(err, sizeof(err), "Not over the open setup Wi-Fi: connect the Pico to your network first");
    else if (st.psu && strcmp(st.state, "RUNNING") != 0) code = 409, snprintf(err, sizeof(err), "The console is starting or shutting down. Try again in a minute");
    else if (up_conn) code = 409, snprintf(err, sizeof(err), "another update is running");
    else if (len <= 0) code = 400, snprintf(err, sizeof(err), "empty upload");
    else if (ota_begin((uint32_t)len, err, sizeof(err))) code = 400;
    if (code) {
        tcp_recved(c->pcb, p->tot_len);
        pbuf_free(p);
        printf("bc250: web: update refused - %s\n", err);
        up_reply(c, code, err);
        return;
    }
    // Accepted: from now on the TCP window only opens as fast as the flash is written (net_task)
    printf("bc250: web: firmware update started (%ld bytes)\n", len);
    c->upload = true;
    up_conn = c;
    c->pre_off = (uint16_t)(end + 4 - c->req);
    c->pre_len = c->len;
    c->body_left = (uint32_t)len;
    // window back only for what is consumed: headers + body bytes now in req; the rest stays queued
    tcp_recved(c->pcb, n);
    c->upq = pbuf_free_header(p, n);
}

static void up_task(uint32_t t) {
    if (ota_staged() && !console_on && !up_conn && !reboot_at && ms_since(t, console_off_at) >= OTA_STAGED_DELAY_MS) {
        printf("bc250: update: console is off - restarting into the new firmware\n");
        ota_reboot();
    }
    if (reboot_at && !reboot_back && stopping) {   // v12.6: the console began to shut down: after that
        ota_stage("new");
        reboot_at = 0;
    }
    if (reboot_at && (int32_t)(t - reboot_at) >= 0) {
        if (reboot_back) ota_rollback_now();   // returns only if the previous firmware went away meanwhile
        else ota_reboot();
        reboot_at = 0;
        reboot_back = false;
    }
    hconn_t* c = up_conn;
    if (!c || !c->upload || !c->pcb) return;
    static uint8_t chunk[1024];
    char err[200];
    uint32_t budget = 16 * 1024;   // per main-loop pass, keeps USB / Bluetooth / watchdog going
    while (budget && c->body_left) {
        const uint8_t* d;
        uint32_t k;
        bool from_q = false;
        if (c->pre_off < c->pre_len) {
            d = (const uint8_t*)c->req + c->pre_off;
            k = c->pre_len - c->pre_off;
        } else if (c->upq) {
            k = c->upq->tot_len < sizeof(chunk) ? c->upq->tot_len : sizeof(chunk);
            k = pbuf_copy_partial(c->upq, chunk, (u16_t)k, 0);
            d = chunk;
            from_q = true;
        } else {
            break;   // wait for more
        }
        if (k > budget) k = budget;
        if (k > c->body_left) k = c->body_left;
        if (!k) break;
        if (ota_write(d, k, err, sizeof(err))) {
            up_reply(c, 400, err);
            return;
        }
        if (from_q) {
            c->upq = pbuf_free_header(c->upq, (u16_t)k);
            tcp_recved(c->pcb, (u16_t)k);
        } else {
            c->pre_off += (uint16_t)k;
        }
        c->body_left -= k;
        budget -= k;
        c->idle = 0;
    }
    if (c->body_left) return;
    int r = ota_end(err, sizeof(err));
    if (!r && !up_finish(t, "new")) snprintf(err, sizeof(err), "Firmware received. It starts when you turn the console off.");
    up_reply(c, r ? 400 : 200, err);
}

static err_t h_sent(void* arg, struct tcp_pcb* pcb, u16_t len) {
    (void)len;
    hconn_t* c = arg;
    if (!c) return ERR_OK;
    c->idle = 0;   // progress
    if (c->out_left) h_pump(c);
    if (c->done && !c->out_left && tcp_sndqueuelen(pcb) == 0) h_close(c);
    return ERR_OK;
}

static err_t h_recv(void* arg, struct tcp_pcb* pcb, struct pbuf* p, err_t err) {
    hconn_t* c = arg;
    if (!c) {
        if (p) pbuf_free(p);
        return ERR_OK;
    }
    if (!p || err != ERR_OK) {   // closed by the other side
        if (p) pbuf_free(p);
        h_close(c);
        return ERR_OK;
    }
    if (c->upload) {   // v9: firmware upload - queue it, net_task writes it to flash and opens the window again
        if (c->upq) pbuf_cat(c->upq, p);
        else c->upq = p;
        c->idle = 0;
        return ERR_OK;
    }
    if (!c->done) {
        uint16_t room = (uint16_t)(sizeof(c->req) - 1 - c->len);
        uint16_t n = p->tot_len < room ? p->tot_len : room;
        pbuf_copy_partial(p, c->req + c->len, n, 0);
        c->len += n;
        c->req[c->len] = 0;
        c->idle = 0;
        const char* end = strstr(c->req, "\r\n\r\n");
        if (end && strncmp(c->req, "POST /api/update ", 17) == 0) {
            up_start(c, p, n, end);   // takes p
            return ERR_OK;
        }
        bool complete = c->len >= sizeof(c->req) - 1;
        if (end && !complete) {
            const char* cl = strstr(c->req, "\r\nContent-Length:");
            if (!cl) cl = strstr(c->req, "\r\ncontent-length:");
            int need = cl ? atoi(cl + 17) : 0;
            complete = (int)(c->len - (uint16_t)(end + 4 - c->req)) >= need;
        }
        if (complete) h_handle(c);
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static err_t h_poll(void* arg, struct tcp_pcb* pcb) {
    (void)pcb;
    hconn_t* c = arg;
    if (c && c->out_left) h_pump(c);         // v11: retry a send that found the buffer full
    // ~5 s without progress; v12: 15 s for a firmware upload (Wi-Fi shares the radio with Bluetooth, gaps happen)
    if (c && ++c->idle >= (c->upload ? 30 : 10)) {
        if (c->upload) printf("bc250: update: no data for 15 s - upload stopped\n");
        h_close(c);
    }
    return ERR_OK;
}

static void h_err(void* arg, err_t err) {
    (void)err;
    hconn_t* c = arg;
    if (c) {
        if (c->upload) printf("bc250: update: connection lost\n");
        up_drop(c);
        c->pcb = NULL;   // pcb already freed by lwIP
    }
}

static err_t h_accept(void* arg, struct tcp_pcb* pcb, err_t err) {
    (void)arg;
    if (err != ERR_OK || !pcb) return ERR_VAL;
    hconn_t* c = NULL;
    for (int i = 0; i < HTTP_CONNS; i++)
        if (!hc[i].pcb) c = &hc[i];
    if (!c) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    memset(c, 0, sizeof(*c));
    c->pcb = pcb;
    tcp_arg(pcb, c);
    tcp_recv(pcb, h_recv);
    tcp_sent(pcb, h_sent);
    tcp_poll(pcb, h_poll, 1);
    tcp_err(pcb, h_err);
    return ERR_OK;
}

static void http_start(void) {
    if (http_started) return;
    struct tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (!pcb) return;
    if (tcp_bind(pcb, IP_ANY_TYPE, 80) != ERR_OK) {
        tcp_close(pcb);
        return;
    }
    struct tcp_pcb* l = tcp_listen_with_backlog(pcb, 2);
    if (!l) {
        tcp_close(pcb);
        return;
    }
    tcp_accept(l, h_accept);
    http_started = true;
}

// ================================================================== MQTT + Home Assistant discovery
// v12: always built in; runs only when switched on in Settings (settings.ha_on) and a broker is set.
static mqtt_client_t* mq;
static bool mq_want, mq_busy_dns, mq_pub_busy;
static uint32_t mq_retry_at, mq_state_at;
static int mq_step;           // next item of the announce sequence (-1 = done)
static ip_addr_t mq_ip;
static char base[24];         // "bc250/a1b2c3"
static char cid[16];          // "bc250_a1b2c3"
static char in_topic[64];

#define MQ_ITEMS 8   // availability + 6 discovery configs + state

static void mq_pub_done(void* arg, err_t result) {
    (void)arg;
    (void)result;
    mq_pub_busy = false;
}

static bool mq_pub(const char* topic, const char* payload, bool retain) {
    err_t e = mqtt_publish(mq, topic, payload, (u16_t)strlen(payload), 1, retain ? 1 : 0, mq_pub_done, NULL);
    if (e == ERR_OK) mq_pub_busy = true;
    return e == ERR_OK;
}

static void dev_json(char* b, int n) {
    snprintf(b, (size_t)n,
             "\"avty_t\":\"%s/availability\",\"dev\":{\"ids\":[\"%s\"],\"name\":\"BC-250\",\"mf\":\"DIY\","
             "\"mdl\":\"BC-250 power controller\",\"sw\":\"%s\"}",
             base, cid, FW_VERSION);
}

// Builds item `step` of the announce sequence into topic/payload. Returns retain flag.
static bool mq_item(int step, char* topic, int tn, char* p, int pn) {
    static char dev[240];
    dev_json(dev, sizeof(dev));
    switch (step) {
        case 0:
            snprintf(topic, (size_t)tn, "%s/availability", base);
            snprintf(p, (size_t)pn, "online");
            return true;
        case 1:
            snprintf(topic, (size_t)tn, "homeassistant/switch/%s/power/config", cid);
            snprintf(p, (size_t)pn,
                     "{\"name\":\"Power\",\"uniq_id\":\"%s_power\",\"cmd_t\":\"%s/cmd/power\",\"stat_t\":\"%s/state\","
                     "\"val_tpl\":\"{{ value_json.power }}\",\"pl_on\":\"ON\",\"pl_off\":\"OFF\",\"ic\":\"mdi:gamepad-variant\",%s}",
                     cid, base, base, dev);
            return true;
        case 2:
            snprintf(topic, (size_t)tn, "homeassistant/button/%s/force_off/config", cid);
            snprintf(p, (size_t)pn,
                     "{\"name\":\"Force off\",\"uniq_id\":\"%s_force_off\",\"cmd_t\":\"%s/cmd/force_off\",\"pl_prs\":\"PRESS\","
                     "\"ic\":\"mdi:power-plug-off\",%s}",
                     cid, base, dev);
            return true;
        case 3:
            snprintf(topic, (size_t)tn, "homeassistant/button/%s/pair/config", cid);
            snprintf(p, (size_t)pn,
                     "{\"name\":\"Pair a new controller\",\"uniq_id\":\"%s_pair\",\"cmd_t\":\"%s/cmd/pair\",\"pl_prs\":\"PRESS\","
                     "\"ic\":\"mdi:bluetooth-connect\",%s}",
                     cid, base, dev);
            return true;
        case 4:
            snprintf(topic, (size_t)tn, "homeassistant/sensor/%s/state/config", cid);
            snprintf(p, (size_t)pn,
                     "{\"name\":\"State\",\"uniq_id\":\"%s_state\",\"stat_t\":\"%s/state\",\"val_tpl\":\"{{ value_json.state }}\","
                     "\"ic\":\"mdi:information-outline\",%s}",
                     cid, base, dev);
            return true;
        case 5:
            snprintf(topic, (size_t)tn, "homeassistant/sensor/%s/controllers/config", cid);
            snprintf(p, (size_t)pn,
                     "{\"name\":\"Controllers\",\"uniq_id\":\"%s_controllers\",\"stat_t\":\"%s/state\","
                     "\"val_tpl\":\"{{ value_json.controllers }}\",\"ic\":\"mdi:controller\",%s}",
                     cid, base, dev);
            return true;
        case 6:
            snprintf(topic, (size_t)tn, "homeassistant/sensor/%s/battery/config", cid);
            snprintf(p, (size_t)pn,
                     "{\"name\":\"Controller battery\",\"uniq_id\":\"%s_battery\",\"stat_t\":\"%s/state\","
                     "\"val_tpl\":\"{{ value_json.battery }}\",\"dev_cla\":\"battery\",\"unit_of_meas\":\"%%\",%s}",
                     cid, base, dev);
            return true;
        default:
            snprintf(topic, (size_t)tn, "%s/state", base);
            status_json(p, pn);
            return true;
    }
}

static void mq_incoming_topic(void* arg, const char* topic, u32_t tot_len) {
    (void)arg;
    (void)tot_len;
    snprintf(in_topic, sizeof(in_topic), "%s", topic);
}

static void mq_incoming_data(void* arg, const u8_t* data, u16_t len, u8_t flags) {
    (void)arg;
    if (!(flags & MQTT_DATA_FLAG_LAST)) return;
    char v[16];
    size_t n = len < sizeof(v) - 1 ? len : sizeof(v) - 1;
    memcpy(v, data, n);
    v[n] = 0;
    const char* cmd = strrchr(in_topic, '/');
    if (!cmd) return;
    cmd++;
    if (strcmp(cmd, "power") == 0) {
        if (strcmp(v, "ON") == 0) app_request(NET_REQ_ON);
        else if (strcmp(v, "OFF") == 0) app_request(NET_REQ_SHUTDOWN);
        else return;
    } else if (strcmp(cmd, "force_off") == 0) {
        app_request(NET_REQ_FORCE_OFF);
    } else if (strcmp(cmd, "pair") == 0) {
        app_request(NET_REQ_PAIR);
    } else {
        return;
    }
    printf("bc250: mqtt: %s %s\n", cmd, v);
}

static void mq_connected(mqtt_client_t* client, void* arg, mqtt_connection_status_t status) {
    (void)arg;
    if (status == MQTT_CONNECT_ACCEPTED) {
        printf("bc250: mqtt: connected to %s - announcing to Home Assistant\n", settings.mqtt_host);
        char t[48];
        snprintf(t, sizeof(t), "%s/cmd/#", base);
        mqtt_subscribe(client, t, 1, NULL, NULL);
        mq_step = 0;            // announce sequence starts on the next tick
        mq_pub_busy = false;
    } else {
        printf("bc250: mqtt: connection %s (%d) - retrying in 30 s\n",
               status == MQTT_CONNECT_REFUSED_NOT_AUTHORIZED_ || status == MQTT_CONNECT_REFUSED_USERNAME_PASS ? "refused: login"
                                                                                                          : "lost/failed",
               (int)status);
        mq_step = -1;
        mq_retry_at = to_ms_since_boot(get_absolute_time()) + 30000;
    }
}

static void mq_connect_ip(void) {
    struct mqtt_connect_client_info_t ci;
    memset(&ci, 0, sizeof(ci));
    static char will_topic[40];
    snprintf(will_topic, sizeof(will_topic), "%s/availability", base);
    ci.client_id = cid;
    ci.client_user = settings.mqtt_user[0] ? settings.mqtt_user : NULL;
    ci.client_pass = settings.mqtt_pass[0] ? settings.mqtt_pass : NULL;
    ci.keep_alive = 60;
    ci.will_topic = will_topic;
    ci.will_msg = "offline";
    ci.will_qos = 1;
    ci.will_retain = 1;
    err_t e = mqtt_client_connect(mq, &mq_ip, settings.mqtt_port, mq_connected, NULL, &ci);
    if (e != ERR_OK) {
        printf("bc250: mqtt: connect failed (%d) - retrying in 30 s\n", (int)e);
        mq_retry_at = to_ms_since_boot(get_absolute_time()) + 30000;
    }
}

static void mq_dns_found(const char* name, const ip_addr_t* ip, void* arg) {
    (void)arg;
    mq_busy_dns = false;
    if (!ip) {
        printf("bc250: mqtt: can't find '%s' - retrying in 30 s\n", name);
        mq_retry_at = to_ms_since_boot(get_absolute_time()) + 30000;
        return;
    }
    mq_ip = *ip;
    mq_connect_ip();
}

// ---- v11: connection test for the settings page: a second, short-lived client with the typed settings
enum { MT_IDLE, MT_RUN, MT_OK, MT_FAIL };
static struct {
    int st;
    bool dns, free_pending;
    char host[64], user[32], pass[64], id[24], msg[100];
    uint16_t port;
    ip_addr_t ip;
    uint32_t until;
    mqtt_client_t* cl;
} mt;

static bool mqtt_up(void) { return mq && mqtt_client_is_connected(mq); }

static void mt_end(int st, const char* m) {
    if (mt.st != MT_RUN) return;
    mt.st = st;
    snprintf(mt.msg, sizeof(mt.msg), "%s", m);
    memset(mt.pass, 0, sizeof(mt.pass));
    mt.free_pending = true;   // freed in mqtt_test_task, never inside the client's own callback
    printf("bc250: mqtt test: %s\n", m);
}

static void mt_connected(mqtt_client_t* client, void* arg, mqtt_connection_status_t status) {
    (void)client;
    (void)arg;
    if (status == MQTT_CONNECT_ACCEPTED) mt_end(MT_OK, "Connected ✓ - the broker accepted the login");
    else if (status == MQTT_CONNECT_REFUSED_USERNAME_PASS || status == MQTT_CONNECT_REFUSED_NOT_AUTHORIZED_)
        mt_end(MT_FAIL, "Wrong user or password");
    else if (status == MQTT_CONNECT_REFUSED_IDENTIFIER || status == MQTT_CONNECT_REFUSED_PROTOCOL_VERSION ||
             status == MQTT_CONNECT_REFUSED_SERVER)
        mt_end(MT_FAIL, "The broker refused the connection");
    else
        mt_end(MT_FAIL, "No answer - check the address and port");
}

static void mt_connect(void) {
    struct mqtt_connect_client_info_t ci;
    memset(&ci, 0, sizeof(ci));
    ci.client_id = mt.id;
    ci.client_user = mt.user[0] ? mt.user : NULL;
    ci.client_pass = mt.pass[0] ? mt.pass : NULL;
    ci.keep_alive = 10;
    if (mqtt_client_connect(mt.cl, &mt.ip, mt.port, mt_connected, NULL, &ci) != ERR_OK)
        mt_end(MT_FAIL, "No answer - check the address and port");
}

static void mt_dns_found(const char* name, const ip_addr_t* ip, void* arg) {
    (void)name;
    (void)arg;
    mt.dns = false;
    if (mt.st != MT_RUN) return;
    if (!ip) {
        mt_end(MT_FAIL, "Address not found");
        return;
    }
    mt.ip = *ip;
    mt_connect();
}

static bool mqtt_test_start(const char* body, char* err, int en) {
    if (mt.st == MT_RUN || mt.free_pending || mt.dns) return snprintf(err, (size_t)en, "A test is already running"), false;
    if (w != W_UP) return snprintf(err, (size_t)en, "The Pico isn't on your Wi-Fi right now"), false;
    char v[80];
    memset(&mt, 0, sizeof(mt));
    if (!form_get(body, "mqtt_host", mt.host, sizeof(mt.host)) || !mt.host[0])
        return snprintf(err, (size_t)en, "Type the broker address first"), false;
    mt.port = 1883;
    if (form_get(body, "mqtt_port", v, sizeof(v))) {
        int p = atoi(v);
        if (p > 0 && p < 65536) mt.port = (uint16_t)p;
    }
    form_get(body, "mqtt_user", mt.user, sizeof(mt.user));
    form_get(body, "mqtt_pass", mt.pass, sizeof(mt.pass));
    if (!mt.pass[0] && strcmp(mt.user, settings.mqtt_user) == 0)   // "unchanged": the saved password
        snprintf(mt.pass, sizeof(mt.pass), "%s", settings.mqtt_pass);
    snprintf(mt.id, sizeof(mt.id), "%st", cid);
    mt.cl = mqtt_client_new();
    if (!mt.cl) return snprintf(err, (size_t)en, "Out of memory - try again"), false;
    mt.st = MT_RUN;
    mt.until = now_ms_net() + 10000;
    snprintf(mt.msg, sizeof(mt.msg), "Testing %s:%u…", mt.host, mt.port);
    printf("bc250: mqtt test: %s:%u%s\n", mt.host, mt.port, mt.user[0] ? " (with login)" : "");
    err_t e = dns_gethostbyname(mt.host, &mt.ip, mt_dns_found, NULL);
    if (e == ERR_OK) mt_connect();
    else if (e == ERR_INPROGRESS) mt.dns = true;
    else mt_end(MT_FAIL, "Address not found");
    return true;
}

static void mqtt_test_task(uint32_t t) {
    if (mt.st == MT_RUN && (int32_t)(t - mt.until) >= 0) mt_end(MT_FAIL, "No answer - check the address and port");
    if (mt.free_pending && mt.cl) {
        mqtt_disconnect(mt.cl);
        mqtt_client_free(mt.cl);
        mt.cl = NULL;
    }
    if (mt.cl == NULL) mt.free_pending = false;
}

static int mqtt_test_json(char* b, int n) {
    static const char* const names[] = {"idle", "testing", "ok", "failed"};
    char m[140];
    json_str(m, sizeof(m), mt.msg);
    return snprintf(b, (size_t)n, "{\"ok\":true,\"state\":\"%s\",\"msg\":%s}", names[mt.st], m);
}

static void mqtt_on_wifi(bool up) {
    mq_want = up;
    if (!up && mq && mqtt_client_is_connected(mq)) mqtt_disconnect(mq);
    mq_retry_at = 0;
    mq_step = -1;
}

static void mqtt_task(uint32_t t) {
    static uint32_t seen = 0xFFFFFFFFu;
    if (!mq && !settings_ha_active()) return;   // v12: Home Assistant off - no MQTT client at all
    if (!mq) {
        mq = mqtt_client_new();
        if (!mq) return;
        mqtt_set_inpub_callback(mq, mq_incoming_topic, mq_incoming_data, NULL);
    }
    // v12: only when something Home Assistant uses changed (not on every save, e.g. the sound level)
    static char mq_cfg[sizeof(settings.mqtt_host) + sizeof(settings.mqtt_user) + sizeof(settings.mqtt_pass) + 16];
    bool mq_changed = false;
    if (settings_version != seen) {
        seen = settings_version;
        char cfg[sizeof(mq_cfg)];
        snprintf(cfg, sizeof(cfg), "%d|%s|%u|%s|%s", settings.ha_on, settings.mqtt_host, settings.mqtt_port,
                 settings.mqtt_user, settings.mqtt_pass);
        mq_changed = strcmp(cfg, mq_cfg) != 0;
        memcpy(mq_cfg, cfg, sizeof(mq_cfg));
    }
    if (mq_changed) {   // broker changed: reconnect with the new settings
        if (mqtt_client_is_connected(mq)) {
            // v12: switched off (or broker changed): tell Home Assistant first, so the device shows "unavailable"
            char tp[40];
            snprintf(tp, sizeof(tp), "%s/availability", base);
            mqtt_publish(mq, tp, "offline", 7, 1, 1, NULL, NULL);
            mqtt_disconnect(mq);
            if (!settings_ha_active()) printf("bc250: home assistant: turned off\n");
        }
        mq_retry_at = t;
        mq_step = -1;
    }
    if (!mq_want || !settings_ha_active()) {
        if (mqtt_client_is_connected(mq)) mqtt_disconnect(mq);
        return;
    }
    if (!mqtt_client_is_connected(mq)) {
        if (mq_busy_dns || (int32_t)(t - mq_retry_at) < 0) return;
        mq_retry_at = t + 30000;   // next attempt if this one never answers
        err_t e = dns_gethostbyname(settings.mqtt_host, &mq_ip, mq_dns_found, NULL);
        if (e == ERR_OK) mq_connect_ip();
        else if (e == ERR_INPROGRESS) mq_busy_dns = true;
        return;
    }
    if (mq_pub_busy) return;
    static char topic[80], payload[1600];
    if (mq_step >= 0 && mq_step < MQ_ITEMS) {   // announce sequence, one message at a time
        bool retain = mq_item(mq_step, topic, sizeof(topic), payload, sizeof(payload));
        if (mq_pub(topic, payload, retain)) mq_step++;
        if (mq_step == MQ_ITEMS) {
            mq_step = -1;
            mq_state_at = t;
        }
        return;
    }
    if (change_pending || t - mq_state_at >= 30000) {
        mq_item(MQ_ITEMS - 1, topic, sizeof(topic), payload, sizeof(payload));
        if (mq_pub(topic, payload, true)) {
            change_pending = false;
            mq_state_at = t;
        }
    }
}


// ================================================================== API
void net_init(void) {
    pico_unique_board_id_t id;
    pico_get_unique_board_id(&id);
    snprintf(id_hex, sizeof(id_hex), "%02x%02x%02x", id.id[5], id.id[6], id.id[7]);
    snprintf(base, sizeof(base), "bc250/%s", id_hex);
    snprintf(cid, sizeof(cid), "bc250_%s", id_hex);
    mq_step = -1;
}

void net_task(uint32_t t) {
    up_task(t);   // v9: firmware upload -> flash, restart into it
    wifi_task(t);
    scan_task(t);
    if (w == W_UP) mqtt_task(t);
    else change_pending = false;
    mqtt_test_task(t);   // v11
}

void net_print_status(void) {
    const char* ws = !wifi_allowed(now_ms_net()) ? "off right now"
                     : ap_on ? "setup hotspot on (join " SETUP_HOTSPOT_SSID ", open http://192.168.4.1)"
                     : !settings.ssid[0] ? "not set up (log port: wifi NETWORK|PASSWORD)"
                     : w == W_UP       ? "connected"
                                       : "connecting";
    printf("bc250: net: wifi mode '%s'%s; ", net_mode_name(settings.wifi_mode), req_active(now_ms_net()) ? " (turned on now)" : "");
    printf("wifi %s", ws);
    if (settings.ssid[0]) printf(" ('%s')", settings.ssid);
    if (w == W_UP) {
        int32_t rssi = 0;
        cyw43_wifi_get_rssi(&cyw43_state, &rssi);
        printf(", address %s, signal %ld dBm, web http://bc250.local", ip4addr_ntoa(netif_ip4_addr(sta_netif())), (long)rssi);
    }
    printf("\nbc250: net: phone page through SteamOS: %s%s", page_lost(now_ms_net()) ? "lost" : page_seen ? "yes, http://" : "no",
           page_seen ? page_ip : "");
    if (last_join[0]) printf("; last time the Pico joined: %s", last_join);
    if (!FEATURE_HOME_ASSISTANT) {
        printf("\nbc250: net: web pin %s\n", settings.pin[0] ? "set" : "off");
        return;
    }
    printf("\nbc250: net: home assistant %s", !settings.mqtt_host[0] ? "off - no broker set (log port: mqtt HOST[:PORT] [USER|PASSWORD])"
                                         : !settings.ha_on ? "off (mqtt on = turn on)"
                                         : (mq && mqtt_client_is_connected(mq)) ? "connected"
                                                                                : "not connected");
    if (settings.mqtt_host[0]) printf(" (%s:%u, topics %s/...)", settings.mqtt_host, settings.mqtt_port, base);
    printf(", web pin %s\n", settings.pin[0] ? "set" : "off");
}
