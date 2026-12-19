#include "settings.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "btstack_tlv.h"
#include "buzzer.h"
#include "config.h"
#include "net.h"

#define SETTINGS_TAG   0x4243534Eu   // 'B' 'C' 'S' 'N'
#define SETTINGS_MAGIC 0xBC250008u
#define SETTINGS2_TAG   0x42435332u  // 'B' 'C' 'S' '2' - v12 part (from magic2 on)
#define SETTINGS2_MAGIC 0xBC25000Cu

settings_t settings;
// The first part (tag SETTINGS_TAG) must keep the v8-v11 size, or saved settings would no longer load.
// v11 added auto_off_min into the old padding; v12 settings go into the second part (tag SETTINGS2_TAG).
#define PART1_SIZE offsetof(settings_t, magic2)
#define PART2_SIZE (sizeof(settings_t) - PART1_SIZE)
_Static_assert(offsetof(settings_t, magic2) == 284, "settings part 1 changed - saved settings would no longer load");
_Static_assert(sizeof(settings_t) - offsetof(settings_t, magic2) == 32, "settings part 2 size changed - add fields in spare[]");
volatile uint32_t settings_version;

static bool tlv(const btstack_tlv_t** impl, void** ctx) {
    *impl = NULL;
    *ctx = NULL;
    btstack_tlv_get_instance(impl, ctx);
    return *impl != NULL;
}

void settings_load(void) {
    const btstack_tlv_t* impl;
    void* ctx;
    memset(&settings, 0, sizeof(settings));
    if (tlv(&impl, &ctx)) {
        settings_t s;
        memset(&s, 0, sizeof(s));
        if (impl->get_tag(ctx, SETTINGS_TAG, (uint8_t*)&s, PART1_SIZE) == (int)PART1_SIZE && s.magic == SETTINGS_MAGIC) {
            // v12 part: only if it is there (first start after v8-v11: defaults below)
            if (impl->get_tag(ctx, SETTINGS2_TAG, (uint8_t*)&s + PART1_SIZE, PART2_SIZE) != (int)PART2_SIZE ||
                s.magic2 != SETTINGS2_MAGIC)
                memset((uint8_t*)&s + PART1_SIZE, 0, PART2_SIZE);
            settings = s;
            // make sure every string is terminated, whatever is in flash
            settings.ssid[sizeof(settings.ssid) - 1] = 0;
            settings.pass[sizeof(settings.pass) - 1] = 0;
            settings.mqtt_host[sizeof(settings.mqtt_host) - 1] = 0;
            settings.mqtt_user[sizeof(settings.mqtt_user) - 1] = 0;
            settings.mqtt_pass[sizeof(settings.mqtt_pass) - 1] = 0;
            settings.pin[sizeof(settings.pin) - 1] = 0;
        }
    }
    // v11: default "only while the console is off" (was "only when turned on"); a mode saved earlier is kept
    if (settings.magic != SETTINGS_MAGIC) settings.wifi_mode = WIFI_MODE_WHILE_OFF;   // nothing saved yet
    if (settings.wifi_mode > WIFI_MODE_NEVER) settings.wifi_mode = WIFI_MODE_WHILE_OFF;
    if (settings.auto_off_min > AUTO_OFF_MAX_MIN) settings.auto_off_min = 0;
    // v12: one firmware with Home Assistant built in, off by default. Coming from v8-v11 (no v12 part yet), a saved
    // broker means Home Assistant was in use (bc250_power_ha.uf2): keep it on.
    if (settings.magic2 != SETTINGS2_MAGIC) settings.ha_on = settings.mqtt_host[0] ? 1 : 0;
    if (settings.ha_on > 1) settings.ha_on = 0;
    if (settings.sound > SOUND_MEDIUM) settings.sound = SOUND_LOUD;
    if (settings.buzzer_mode > BUZZER_MODE_ON) settings.buzzer_mode = BUZZER_MODE_AUTO;
    if (settings.port_idle_only > 1) settings.port_idle_only = 0;
    settings.magic = SETTINGS_MAGIC;
    settings.magic2 = SETTINGS2_MAGIC;
    if (!settings.mqtt_port) settings.mqtt_port = 1883;
    printf("bc250: settings: wifi %s (%s), home assistant %s, web pin %s, auto-off %s%u min, sounds %s%s\n",
           settings.ssid[0] ? "set" : "not set", net_mode_name(settings.wifi_mode),
           !settings.ha_on ? "off" : settings.mqtt_host[0] ? "on" : "on (no broker set)", settings.pin[0] ? "set" : "off",
           settings.auto_off_min ? "after " : "never - ", settings.auto_off_min, settings_sound_name(settings.sound),
           settings.buzzer_mode == BUZZER_MODE_ON ? " (buzzer: always used)" : "");
}

bool settings_ha_active(void) { return settings.ha_on && settings.mqtt_host[0]; }

const char* settings_sound_name(int sound) {
    return sound == SOUND_OFF ? "off" : sound == SOUND_QUIET ? "quiet" : sound == SOUND_MEDIUM ? "medium" : "loud";
}

void settings_save(void) {
    const btstack_tlv_t* impl;
    void* ctx;
    settings_version++;
    if (!tlv(&impl, &ctx)) {
        printf("bc250: settings: flash store not ready - not saved\n");
        return;
    }
    settings.magic = SETTINGS_MAGIC;
    settings.magic2 = SETTINGS2_MAGIC;
    impl->store_tag(ctx, SETTINGS_TAG, (const uint8_t*)&settings, PART1_SIZE);
    impl->store_tag(ctx, SETTINGS2_TAG, (const uint8_t*)&settings + PART1_SIZE, PART2_SIZE);   // v12
}

// Copy src (up to stop char or end) into dst of size n; returns pointer after the stop char (or NULL)
static const char* take(char* dst, size_t n, const char* src, char stop) {
    size_t i = 0;
    while (*src && *src != stop) {
        if (i + 1 < n) dst[i++] = *src;
        src++;
    }
    dst[i] = 0;
    return *src == stop ? src + 1 : NULL;
}

static bool starts(const char* line, const char* word) {
    size_t n = strlen(word);
    return strncmp(line, word, n) == 0 && (line[n] == 0 || line[n] == ' ');
}

bool settings_command(const char* line) {
    if (starts(line, "wifi")) {
        const char* a = line + 4;
        while (*a == ' ') a++;
        if (!*a) {
            printf("bc250: usage: wifi NETWORK|PASSWORD | wifi on | wifi always | wifi whileoff | wifi request | wifi off | wifi setup\n");
        } else if (strcmp(a, "on") == 0) {
            net_wifi_request();
        } else if (strcmp(a, "always") == 0 || strcmp(a, "whileoff") == 0 || strcmp(a, "request") == 0 ||
                   strcmp(a, "off") == 0) {
            settings.wifi_mode = a[0] == 'a' ? WIFI_MODE_ALWAYS : a[0] == 'w' ? WIFI_MODE_WHILE_OFF
                                 : a[0] == 'r' ? WIFI_MODE_ON_REQUEST : WIFI_MODE_NEVER;
            settings_save();
            printf("bc250: wifi: mode '%s'\n", net_mode_name(settings.wifi_mode));
        } else if (strcmp(a, "setup") == 0) {
            settings.ssid[0] = settings.pass[0] = 0;
            settings_save();
            net_wifi_request();
            printf("bc250: wifi: network forgotten - setup network BC250-setup starting\n");
        } else {
            const char* rest = take(settings.ssid, sizeof(settings.ssid), a, '|');
            if (rest) take(settings.pass, sizeof(settings.pass), rest, 0);
            else settings.pass[0] = 0;   // open network
            settings_save();
            net_wifi_request();          // connect now, whatever the mode
            printf("bc250: wifi: saved network '%s'%s - connecting\n", settings.ssid, settings.pass[0] ? " (with password)" : " (open)");
        }
        return true;
    }
    if (starts(line, "mqtt")) {
        const char* a = line + 4;
        while (*a == ' ') a++;
        if (!*a) {
            printf("bc250: usage: mqtt HOST[:PORT] [USER|PASSWORD]   or   mqtt on   or   mqtt off\n");
        } else if (strcmp(a, "off") == 0) {   // v12: keeps the broker settings
            settings.ha_on = 0;
            settings_save();
            printf("bc250: home assistant: off (broker settings kept: mqtt on)\n");
        } else if (strcmp(a, "on") == 0) {
            if (!settings.mqtt_host[0]) {
                printf("bc250: home assistant: no broker set - mqtt HOST[:PORT] [USER|PASSWORD]\n");
            } else {
                settings.ha_on = 1;
                settings_save();
                printf("bc250: home assistant: on (broker %s:%u)\n", settings.mqtt_host, settings.mqtt_port);
            }
        } else {
            char hostport[80];
            const char* rest = take(hostport, sizeof(hostport), a, ' ');
            char* colon = strrchr(hostport, ':');
            settings.mqtt_port = 1883;
            if (colon) {
                int p = atoi(colon + 1);
                if (p > 0 && p < 65536) settings.mqtt_port = (uint16_t)p;
                *colon = 0;
            }
            snprintf(settings.mqtt_host, sizeof(settings.mqtt_host), "%s", hostport);
            settings.mqtt_user[0] = settings.mqtt_pass[0] = 0;
            if (rest) {
                while (*rest == ' ') rest++;
                const char* pw = take(settings.mqtt_user, sizeof(settings.mqtt_user), rest, '|');
                if (pw) take(settings.mqtt_pass, sizeof(settings.mqtt_pass), pw, 0);
            }
            settings.ha_on = 1;   // v12: setting a broker turns Home Assistant on
            settings_save();
            printf("bc250: home assistant: on, broker %s:%u%s\n", settings.mqtt_host, settings.mqtt_port,
                   settings.mqtt_user[0] ? " (with login)" : "");
        }
        return true;
    }
    if (starts(line, "pin")) {
        const char* a = line + 3;
        while (*a == ' ') a++;
        if (!*a) {
            printf("bc250: usage: pin 1234   or   pin off\n");
        } else if (strcmp(a, "off") == 0) {
            settings.pin[0] = 0;
            settings_save();
            printf("bc250: web pin: off (anyone on your network can use the buttons)\n");
        } else {
            take(settings.pin, sizeof(settings.pin), a, ' ');
            settings_save();
            printf("bc250: web pin: set (the web page asks for it once)\n");
        }
        return true;
    }
    if (starts(line, "autooff")) {   // v11
        const char* a = line + 7;
        while (*a == ' ') a++;
        int m = strcmp(a, "off") == 0 ? 0 : atoi(a);
        if (!*a || (m == 0 && strcmp(a, "off") != 0 && strcmp(a, "0") != 0) || m < 0 || m > AUTO_OFF_MAX_MIN) {
            printf("bc250: usage: autooff MINUTES (1-%d)   or   autooff off   - now: %u min (0 = never)\n",
                   AUTO_OFF_MAX_MIN, settings.auto_off_min);
        } else {
            settings.auto_off_min = (uint16_t)m;
            settings_save();
            if (m) printf("bc250: auto-off: clean shutdown after %d min without use\n", m);
            else printf("bc250: auto-off: off\n");
        }
        return true;
    }
    if (starts(line, "sound")) {   // v12
        const char* a = line + 5;
        while (*a == ' ') a++;
        int v = strcmp(a, "loud") == 0 || strcmp(a, "normal") == 0 ? SOUND_LOUD   // "normal" = its name up to v12.3
                : strcmp(a, "medium") == 0 ? SOUND_MEDIUM : strcmp(a, "quiet") == 0 ? SOUND_QUIET
                : strcmp(a, "off") == 0 ? SOUND_OFF : -1;
        if (v < 0) {
            printf("bc250: usage: sound loud | sound medium | sound quiet | sound off   - now: %s\n", settings_sound_name(settings.sound));
        } else {
            settings.sound = (uint8_t)v;
            settings_save();
            printf("bc250: sounds: %s%s\n", settings_sound_name(v),
                   v != SOUND_OFF && !buzzer_usable() ? " (no buzzer found: buzzer on = use it anyway, buzzer = check again)" : "");
            if (v != SOUND_OFF) buzzer_play(SND_TEST);
        }
        return true;
    }
    if (starts(line, "buzzer")) {   // v12
        const char* a = line + 6;
        while (*a == ' ') a++;
        if (!*a || strcmp(a, "check") == 0) {
            buzzer_detect();
        } else if (strcmp(a, "on") == 0 || strcmp(a, "auto") == 0) {
            settings.buzzer_mode = a[0] == 'o' ? BUZZER_MODE_ON : BUZZER_MODE_AUTO;
            settings_save();
        } else {
            printf("bc250: usage: buzzer (check again) | buzzer on (always use it) | buzzer auto (only when found)\n");
            return true;
        }
        buzzer_print_status();
        return true;
    }
    if (strcmp(line, "beep") == 0) {   // v12: test sound
        if (!buzzer_usable()) buzzer_print_status();
        else if (settings.sound == SOUND_OFF) printf("bc250: sounds are off - sound loud / sound medium / sound quiet\n");
        buzzer_play(SND_TEST);
        return true;
    }
    if (starts(line, "logport")) {   // v12.1
        const char* a = line + 7;
        while (*a == ' ') a++;
        if (strcmp(a, "always") == 0 || strcmp(a, "idle") == 0) {
            settings.port_idle_only = a[0] == 'i';
            settings_save();   // usb_task() re-plugs if the current identity has to change
            printf("bc250: log port: %s\n", settings.port_idle_only ? "only while no controller is connected" : "always there");
        } else {
            printf("bc250: usage: logport always | logport idle (only while no controller is connected)   - now: %s\n",
                   settings.port_idle_only ? "idle" : "always");
        }
        return true;
    }
    if (strcmp(line, "net") == 0) {
        net_print_status();
        return true;
    }
    return false;
}
