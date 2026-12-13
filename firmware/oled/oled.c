/*
 * SSD1306 driver for the optional GreyCat OLED. See oled.h for the contract.
 *
 * Works like the MicroPython demo (firmware-micropython/main.py): a worker on
 * core 1 sends the whole picture to the panel over and over, as oled_worker()
 * did with oled.show(). Core 0 only draws into a RAM framebuffer and publishes
 * finished frames, so the main loop never waits for I2C at all.
 *
 * Why continuous: on the bench the panel's picture vanished shortly after a
 * one-off update. The PCB has no I2C pull-up resistors (only the RP2350's
 * internal ones), and on that marginal bus a corrupted transfer can leave the
 * panel blank or garbled. Resending everything continuously repairs it within
 * one frame, which is what MicroPython's endless show() loop did.
 *
 * Framebuffer layout matches the panel's horizontal addressing mode and
 * MicroPython's MONO_VLSB: byte = page * 128 + column, bit = row % 8.
 */
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "hardware/i2c.h"
#include "pico/multicore.h"
#include "pico/flash.h"
#include "pico/sync.h"
#include "font8x8.h"
#include "oled.h"

#define PANEL_WIDTH 128
#define PANEL_HEIGHT 64
#define PANEL_PAGES (PANEL_HEIGHT / 8)
#define FRAME_BYTES (PANEL_PAGES * PANEL_WIDTH)
#define DEFAULT_I2C_HZ 300000u     // the speed the MicroPython demo ran at
#define RETRY_INTERVAL_MS 2000u    // re-check a missing panel every 2 s
#define PROBE_ATTEMPTS 20u         // tries per reconnect, 1 ms apart
#define FAILURES_BEFORE_MISSING 5u // consecutive failed frames

// Allow twice the nominal time (9 clocks per byte) plus 1 ms of margin.
// 64-bit maths: a full frame (1025 bytes) would overflow 32 bits.
#define TRANSFER_TIMEOUT_US(bytes) ((uint)((uint64_t)(bytes) * 9u * 1000000u / i2c_hz * 2u + 1000u))

// Core 0 draws here.
static uint8_t framebuffer[FRAME_BYTES];
// Last published frame, shared between the cores under frame_lock.
static uint8_t published_frame[FRAME_BYTES];
static critical_section_t frame_lock;
// Core 1's private copy: control byte 0x40 followed by the frame.
static uint8_t transmit_buffer[1 + FRAME_BYTES];

static bool portrait = true;

// Written by core 1, read by core 0.
static volatile bool panel_present = false;
static volatile bool initial_probe_complete = false;
static volatile uint32_t connect_attempts, connect_successes, frames_sent, frame_failures;
static volatile int last_error;
// Requests from core 0, carried out by core 1 so only core 1 touches I2C.
static volatile uint32_t requested_hz = 0;
static volatile bool scan_requested = false, scan_done = false;
static volatile bool scan_sda_high, scan_scl_high;
static volatile uint8_t scan_found[16];
static volatile uint scan_count;

static uint i2c_hz = DEFAULT_I2C_HZ; // used by core 1 only

// The command list from firmware-micropython/ssd1306.py init_display().
static const uint8_t init_commands[] = {
    0xAE,       // display off
    0x20, 0x00, // horizontal addressing
    0x40,       // start line 0
    0xA1,       // column 127 mapped to SEG0
    0xA8, 63,   // multiplex ratio: 64 rows
    0xC8,       // scan COM[N] to COM0
    0xD3, 0x00, // display offset 0
    0xDA, 0x12, // COM pin configuration for 128x64
    0xD5, 0x80, // clock divide
    0xD9, 0xF1, // pre-charge (internal VCC)
    0xDB, 0x30, // VCOM deselect 0.83 x VCC
    0x81, 0xFF, // contrast maximum
    0xA4,       // output follows RAM
    0xA6,       // not inverted
    0xAD, 0x30, // internal IREF (ignored by panels without it)
    0x8D, 0x14, // charge pump on
    0xAF,       // display on
};

// ---------------------------------------------------------------- core 1 ---

static bool write_bytes(const uint8_t *data, size_t length)
{
    int written = i2c_write_timeout_us(OLED_I2C, OLED_ADDR, data, length, false,
                                       TRANSFER_TIMEOUT_US(length));
    if (written != (int)length)
        last_error = written;
    return written == (int)length;
}

// One command per transfer with control byte 0x80, exactly like ssd1306.py
// write_cmd(). An absent panel NACKs its address in a few tens of microseconds.
static bool write_command(uint8_t command)
{
    const uint8_t data[] = {0x80, command};
    return write_bytes(data, sizeof data);
}

static void start_bus(void)
{
    i2c_init(OLED_I2C, i2c_hz);
    gpio_set_function(OLED_SDA, GPIO_FUNC_I2C);
    gpio_set_function(OLED_SCL, GPIO_FUNC_I2C);
    // No pull-up resistors on the PCB; the internal ones keep idle lines high.
    gpio_pull_up(OLED_SDA);
    gpio_pull_up(OLED_SCL);
}

// Only if a panel unplugged mid-byte is holding SDA low: clock SCL until it
// lets go, then restart the controller. A healthy bus is left alone.
static void free_stuck_bus(void)
{
    if (gpio_get(OLED_SDA))
        return;
    i2c_deinit(OLED_I2C);
    gpio_init(OLED_SCL);
    gpio_pull_up(OLED_SCL);
    gpio_put(OLED_SCL, 0);
    for (uint i = 0; i < 9 && !gpio_get(OLED_SDA); i++)
    {
        gpio_set_dir(OLED_SCL, GPIO_OUT); // pull low
        busy_wait_us_32(5);
        gpio_set_dir(OLED_SCL, GPIO_IN); // release to the pull-up
        busy_wait_us_32(5);
    }
    start_bus();
}

static bool send_init(void)
{
    for (uint i = 0; i < sizeof init_commands; i++)
        if (!write_command(init_commands[i]))
            return false;
    return true;
}

static bool connect_panel(void)
{
    free_stuck_bus();
    for (uint attempt = 0; attempt < PROBE_ATTEMPTS; attempt++)
    {
        connect_attempts++;
        if (write_command(0xE3) && send_init()) // 0xE3 = NOP
        {
            connect_successes++;
            return true;
        }
        busy_wait_ms(1);
    }
    return false;
}

// ssd1306.py show(): full-screen window, then the whole buffer in one transfer.
static bool send_frame(void)
{
    static const uint8_t window[] = {0x21, 0, PANEL_WIDTH - 1, 0x22, 0, PANEL_PAGES - 1};
    for (uint i = 0; i < sizeof window; i++)
        if (!write_command(window[i]))
            return false;
    critical_section_enter_blocking(&frame_lock);
    memcpy(transmit_buffer + 1, published_frame, FRAME_BYTES);
    critical_section_exit(&frame_lock);
    transmit_buffer[0] = 0x40; // control byte: display data follows
    return write_bytes(transmit_buffer, sizeof transmit_buffer);
}

static void run_scan(void)
{
    free_stuck_bus();
    scan_sda_high = gpio_get(OLED_SDA);
    scan_scl_high = gpio_get(OLED_SCL);
    uint count = 0;
    for (uint8_t address = 0x08; address < 0x78; address++)
    {
        const uint8_t zero[] = {0x00};
        if (i2c_write_timeout_us(OLED_I2C, address, zero, 1, false, TRANSFER_TIMEOUT_US(1)) == 1 &&
            count < sizeof scan_found)
            scan_found[count++] = address;
    }
    scan_count = count;
    scan_done = true;
}

static void oled_worker(void)
{
    flash_safe_execute_core_init();
    start_bus();
    uint failures = 0;
    while (true)
    {
        if (requested_hz)
        {
            i2c_hz = requested_hz;
            requested_hz = 0;
            i2c_set_baudrate(OLED_I2C, i2c_hz);
        }
        if (scan_requested)
        {
            scan_requested = false;
            run_scan();
        }
        if (!panel_present)
        {
            bool connected = connect_panel();
            if (connected)
            {
                panel_present = true;
                failures = 0;
            }
            initial_probe_complete = true;
            if (!connected)
            {
                busy_wait_ms(RETRY_INTERVAL_MS);
            }
            continue;
        }
        if (send_frame())
        {
            frames_sent++;
            failures = 0;
            continue;
        }
        frame_failures++;
        // A one-off failure is simply repaired by the next frame. Several in a
        // row mean the panel is gone or confused: reconnect and re-initialise.
        if (++failures >= FAILURES_BEFORE_MISSING)
            panel_present = false;
    }
}

// ---------------------------------------------------------------- core 0 ---

bool oled_init(void)
{
    critical_section_init(&frame_lock);
    multicore_launch_core1(oled_worker);
    return true;
}

bool oled_present(void)
{
    return panel_present;
}

bool oled_wait_for_initial_probe(uint32_t timeout_ms)
{
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!initial_probe_complete && !panel_present && !time_reached(deadline))
        sleep_ms(1);
    return panel_present;
}

void oled_request_frame(void)
{
    critical_section_enter_blocking(&frame_lock);
    memcpy(published_frame, framebuffer, FRAME_BYTES);
    critical_section_exit(&frame_lock);
}

void oled_set_bus_speed(uint32_t hz)
{
    if (hz < 10000 || hz > 1000000)
        return;
    connect_attempts = connect_successes = frames_sent = frame_failures = 0;
    last_error = 0;
    requested_hz = hz;
}

void oled_print_diagnostics(void)
{
    printf("OLED %s; connects %lu/%lu, frames sent %lu, failed %lu, last error %d\r\n",
           panel_present ? "present" : "not found", (unsigned long)connect_successes,
           (unsigned long)connect_attempts, (unsigned long)frames_sent,
           (unsigned long)frame_failures, last_error);
    // Core 1 runs the scan between frames; a missing panel can delay it by
    // up to the 2 s retry interval.
    scan_done = false;
    scan_requested = true;
    absolute_time_t deadline = make_timeout_time_ms(3000);
    while (!scan_done && !time_reached(deadline))
        tight_loop_contents();
    if (!scan_done)
    {
        printf("I2C scan: no answer from the OLED worker\r\n");
        return;
    }
    printf("I2C1 SDA GP%u=%s SCL GP%u=%s; expected address 0x%02X\r\nI2C scan:", OLED_SDA,
           scan_sda_high ? "high" : "LOW", OLED_SCL, scan_scl_high ? "high" : "LOW", OLED_ADDR);
    for (uint i = 0; i < scan_count; i++)
        printf(" 0x%02X", scan_found[i]);
    printf(scan_count ? "\r\n" : " no devices answered\r\n");
}

void oled_set_portrait(bool enable)
{
    portrait = enable;
}

bool oled_is_portrait(void)
{
    return portrait;
}

int oled_width(void)
{
    return portrait ? PANEL_HEIGHT : PANEL_WIDTH;
}

int oled_height(void)
{
    return portrait ? PANEL_WIDTH : PANEL_HEIGHT;
}

void oled_clear(void)
{
    memset(framebuffer, 0, sizeof framebuffer);
}

// Portrait maps logical (x, y) to panel (y, 63 - x), as main.py's
// copy_portrait_to_oled() did, but without a second buffer.
void oled_pixel(int x, int y, bool on)
{
    if (x < 0 || y < 0 || x >= oled_width() || y >= oled_height())
        return;
    int column = portrait ? y : x;
    int row = portrait ? PANEL_HEIGHT - 1 - x : y;
    uint8_t *byte = &framebuffer[(row / 8) * PANEL_WIDTH + column];
    uint8_t mask = (uint8_t)(1u << (row % 8));
    if (on)
        *byte |= mask;
    else
        *byte &= (uint8_t)~mask;
}

void oled_fill_rect(int x, int y, int width, int height, bool on)
{
    for (int row = y; row < y + height; row++)
        for (int column = x; column < x + width; column++)
            oled_pixel(column, row, on);
}

void oled_rect(int x, int y, int width, int height, bool on)
{
    oled_hline(x, y, width, on);
    oled_hline(x, y + height - 1, width, on);
    oled_fill_rect(x, y, 1, height, on);
    oled_fill_rect(x + width - 1, y, 1, height, on);
}

void oled_hline(int x, int y, int width, bool on)
{
    oled_fill_rect(x, y, width, 1, on);
}

// Bresenham line, inclusive of both end points.
void oled_line(int x0, int y0, int x1, int y1, bool on)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    while (true)
    {
        oled_pixel(x0, y0, on);
        if (x0 == x1 && y0 == y1)
            break;
        int doubled = 2 * error;
        if (doubled >= dy)
        {
            error += dy;
            x0 += sx;
        }
        if (doubled <= dx)
        {
            error += dx;
            y0 += sy;
        }
    }
}

static const uint8_t *glyph_for(char character)
{
    uint code = (uint8_t)character;
    if (code < FONT8X8_FIRST || code > FONT8X8_LAST)
        code = FONT8X8_LAST;
    return &font8x8[(code - FONT8X8_FIRST) * 8];
}

static void draw_text(const char *text, int x, int y, int scale)
{
    for (; *text; text++, x += 8 * scale)
    {
        const uint8_t *glyph = glyph_for(*text);
        for (int column = 0; column < 8; column++)
            for (int row = 0; row < 8; row++)
                if (glyph[column] & (1u << row))
                    oled_fill_rect(x + column * scale, y + row * scale, scale, scale, true);
    }
}

void oled_text(const char *text, int x, int y)
{
    draw_text(text, x, y, 1);
}

void oled_text_large(const char *text, int x, int y)
{
    draw_text(text, x, y, 2);
}
