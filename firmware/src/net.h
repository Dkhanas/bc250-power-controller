// Wi-Fi (v8): web page at http://bc250.local and Home Assistant over MQTT (auto-discovery).
// Settings come from settings.h (set once over the log port). Everything here runs with the
// async_context lock held (main loop) or inside lwIP callbacks (which hold it too).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "config.h"

// v12.5: ms from `at` to `t`. `t` is read at the start of a loop, so something that happened during it can be a ms or two
// "later": that counts as 0, not as 49 days (it restarted the Pico after every shutdown and could cancel an auto-off).
static inline uint32_t ms_since(uint32_t t, uint32_t at) {
    uint32_t d = t - at;
    return d > UINT32_MAX - 60000u ? 0 : d;
}

typedef enum { NET_REQ_NONE, NET_REQ_ON, NET_REQ_SHUTDOWN, NET_REQ_FORCE_OFF, NET_REQ_PAIR } net_req_t;

typedef struct {
    const char* state;      // "OFF" / "STARTING" / "RUNNING" / "STOPPING"
    bool psu;
    uint32_t uptime_s;
    uint32_t on_s;          // v12.3: seconds since the console was switched on, 0 = off
    bool ready;             // v12.5: started up, SSH works (or READY_WAIT_MS passed)
    bool pairing;
    int pads;               // connected controllers
    int battery_min;        // lowest battery in %, -1 = unknown / none
    int battery[MAX_PADS];  // per slot, -1 = no controller or unknown
    int auto_off_min;       // v11: turn off after this many minutes without use, 0 = never
    long auto_off_in_s;     // v11: seconds until that shutdown, -1 = not counting (console not running / never)
    uint32_t restarts;      // v11: Pico self-restarts since power-on
    bool bt_on;             // v11: Bluetooth chip started (cyw43 init ok)
    bool bt_dead;           // v11: Bluetooth repairs didn't help (Pico restarts after the next power-off)
} app_status_t;

// Provided by main.c
void app_get_status(app_status_t* s);
void app_request(net_req_t r);
void app_note_use(void);   // v11: the console counts as "used" now (web page used, `busy` from the BC-250) - auto-off

void app_note_ready(void); // v12.5: `ready` from the BC-250: network and SSH are up

void net_init(void);              // once, after settings_load()
void net_task(uint32_t now_ms);   // main loop, lock held
void net_notify_change(void);     // something changed: publish the state soon
void net_radio_was_reset(void);   // the CYW43 chip was reset (Bluetooth repair): rejoin Wi-Fi
int net_usb_api(const char* cmd, char* out, int n);   // v12.2: JSON for the Decky plugin over the log port
void net_print_status(void);      // "net" command on the log port
void net_wifi_request(void);      // turn Wi-Fi on now (case button 8 s / log port), for WIFI_REQUEST_MS after last use
void net_console_on(bool on);     // console state, for WIFI_MODE_WHILE_OFF
void net_started_from_page(void);  // v12.5: switched on from the page / Home Assistant: Wi-Fi on until it's ready
void net_console_ready(void);
bool net_wifi_is_on(void);        // v12: Wi-Fi allowed to run right now (mode or request)
void net_wifi_off_now(void);      // v12: off now (controller combo), until turned on again or the console turns on/off
const char* net_mode_name(int mode);
