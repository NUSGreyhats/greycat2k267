#pragma once

/*
 * Optional SSD1306 128x64 OLED on I2C1 (SDA GP26, SCL GP27, address 0x3C).
 *
 * Like the MicroPython demo, a worker on core 1 resends the whole picture to
 * the panel continuously, which also repairs any glitch on the marginal bus
 * within one frame. Core 0 only draws into a RAM framebuffer and publishes it
 * with oled_request_frame(); it never waits for I2C.
 *
 * All applications work without a display: a missing panel
 * only makes oled_present() false, and core 1 re-checks every 2 s, so a
 * display plugged in later starts working without a reset.
 *
 * Drawing uses a logical canvas: 64x128 in portrait (the default, as in the
 * MicroPython demo) or 128x64 in landscape.
 */
#include <stdbool.h>
#include <stdint.h>

// Start the core 1 worker. Returns immediately; the panel is found in the background.
bool oled_init(void);

bool oled_present(void);
// Startup-only bounded wait; true when the first probe finds a panel.
bool oled_wait_for_initial_probe(uint32_t timeout_ms);

// Publish the current framebuffer; core 1 sends it from its next frame on.
void oled_request_frame(void);

// Facilitator diagnostic (USB "oled" command): counters, SDA/SCL idle levels
// and every I2C1 address 0x08-0x77 that acknowledges. Waits for core 1 to run
// the scan, normally a few milliseconds, at most 3 s.
void oled_print_diagnostics(void);

// Facilitator bench tool (USB "oled <hz>"): change the I2C speed, 10 kHz to
// 1 MHz, and reset the diagnostic counters. Not saved across resets.
void oled_set_bus_speed(uint32_t hz);

void oled_set_portrait(bool portrait);
bool oled_is_portrait(void);
int oled_width(void);
int oled_height(void);

void oled_clear(void);
void oled_pixel(int x, int y, bool on);
void oled_fill_rect(int x, int y, int width, int height, bool on);
void oled_rect(int x, int y, int width, int height, bool on);
void oled_hline(int x, int y, int width, bool on);
void oled_line(int x0, int y0, int x1, int y1, bool on);

// 8x8 font, set pixels only (like MicroPython framebuf.text).
void oled_text(const char *text, int x, int y);
// The same font at 2x: 16x16 per character (main.py draw_large_text).
void oled_text_large(const char *text, int x, int y);
