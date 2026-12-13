// v12: optional buzzer (passive piezo, e.g. KY-006) on BUZZER_PIN (GP18) and GND: short sounds for the case button,
// pairing and the auto-off warning. Played by a non-blocking tone sequencer on the pin's PWM.
//
// Whether one is connected is checked at start-up (and on "Check again"): a piezo is a small capacitor, so the pin,
// pulled low and then let go with the internal pull-up, takes a while to read high; a bare pin is high at once.
// A buzzer the check can't see (e.g. one behind a PNP driver) can be enabled by hand (settings.buzzer_mode).
// Call everything with the cyw43 async_context lock held (main loop / web handlers / log port).
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SND_POWER_ON,       // power on (any source): soft two-note rising chime
    SND_SHUTDOWN,       // click -> shutdown key sent: short falling chirp
    SND_IGNORED,        // click ignored (still booting / key can't be sent): one low short buzz
    SND_PAIR_OPEN,      // pairing window open: two short beeps
    SND_PAIRED,         // controller paired: three-note "ok"
    SND_PAIR_TIMEOUT,   // pairing window closed, nothing paired: one low beep
    SND_FORCE_TICK,     // holding past 4.5 s (console on): tick every 0.25 s
    SND_FORCE_OFF,      // hold 5 s -> force off: long low tone
    SND_WIFI_ON,        // hold 8 s -> Wi-Fi on: two high beeps
    SND_WIFI_OFF,       // controller combo -> Wi-Fi off: two falling beeps
    SND_AUTO_OFF_WARN,  // "turn off when not used": 1 minute left - three beeps
    SND_TEST,           // Settings -> Sounds -> Test
    SND_COUNT
} sound_t;

void buzzer_init(void);              // once at start-up, before anything else uses the pin: check + PWM set-up
bool buzzer_detect(void);            // check again now (stops a sound); returns found
bool buzzer_found(void);             // the last check found one
bool buzzer_usable(void);            // found, or enabled by hand (Settings / `buzzer on`)
void buzzer_play(sound_t s);         // with the current volume; nothing if sounds are off or there's no buzzer
void buzzer_play_at(sound_t s, int sound);   // with this volume (SOUND_*), for the Test button before saving
void buzzer_task(uint32_t now_ms);   // main loop
void buzzer_print_status(void);      // log port `buzzer`
