// Network settings, kept in the Pico's flash (BTstack TLV store, own tag), set from the log port.
// Nothing secret lives in the source code or the repo.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t magic;
    char ssid[33];
    char pass[64];
    // was Home Assistant (MQTT broker, user, password): not used, cleared when the Pico starts. Kept so the
    // stored layout stays the same.
    char unused_host[64];
    uint16_t unused_port;
    char unused_user[32];
    char unused_pass[64];
    char pin[16];         // empty = web actions need no PIN
    uint8_t wifi_mode;    // WIFI_MODE_* : when Wi-Fi may run
    uint16_t auto_off_min;   // clean shutdown after this many minutes without use, 0 = never.
                             // Sits in what was padding (same size), so older settings load as 0.
    // ---- everything from here on is stored under a second flash tag, so the part above keeps its old
    // layout (older firmware still reads it) and nothing saved before is lost. 0 = default for every field.
    uint32_t magic2;
    uint8_t unused2;         // was: Home Assistant on
    uint8_t sound;           // SOUND_* : button sounds (only with a buzzer)
    uint8_t buzzer_mode;     // BUZZER_MODE_* : use the buzzer only when found / always
    uint8_t unused1;         // was: log port only while no controller is connected
    uint8_t spare[24];       // room for later settings (keeps the stored size the same)
} settings_t;

// Stored in flash: don't renumber. Loud was called "Normal" before; medium came later, hence 3.
enum { SOUND_LOUD = 0, SOUND_QUIET = 1, SOUND_OFF = 2, SOUND_MEDIUM = 3 };
enum {
    BUZZER_MODE_AUTO = 0,    // found at start-up (or by "Check again") -> used; not found -> sounds disabled
    BUZZER_MODE_ON = 1,      // "I have one connected": used even when not found (e.g. a buzzer with a driver)
};

enum {
    // stored in flash: 0 and 2 were older modes, they load as WIFI_MODE_WHILE_OFF
    WIFI_MODE_WHILE_OFF = 1,   // only while the console is off (never during play) - the default
    WIFI_MODE_NEVER = 3,       // off (a request still turns it on temporarily)
};

extern settings_t settings;
extern volatile uint32_t settings_version;   // bumped on every change (net.c reconnects)

void settings_load(void);   // after cyw43_arch_init() (the TLV store is ready then)
void settings_save(void);   // store + bump settings_version (net.c picks the change up)
const char* settings_sound_name(int sound);
// Handle one log-port line ("wifi ...", "pin ...", "autooff ...", "sound ...", "buzzer ...", "net"). Returns false if it isn't one.
// Lock held. Never prints passwords.
bool settings_command(const char* line);
