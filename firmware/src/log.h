// Event log (v5): everything printed (printf / Bluepad32 logi) goes to a 16 KB RAM ring that survives
// a Pico self-restart, and to UART0 as before. While no controller is connected the Pico also shows
// up on the BC-250 as a USB serial port ("BC-250 Power Controller log", /dev/ttyACM0): opening it
// prints the whole ring, then streams new lines. Single-letter commands can be typed into it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void log_init(bool keep_old);              // keep_old: after a self-restart, keep what was logged before
void log_set_status_fn(void (*fn)(void));  // called for the "s" command (prints a status line)
void log_task(void);                       // main loop, async_context lock held: feeds the USB serial port
// v11: copy of the log, oldest line first (for the web page). Returns the length; max should be LOG_SIZE.
uint32_t log_snapshot(char* out, uint32_t max);

// v11: important lines (problems, restarts, power on/off, updates) are also kept in flash, so they survive a power cut.
uint32_t log_kept(char* out, uint32_t max);   // copy, oldest first
void log_keep_clear(void);
void log_keep_task(uint32_t now_ms);          // main loop: writes to flash when needed (rate-limited)
void log_keep_flush(void);                    // write now (before a self-restart)
