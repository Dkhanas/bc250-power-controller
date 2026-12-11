#include "buzzer.h"

#include <stdio.h>

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "settings.h"

// ------------------------------------------------------------------ sounds
// One step = a tone (Hz, 0 = silence) for some ms. A piezo is loudest near its resonance (~2.5-4 kHz) and weak
// below ~1 kHz, so even the "low" sounds stay above that.
typedef struct {
    uint16_t hz, ms;
} step_t;

static const step_t s_power_on[] = {{2000, 45}, {2700, 45}, {3400, 70}};
static const step_t s_shutdown[] = {{3400, 45}, {2700, 45}, {2000, 70}};
static const step_t s_ignored[] = {{1200, 120}};
static const step_t s_pair_open[] = {{3000, 80}, {0, 80}, {3000, 80}};
static const step_t s_paired[] = {{2300, 90}, {0, 25}, {2900, 90}, {0, 25}, {3600, 180}};
static const step_t s_pair_timeout[] = {{1400, 280}};
static const step_t s_force_tick[] = {{3000, 15}};
static const step_t s_force_off[] = {{1200, 600}};
static const step_t s_wifi_on[] = {{3800, 70}, {0, 70}, {3800, 70}};
static const step_t s_wifi_off[] = {{3800, 70}, {0, 70}, {2400, 110}};
static const step_t s_auto_off[] = {{3000, 120}, {0, 120}, {3000, 120}, {0, 120}, {3000, 120}};

#define SEQ(a) {a, sizeof(a) / sizeof(a[0])}
static const struct {
    const step_t* s;
    uint8_t n;
} sounds[SND_COUNT] = {
    [SND_POWER_ON] = SEQ(s_power_on),     [SND_SHUTDOWN] = SEQ(s_shutdown),
    [SND_IGNORED] = SEQ(s_ignored),       [SND_PAIR_OPEN] = SEQ(s_pair_open),
    [SND_PAIRED] = SEQ(s_paired),         [SND_PAIR_TIMEOUT] = SEQ(s_pair_timeout),
    [SND_FORCE_TICK] = SEQ(s_force_tick), [SND_FORCE_OFF] = SEQ(s_force_off),
    [SND_WIFI_ON] = SEQ(s_wifi_on),       [SND_WIFI_OFF] = SEQ(s_wifi_off),
    [SND_AUTO_OFF_WARN] = SEQ(s_auto_off),
    [SND_TEST] = SEQ(s_paired),
};

// ------------------------------------------------------------------ state
static bool found;
static uint32_t rise_us;          // last check: how long the pin took to read high (0 = at once)
static const step_t* seq;         // playing (NULL = quiet)
static uint8_t seq_n, seq_i;
static uint8_t duty;              // % for the sound playing
static uint32_t step_end;

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static void tone(uint32_t hz) {
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN), ch = pwm_gpio_to_channel(BUZZER_PIN);
    if (!hz) {
        pwm_set_chan_level(slice, ch, 0);   // inactive level (low, or high with BUZZER_ACTIVE_LOW)
        return;
    }
    uint32_t sys = clock_get_hz(clk_sys);
    uint32_t div = (sys / hz + 65535u) / 65536u;   // smallest whole divider that fits the 16-bit counter
    if (div < 1) div = 1;
    if (div > 255) div = 255;
    uint32_t top = sys / (div * hz);
    if (top > 65536u) top = 65536u;
    if (top < 2) top = 2;
    pwm_set_clkdiv(slice, (float)div);
    pwm_set_wrap(slice, (uint16_t)(top - 1));
    pwm_set_chan_level(slice, ch, (uint16_t)(top * duty / 100u));
}

static void pwm_setup(void) {
    gpio_disable_pulls(BUZZER_PIN);
    gpio_set_function(BUZZER_PIN, GPIO_FUNC_PWM);
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_output_polarity(&cfg, BUZZER_ACTIVE_LOW, BUZZER_ACTIVE_LOW);
    pwm_init(slice, &cfg, true);
    pwm_set_chan_level(slice, pwm_gpio_to_channel(BUZZER_PIN), 0);
}

// ------------------------------------------------------------------ is one connected?
// Pull the pin low (discharges a piezo), then let go with only the internal pull-up (~50-80 kOhm) and time how long
// it takes to read high. Bare pin: a few pF, high within ~1 us. Piezo (10-100 nF): 0.5-8 ms. A buzzer driven through
// an NPN transistor (GP18 -> resistor -> base) never reaches "high" (the base holds it at ~0.7 V): also "found".
static uint32_t measure_rise_us(void) {
    gpio_init(BUZZER_PIN);   // plain GPIO (leaves PWM), input/output buffers on
    gpio_disable_pulls(BUZZER_PIN);
    gpio_put(BUZZER_PIN, 0);
    gpio_set_dir(BUZZER_PIN, GPIO_OUT);
    sleep_ms(3);
    // interrupts off only for the short part that decides (nothing may stretch it); the rest is for the log
    uint32_t irq = save_and_disable_interrupts();
    gpio_set_dir(BUZZER_PIN, GPIO_IN);
    gpio_pull_up(BUZZER_PIN);
    uint32_t t0 = time_us_32();
    while (!gpio_get(BUZZER_PIN) && time_us_32() - t0 < 2 * BUZZER_DETECT_US) {
    }
    restore_interrupts(irq);
    while (!gpio_get(BUZZER_PIN) && time_us_32() - t0 < BUZZER_DETECT_MAX_US) {
    }
    uint32_t dt = time_us_32() - t0;
    gpio_disable_pulls(BUZZER_PIN);
    gpio_put(BUZZER_PIN, 0);
    gpio_set_dir(BUZZER_PIN, GPIO_OUT);   // discharge again before PWM takes over
    sleep_ms(1);
    return dt;
}

bool buzzer_detect(void) {
    seq = NULL;
    // three tries, the middle value: one disturbed measurement doesn't decide
    uint32_t m[3];
    for (int i = 0; i < 3; i++) m[i] = measure_rise_us();
    for (int i = 0; i < 2; i++)
        for (int j = i + 1; j < 3; j++)
            if (m[j] < m[i]) {
                uint32_t x = m[i];
                m[i] = m[j];
                m[j] = x;
            }
    rise_us = m[1];
    found = rise_us >= BUZZER_DETECT_US;
    pwm_setup();
    if (found)
        printf("bc250: buzzer: found on GP%d (the pin took %s%lu us to read high)\n", BUZZER_PIN,
               rise_us >= BUZZER_DETECT_MAX_US ? "more than " : "", (unsigned long)rise_us);
    else
        printf("bc250: buzzer: none found on GP%d - sounds disabled%s\n", BUZZER_PIN,
               settings.buzzer_mode == BUZZER_MODE_ON ? " (but set to 'always use it')" : "");
    return found;
}

void buzzer_init(void) { buzzer_detect(); }
bool buzzer_found(void) { return found; }
bool buzzer_usable(void) { return found || settings.buzzer_mode == BUZZER_MODE_ON; }

void buzzer_play_at(sound_t s, int sound) {
    if (s >= SND_COUNT || sound == SOUND_OFF || !buzzer_usable()) return;
    duty = sound == SOUND_QUIET ? BUZZER_DUTY_QUIET : BUZZER_DUTY_NORMAL;
    seq = sounds[s].s;
    seq_n = sounds[s].n;
    seq_i = 0;
    tone(seq[0].hz);
    step_end = now_ms() + seq[0].ms;
}

void buzzer_play(sound_t s) { buzzer_play_at(s, settings.sound); }

void buzzer_task(uint32_t t) {
    if (!seq || (int32_t)(t - step_end) < 0) return;
    if (++seq_i >= seq_n) {
        seq = NULL;
        tone(0);
        return;
    }
    tone(seq[seq_i].hz);
    step_end = t + seq[seq_i].ms;
}

void buzzer_print_status(void) {
    printf("bc250: buzzer: %s on GP%d%s, sounds %s\n", found ? "found" : "not found", BUZZER_PIN,
           settings.buzzer_mode == BUZZER_MODE_ON ? " (always used: buzzer auto = only when found)"
           : found                                ? ""
                                                  : " (buzzer = check again, buzzer on = use it anyway)",
           !buzzer_usable() ? "disabled" : settings_sound_name(settings.sound));
}
