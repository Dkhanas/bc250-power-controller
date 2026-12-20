// BC-250 power controller - user settings
// Everything you may want to tweak lives in this file.
#pragma once

// ---------------------------------------------------------------- pins
#define PIN_PSU         15   // GP15 (pin 20) -> R1 -> Q1 base. High = PSU on (PS_ON pulled to GND)
#define PIN_LED         16   // GP16 (pin 21) -> button LED+
#define PIN_BUTTON      17   // GP17 (pin 22) <- button C, internal pull-up, pressed = low
#define PIN_TPM         2    // GP2  (pin 4)  <- R3 <- TPM pin 9, internal pull-down, high = BC-250 running

// ---------------------------------------------------------------- buzzer (v12, optional)
// Passive piezo (e.g. KY-006 module: S -> GP18, - -> GND). Found by itself at start-up; Settings -> Sounds.
#define BUZZER_PIN          18   // GP18 (pin 24); PWM slice 1A (the LED on GP16 is slice 0A)
#define BUZZER_PIN_B        19   // GP19 (pin 25, next to pin 24): optional 2nd leg for the piezo = about twice as loud
                                 // (piezo between GP18 and GP19 instead of GP18 and GND). -1 = not used.
#define BUZZER_ACTIVE_LOW   0    // 1 = a module that sounds on LOW (PNP driver; the check can't see those: "use it anyway")
// Volume (v12.4: three levels) = % of each tone period the pin is on. Loudness follows sin(180 deg x duty), so half
// the duty isn't half as loud: 50 = loudest, 14 = about -7 dB, 6 = about -15 dB (even steps).
#define BUZZER_DUTY_LOUD    50
#define BUZZER_DUTY_MEDIUM  14
#define BUZZER_DUTY_QUIET   6
// Check: pin pulled low, then released with the internal pull-up. Still low after BUZZER_DETECT_US = a piezo (a few
// nF) or a driver transistor is connected. A bare pin reads high within ~1 us. Waits at most BUZZER_DETECT_MAX_US.
#define BUZZER_DETECT_US    40
#define BUZZER_DETECT_MAX_US 10000

// ---------------------------------------------------------------- button
#define BUTTON_DEBOUNCE_MS      30
#define BUTTON_LONG_PRESS_MS    5000    // hold this long = force PSU off
// v7: pairing window - new controllers are accepted for PAIRING_WINDOW_MS, otherwise controllers in pairing
// mode are ignored. v9: opened by a DOUBLE CLICK of the case button (was: hold 2 s).
// A click = press shorter than CLICK_MAX_MS. A single click waits DOUBLE_CLICK_MS for a second one before it acts
// (power on / shut down); a longer press (up to the force-off warning) acts at once on release.
#define CLICK_MAX_MS            600
#define DOUBLE_CLICK_MS         400
#define FORCE_OFF_WARN_MS       4500    // PSU on: LED goes dark; released after this = nothing; 5 s = force off
#define PAIRING_WINDOW_MS       60000
#define LED_BLINK_PAIRING_MS    100     // pairing window: double blink

// ---------------------------------------------------------------- power sequencing
#define TPM_DEBOUNCE_MS         50
#define TPM_OFF_DELAY_MS        5000    // TPM low this long while running -> PSU off
// PSU on but TPM never went high (board did not boot) -> PSU off after this.
// 0 = never (leave PSU on until the button is held).
#define BOOT_TIMEOUT_MS         180000
// After the USB power key was sent: if the board is still running after this,
// go back to "running" (LED solid) so a new short press can try again.
#define SHUTDOWN_WAIT_MS        90000
// Length of the USB power-key "press"
#define POWER_KEY_PRESS_MS      150

// ---------------------------------------------------------------- Bluetooth
// After the PSU turns off, controllers that (re)connect within this window do NOT
// wake the board - they are dropped instead. Stops a controller that auto-reconnects
// right after shutdown from switching the BC-250 straight back on.
#define BT_WAKE_COOLDOWN_MS     20000
// Up to this many controllers at once (also the Bluepad32 limit in sdkconfig.h).
// All the same kind (all DualSense, all DS4 or all Switch Pro) -> each appears as the real thing.
// Mixed kinds, or other controllers -> each appears as an Xbox 360 pad.
#define MAX_PADS                4
// Duration passed to the controller for each rumble command (games refresh/stop it).
#define RUMBLE_DURATION_MS      5000

// ---------------------------------------------------------------- button LED (0..255)
#define LED_BRIGHTNESS_ON       255
#define LED_BRIGHTNESS_STANDBY  0       // e.g. 8 for a faint glow while off
#define LED_BLINK_STARTING_MS   500     // half-period while booting
#define LED_BLINK_STOPPING_MS   125     // half-period while shutting down

// ---------------------------------------------------------------- safety
// While the PSU is off the Pico keeps its USB connection switched off (no D+ pull-up).
// Otherwise it leaks power into the unpowered BC-250 (its LEDs glow) and, because the
// RP2350 cannot tell "host switched off" from "host asleep", it keeps waiting for a host
// that is gone. USB is switched on when the PSU turns on and the BC-250's USB port has 5 V.
// 1 = only enable USB when the BC-250's USB 5 V is seen on the Pico's VBUS pin.
// 0 = ignore VBUS (use with a cable whose VBUS line is cut/taped, the recommended setup:
//     otherwise the Pico's VSYS->VBUS diode leaks 5VSB into the switched-off BC-250).
#define USE_VBUS_SENSE          1       // v4: back to 1 - the cable's red wire is still connected
#define VBUS_POLL_MS            250     // only polled while the PSU is on (no CYW43 traffic in standby)
// While the PSU is off a hardware watchdog restarts the Pico if the firmware ever stops
// running for this long. (Not armed while the PSU is on, so a restart can never cut power.)
#define WATCHDOG_OFF_MS         3000
#define WATCHDOG_ON_MS          8000    // v12.6: console on (a restart then stops the controllers ~20 s, so only for a real hang)

// ---------------------------------------------------------------- Bluetooth self-healing (v4)
// Seen on the real build: after a day or so in standby the button still worked but controllers
// could no longer wake the board until the PSU was unplugged. These restart the Pico by itself.
// A restart only ever happens while the PSU is OFF (GP15 is low after reset, PSU stays off),
// and paired controllers stay saved in flash.
//
// Health check: ask the radio a harmless question every BT_HEALTH_PERIOD_MS. No answer
// BT_HEALTH_MAX_MISSES times in a row (or the stack not running for BT_HEALTH_NOT_READY_MS)
// -> Bluetooth is considered dead.
#define BT_HEALTH_PERIOD_MS     10000
#define BT_HEALTH_TIMEOUT_MS    3000
#define BT_HEALTH_MAX_MISSES    3
#define BT_HEALTH_NOT_READY_MS  60000
// v5: Bluetooth restart without touching the PSU (works while the board is running).
// Also triggered when page scan is off (controllers can't connect), when a controller links up
// but never becomes ready within BT_CONNECT_STUCK_MS, or fails to connect BT_CONNECT_FAILS_MAX
// times within BT_CONNECT_WINDOW_MS.
#define BT_CONNECT_STUCK_MS     20000
#define BT_CONNECT_FAILS_MAX    3
#define BT_CONNECT_WINDOW_MS    60000
// v10: restart Bluetooth when a Bluetooth LE controller (Xbox) drops before it is ready this many times in a
// row, however far apart the attempts are. A controller that gets ready resets the count.
#define BT_LE_FAILS_MAX         2
// v12.1.2: a Bluetooth LE controller (Xbox) counts as gone after this long without a signal (BTstack: 720 ms).
// Longer = rides out short gaps; during a gap the last buttons / sticks stay as they were.
#define BT_LE_LINK_TIMEOUT_MS   4000
#define BT_LE_BATTERY_PERIOD_MS 300000   // v12.3.1: how often its battery level is read
#define BT_LE_RSSI_PERIOD_MS    5000   // how often its signal strength is measured (status line, log when it drops)
// v12: outside the pairing window the Pico doesn't search for new controllers (no BR/EDR inquiry) and the BLE scan
// (bonded Xbox controllers reconnect through it) runs at window / interval, in 0.625 ms units: 30 ms every 300 ms.
// Bluepad32's default (always 100 % + inquiry) left Wi-Fi almost no air time.
#define BT_LE_SCAN_IDLE_WINDOW   48
#define BT_LE_SCAN_IDLE_INTERVAL 480
// v12.6: with a controller connected it searches less (11 ms every 300 ms): a search and the controller share the radio.
#define BT_LE_SCAN_PLAY_WINDOW   18
// v12.6: an Xbox controller should send at least every 11.25 ms (units of 1.25 ms). If its link is slower, we ask for this.
#define BT_LE_INTERVAL_MIN       7
#define BT_LE_INTERVAL_MAX       9
#define BT_RESTART_STOP_MS      10000   // stack must stop within this
#define BT_RESTART_START_MS     20000   // and be running again within this
// At most this many Bluetooth restarts per window; after that the Pico restarts itself
// at the next power-off (as in v4).
#define BT_RESTART_MAX_IN_WINDOW 3
#define BT_RESTART_WINDOW_MS    (30u * 60u * 1000u)
// v6: pairing key guard. Bluepad32 deletes a controller's pairing key when one reconnect attempt fails;
// the Pico keeps a backup of every key that worked and restores it. Checked this often.
#define KEY_GUARD_CHECK_MS      500

// ---------------------------------------------------------------- low battery (v8)
// Bluepad32 reports 1 (empty) .. 255 (full), 0 = unknown (DualSense / DualShock report it).
// At or below LOW_BATTERY_LEVEL the controller rumbles briefly every LOW_BATTERY_REMIND_MS,
// and the button LED blinks off briefly every 3 s while the console is on.
#define LOW_BATTERY_LEVEL       51      // ~20 %
#define LOW_BATTERY_REMIND_MS   (10u * 60u * 1000u)

// ---------------------------------------------------------------- Wi-Fi setup hotspot (v8)
// No network saved yet -> the Pico opens its own Wi-Fi with a settings page at http://192.168.4.1.
// Saved network unreachable for WIFI_FAIL_TO_SETUP_MS -> hotspot for SETUP_HOTSPOT_MS, then it tries again.
#define SETUP_HOTSPOT_SSID      "BC250-setup"
#define SETUP_HOTSPOT_PASSWORD  ""          // "" = open (easiest); or at least 8 characters for WPA2
#define WIFI_FAIL_TO_SETUP_MS   (5u * 60u * 1000u)
#define SETUP_HOTSPOT_MS        (10u * 60u * 1000u)
// Setup page "Connect" (v9): the Pico first joins the network with the hotspot still on, for up to WIFI_TEST_MS.
// Only if that works is it saved; the hotspot then stays until the page has shown the result (max WIFI_TEST_SHOW_MS).
#define WIFI_TEST_MS            (30u * 1000u)
#define WIFI_TEST_SHOW_MS       (90u * 1000u)

// Firmware update from the web page (v9). A new firmware starts "on trial": it is kept once it has run for
// OTA_BUY_AFTER_MS with Bluetooth working. If Bluetooth isn't up by OTA_BUY_DEADLINE_MS (or it hangs), the
// Pico goes back to the previous firmware by itself.
#define OTA_BUY_AFTER_MS        10000
#define OTA_BUY_DEADLINE_MS     60000
// v12.6: a firmware sent over USB by SteamOS while the console is on waits in the free slot. The Pico restarts into it this
// long after the console went off (never before: a restart cuts the power).
#define OTA_STAGED_DELAY_MS     4000

// ---------------------------------------------------------------- turn off when not used (v11, Settings page)
// The time itself is a setting (Settings -> "Turn off when not used", or `autooff MIN` on the log port; 0 = never).
// "Used" = a controller button press, a stick / trigger moved more than AUTO_OFF_AXIS_MOVE, a controller connecting,
// the case button. AUTO_OFF_WARN_MS before the shutdown, connected controllers rumble; touching anything cancels.
// The shutdown is the clean one (USB power key), as a short press of the case button.
#define AUTO_OFF_WARN_MS        60000
#define AUTO_OFF_AXIS_MOVE      60      // sticks: -512..511, triggers: 0..1023
#define AUTO_OFF_MAX_MIN        1440    // longest accepted setting (24 h)

// ---------------------------------------------------------------- when Wi-Fi runs (v8, Settings page)
// Mode "only when turned on" (default): hold the case button WIFI_HOLD_MS with the console off and release
// (LED stays lit = release now). Wi-Fi then stays on until the page hasn't been used for WIFI_REQUEST_MS.
// The same request turns Wi-Fi on temporarily in every other mode too.
#define WIFI_HOLD_MS            8000
#define WIFI_REQUEST_MS         (30u * 60u * 1000u)
// Mode "only while the console is off": Wi-Fi goes off this long after the console is ready (v12.5.1; see READY_WAIT_MS)
#define WIFI_WHILE_OFF_GRACE_MS 15000
// v12.6: while the console is on, SteamOS serves the phone page (bc250-page service, steamos/install.sh) and says so over
// USB every few seconds. The Pico's Wi-Fi is off then. Wi-Fi comes back on before the console goes away:
//  - the shutdown begins, or SteamOS says "page bye"; - the case button (or the page's power button) is being held
//    (WIFI_PREPARE_MS after the last sign of it); - SteamOS was heard and then silent for PAGE_LOST_MS (frozen).
#define PAGE_LOST_MS            15000
#define WIFI_PREPARE_MS         8000
#define PAGE_BYE_MAX_MS         120000   // "page bye", but the console never went off: Wi-Fi off again after this
// v12.6: "Test connection" over USB: join (up to WIFI_TEST_MS), reach TEST_HOST, then stay connected this long so that
// SteamOS can open the Pico's page (it normally says when it is done)
#define USB_TEST_HOLD_MS        15000
#define USB_TEST_NET_MS         8000
#define USB_TEST_HOST           "google.com"
// v12.6: 0 = Home Assistant is hidden and never runs (pages, log port); saved broker settings stay. 1 = as in v12.5.
#define FEATURE_HOME_ASSISTANT  0
// v12.5: the console counts as "starting" on the page until the BC-250 says `ready` (Steam shows on the TV; sent by the
// helper from steamos/install.sh), at most this long after power-on (no helper installed). Wi-Fi also stays on until then
// + WIFI_WHILE_OFF_GRACE_MS, however it was switched on (v12.5.1). Was 90 s: a slow start took 87 s (19 Dec 2026).
#define READY_WAIT_MS           180000
// Safety net: with the PSU off and no controller connected, restart the Pico this often anyway.
// 0 = never.
#define IDLE_RESTART_MS         (6u * 60u * 60u * 1000u)   // 6 hours
// Don't restart within this long after the PSU went off, or while the button is pressed.
#define RESTART_QUIET_MS        60000
// Status line in the log (USB serial + UART GP0 115200) this often. 0 = off.
#define STATUS_LOG_MS           300000

// ---------------------------------------------------------------- log (v5)
// RAM log size. Readable on the BC-250 over USB serial while no controller is connected.
#define LOG_SIZE                16384
