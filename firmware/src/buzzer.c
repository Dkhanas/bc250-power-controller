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
// vol = % of the volume setting's duty (0 or left out = 100): lets a sound fade in and out instead of clicking.
typedef struct {
    uint16_t hz, ms;
    uint8_t vol;
} step_t;

// Power on (v12.0.2): a soft two-note rising chime - fades in, steps up a fifth (D7 -> A7, both near the piezo's
// loud range), then rings out over ~0.3 s. Fades are done with the pulse width (narrower = quieter).
static const step_t s_power_on[] = {
    {2349, 8, 25},  {2349, 8, 55},  {2349, 70, 100}, {2349, 10, 60},
    {3520, 8, 70},  {3520, 110, 100},
    {3520, 40, 80}, {3520, 40, 62}, {3520, 40, 46}, {3520, 40, 32}, {3520, 40, 20}, {3520, 40, 10}, {3520, 30, 4},
};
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
static uint8_t duty;              // % for the sound playing (at vol 100)
static uint16_t wrap = 1000;      // PWM counter top of the tone playing
static uint32_t step_end;

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// v12.0.2: phase-correct PWM. Channel A (GP18) pulses around the start of each period. With BUZZER_PIN_B, channel B
// (GP19, same slice) is inverted and pulses around the middle: a piezo wired between GP18 and GP19 then sees
// +3.3 V and -3.3 V in turn (6.6 V peak to peak, about twice as loud) instead of 0 / 3.3 V. With the piezo's
// other leg on GND, GP19 just toggles with nothing on it.
#if BUZZER_PIN_B >= 0 && !BUZZER_ACTIVE_LOW
#define BRIDGE 1
#else
#define BRIDGE 0
#endif

static void set_levels(uint32_t pct) {   // pulse width, % of the period on each pin (0 = quiet)
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN);
    uint16_t a = (uint16_t)((uint32_t)wrap * pct / 100u);
    pwm_set_chan_level(slice, pwm_gpio_to_channel(BUZZER_PIN), a);   // 0 = inactive level
#if BRIDGE
    // inverted: high while counter >= level. Quiet: level above the top -> never high.
    pwm_set_chan_level(slice, pwm_gpio_to_channel(BUZZER_PIN_B), pct ? (uint16_t)(wrap - a) : (uint16_t)(wrap + 1));
#endif
}

static void tone(uint32_t hz, uint32_t pct) {
    if (!hz || !pct) {
        set_levels(0);
        return;
    }
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN);
    uint32_t sys = clock_get_hz(clk_sys);
    // phase-correct: one period = counting up to the top and back down = 2 x top
    uint32_t div = (sys / (2u * hz) + 65533u) / 65534u;   // smallest whole divider that fits the 16-bit counter
    if (div < 1) div = 1;
    if (div > 255) div = 255;
    uint32_t top = sys / (div * 2u * hz);
    if (top > 65534u) top = 65534u;   // leaves room for "top + 1" (B quiet)
    if (top < 2) top = 2;
    wrap = (uint16_t)(top - 1);   // the counter runs 0..wrap..0: period = 2 x (wrap + 1)
    pwm_set_clkdiv(slice, (float)div);
    pwm_set_wrap(slice, wrap);
    set_levels(pct);
}

static void pwm_setup(void) {
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_phase_correct(&cfg, true);
    pwm_config_set_wrap(&cfg, wrap);
    pwm_config_set_output_polarity(&cfg, BUZZER_ACTIVE_LOW, !BUZZER_ACTIVE_LOW);   // B is only used in BRIDGE
    pwm_init(slice, &cfg, false);
    set_levels(0);
    pwm_set_enabled(slice, true);
    // louder edges into the piezo's capacitance (default is 4 mA, slow slew)
    gpio_disable_pulls(BUZZER_PIN);
    gpio_set_drive_strength(BUZZER_PIN, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_slew_rate(BUZZER_PIN, GPIO_SLEW_RATE_FAST);
    gpio_set_function(BUZZER_PIN, GPIO_FUNC_PWM);
#if BRIDGE
    gpio_disable_pulls(BUZZER_PIN_B);
    gpio_set_drive_strength(BUZZER_PIN_B, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_slew_rate(BUZZER_PIN_B, GPIO_SLEW_RATE_FAST);
    gpio_set_function(BUZZER_PIN_B, GPIO_FUNC_PWM);
#endif
}

static uint32_t step_pct(const step_t* st) { return (uint32_t)duty * (st->vol ? st->vol : 100u) / 100u; }

// ------------------------------------------------------------------ is one connected?
// Pull the pin low (discharges a piezo), then let go with only the internal pull-up (~50-80 kOhm) and time how long
// it takes to read high. Bare pin: a few pF, high within ~1 us. Piezo (10-100 nF): 0.5-8 ms. A buzzer driven through
// an NPN transistor (GP18 -> resistor -> base) never reaches "high" (the base holds it at ~0.7 V): also "found".
static uint32_t measure_rise_us(void) {
#if BRIDGE
    gpio_init(BUZZER_PIN_B);   // the piezo's other leg (if it's on GP19) held at 0 V, like GND
    gpio_put(BUZZER_PIN_B, 0);
    gpio_set_dir(BUZZER_PIN_B, GPIO_OUT);
#endif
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
    tone(seq[0].hz, step_pct(&seq[0]));
    step_end = now_ms() + seq[0].ms;
}

void buzzer_play(sound_t s) { buzzer_play_at(s, settings.sound); }

void buzzer_task(uint32_t t) {
    if (!seq || (int32_t)(t - step_end) < 0) return;
    if (++seq_i >= seq_n) {
        seq = NULL;
        tone(0, 0);
        return;
    }
    tone(seq[seq_i].hz, step_pct(&seq[seq_i]));
    step_end = t + seq[seq_i].ms;
}

void buzzer_print_status(void) {
    printf("bc250: buzzer: %s on GP%d%s, sounds %s\n", found ? "found" : "not found", BUZZER_PIN,
           settings.buzzer_mode == BUZZER_MODE_ON ? " (always used: buzzer auto = only when found)"
           : found                                ? ""
                                                  : " (buzzer = check again, buzzer on = use it anyway)",
           !buzzer_usable() ? "disabled" : settings_sound_name(settings.sound));
}
