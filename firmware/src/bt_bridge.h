// Bluetooth controllers (Bluepad32) -> pad slots (pads.h).
// Call these with the cyw43 async_context lock held (Bluepad32 callbacks already run inside it).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "pads.h"

// Event counters set by Bluetooth callbacks, compared by main.c
extern volatile uint32_t bt_ev_connected;      // a controller became ready
extern volatile uint32_t bt_ev_system_button;  // PS / Xbox / Home button pressed
extern volatile uint32_t bt_ev_activity;       // any button pressed
extern volatile uint32_t bt_ev_input;          // v11: button pressed or stick / trigger moved (auto-off)

void bt_bridge_start(void);            // once, after cyw43_arch_init()
void bt_disconnect_all(void);          // drop every controller (they go to sleep)
void bt_rumble(uint8_t slot, uint8_t strong, uint8_t weak);   // Xbox 360 mode rumble
void bt_rumble_ms(uint8_t slot, uint8_t strong, uint8_t weak, uint16_t ms);   // v12: rumble for ms
void bt_native_task(uint32_t now_ms);  // feature-report fetching + USB -> controller output reports

// Bluetooth health check: pings the radio with a harmless HCI command every BT_HEALTH_PERIOD_MS.
// v5: on trouble it first restarts only Bluetooth (radio chip reset + stack re-init), which keeps
// the board running. Returns false only if that keeps failing.
bool bt_health_task(uint32_t now_ms);
void bt_health_status(uint32_t now_ms, char* buf, int len);   // one-line summary for the log
typedef struct {            // v11: the same, for the web status page
    bool ready;             // stack up and working
    uint32_t last_ok_s;     // seconds since the radio last answered the health check (0 = never/now)
    uint32_t conn_try, conn_fail;
    uint32_t repairs_ok, repairs;   // Bluetooth-only restarts that helped / all
    uint32_t keys_restored;
    bool gave_up;           // repairs didn't help: Pico restarts after the next power-off
} bt_health_t;
void bt_health_info(uint32_t now_ms, bt_health_t* h);
bool bt_restarting(void);      // Bluetooth restart in progress (don't touch the CYW43 chip)
bool bt_stack_ready(void);     // Bluetooth stack up and working (v9: a new firmware is kept only then)
void bt_radio_task(uint32_t now_ms);   // v12: search for new controllers only while pairing (frees the radio for Wi-Fi)

// v7: pairing window. Outside it, controllers in pairing mode are ignored (bonded controllers
// still reconnect). Closes after PAIRING_WINDOW_MS or as soon as a new controller is paired.
void bt_pairing_start(void);
bool bt_pairing_active(void);

// v8: for the web page
typedef struct {
    char addr[18];     // "AA:BB:CC:DD:EE:FF"
    char name[24];
    bool connected;
    char level[10];    // v11: Xbox: "full" / "medium" / "low" / "critical" ("" = battery is an exact %)
    bool charging;     // v11: Xbox: charging
    bool usb;          // v11: Xbox: powered by the cable
    int battery;       // %, -1 = unknown / not connected
    int signal;        // v12.2: dBm, 0 = unknown (measured for Bluetooth LE controllers only, i.e. Xbox)
    int last;          // v12.3: battery when it was last connected, %, -1 = unknown
    char last_level[10];   // v12.3: same as a level (Xbox), "" = `last` is exact
} bt_ctrl_info_t;
int bt_controllers(bt_ctrl_info_t* out, int max);   // controllers paired with the Pico
bool bt_forget(const char* addr);                   // unpair one ("AA:BB:..."); false if unknown

typedef struct {
    bool active;
    int left_s;
    uint32_t seq;      // changes when a pairing window ends
    char result[8];    // "paired" / "timeout" / ""
    char name[24];     // what got paired
} bt_pair_info_t;
void bt_pairing_info(bt_pair_info_t* pi);
void bt_restart_now(void);
// v12: the slot of a controller that has held the Wi-Fi combo (PS/Xbox/Home + Options/Menu/+, or
// Share/View/- + Options/Menu/+) for WIFI_COMBO_MS - once per hold; -1 = none
int bt_wifi_combo_task(uint32_t now_ms);     // manual restart (log port command), for testing
