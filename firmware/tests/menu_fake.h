#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned uint;
#define LED_A 29
#define LED_B 1
static bool portrait = true, levels[32];
static uint8_t brightness[32];
static uint64_t fake_now;
static char row_labels[12][24];
static uint row_count;
static uint lit_pixels;
static uint64_t time_us_64(void) { return ++fake_now; }
static void gpio_put(uint pin, bool on) { levels[pin] = on; brightness[pin] = on ? 255 : 0; }
static void leds(bool right, bool left) { gpio_put(LED_A, right); gpio_put(LED_B, left); }
static void led_brightness(uint pin, uint8_t level) { brightness[pin] = level; levels[pin] = level != 0; }
static int oled_width(void) { return portrait ? 64 : 128; }
static int oled_height(void) { return portrait ? 128 : 64; }
static bool oled_is_portrait(void) { return portrait; }
static void oled_set_portrait(bool value) { portrait = value; }
static void oled_text(const char *text, int x, int y)
{
    assert(x >= 0 && x + (int)strlen(text) * 8 <= oled_width());
    assert(y >= 0 && y + 8 <= oled_height());
    if (x == 10)
    {
        assert(row_count < 12 && strlen(text) < sizeof row_labels[0]);
        strcpy(row_labels[row_count++], text);
    }
}
static void oled_hline(int x, int y, int width, bool on)
{ (void)x; (void)y; (void)width; (void)on; }
static void oled_pixel(int x, int y, bool on)
{
    assert(x >= (oled_width() - 64) / 2 && x < (oled_width() + 64) / 2);
    assert(y >= (oled_height() - 64) / 2 && y < (oled_height() + 64) / 2);
    if (on)
        ++lit_pixels;
}
static void oled_fill_rect(int x, int y, int width, int height, bool on)
{ (void)x; (void)y; (void)width; (void)height; (void)on; }
