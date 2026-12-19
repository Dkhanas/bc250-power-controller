// Network settings (v8), kept in the Pico's flash (BTstack TLV store, own tag), set from the log port.
// Nothing secret lives in the source code or the repo.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t magic;
    char ssid[33];
    char pass[64];
    char mqtt_host[64];   // empty = MQTT off
    uint16_t mqtt_port;
    char mqtt_user[32];
    char mqtt_pass[64];
    char pin[16];         // empty = web actions need no PIN
    uint8_t wifi_mode;    // WIFI_MODE_* : when Wi-Fi may run
    uint16_t auto_off_min;   // v11: clean shutdown after this many minutes without use, 0 = never.
                             // Sits in what was padding before v11 (same size), so older settings load as 0.
    // ---- v12: everything from here on is stored under a second flash tag, so the part above keeps the v8-v11
    // layout (older firmware still reads it) and nothing saved before is lost. 0 = default for every field.
    uint32_t magic2;
    uint8_t ha_on;           // Home Assistant (MQTT) on. Off by default; the broker settings are kept while off.
    uint8_t sound;           // SOUND_* : button sounds (only with a buzzer)
    uint8_t buzzer_mode;     // BUZZER_MODE_* : use the buzzer only when found / always
    uint8_t port_idle_only;  // v12.1: 1 = USB log port only while no controller is connected (as up to v12.0)
    uint8_t spare[24];       // room for later settings (keeps the stored size the same)
} settings_t;

// Stored in flash: don't renumber. Loud was called "Normal" up to v12.3; medium came later (v12.4), hence 3.
enum { SOUND_LOUD = 0, SOUND_QUIET = 1, SOUND_OFF = 2, SOUND_MEDIUM = 3 };
enum {
    BUZZER_MODE_AUTO = 0,    // found at start-up (or by "Check again") -> used; not found -> sounds disabled
    BUZZER_MODE_ON = 1,      // "I have one connected": used even when not found (e.g. a buzzer with a driver)
};

enum {
    WIFI_MODE_ALWAYS = 0,      // always on
    WIFI_MODE_WHILE_OFF = 1,   // only while the console is off (never during play) - default from v11
    WIFI_MODE_ON_REQUEST = 2,  // (default up to v10) only after a request (case button 8 s / log port), then off after WIFI_REQUEST_MS idle
    WIFI_MODE_NEVER = 3,       // off (a request still turns it on temporarily)
};

extern settings_t settings;
extern volatile uint32_t settings_version;   // bumped on every change (net.c reconnects)

void settings_load(void);   // after cyw43_arch_init() (the TLV store is ready then)
void settings_save(void);   // store + bump settings_version (net.c picks the change up)
bool settings_ha_active(void);   // v12: Home Assistant on and a broker set
const char* settings_sound_name(int sound);
// Handle one log-port line ("wifi ...", "mqtt ...", "pin ...", "autooff ...", "sound ...", "buzzer ...", "logport ...", "net"). Returns false if it isn't one.
// Lock held. Never prints passwords.
bool settings_command(const char* line);
