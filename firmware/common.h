#pragma once
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/spi.h"
#include "hardware/pwm.h"
#include "pico/stdio_usb.h"
#define VERSION "GreyCat AYCEP 2.0"
#define LED_A 29
#define LED_B 1
#define BUTTON_A 19
#define BUTTON_B 20
#define BUTTON_MODE 21
#define BUZZER 25
// Optional SSD1306 OLED (TARGET only). GP26/GP27 are I2C1 SDA/SCL.
#define OLED_SDA 26
#define OLED_SCL 27
#define OLED_I2C i2c1
#define OLED_ADDR 0x3C
static inline void board_init(void)
{
    // Optional PSRAM shares the target XIP bus. Keep its separate CS inactive.
    gpio_init(0);
    gpio_put(0, 1);
    gpio_set_dir(0, GPIO_OUT);
    gpio_init(LED_A);
    gpio_set_dir(LED_A, GPIO_OUT);
    gpio_init(LED_B);
    gpio_set_dir(LED_B, GPIO_OUT);
    // Buttons connect to ground when pressed; the pull-up makes idle read HIGH.
    const uint buttons[] = {BUTTON_A, BUTTON_B, BUTTON_MODE};
    for (uint i = 0; i < 3; ++i)
    {
        gpio_init(buttons[i]);
        gpio_set_dir(buttons[i], GPIO_IN);
        gpio_pull_up(buttons[i]);
    }
    // Buzzer stays high impedance except while TARGET plays a sound
    // (audio/audio.c). BZ1 is a passive magnetic buzzer driven straight from GP25.
    // USB is the facilitator console. UART1 is the physical participant signal.
    stdio_init_all();
    // Console strings already use CRLF; raw bridge data bypasses stdio.
    stdio_set_translate_crlf(&stdio_usb, false);
    uart_init(uart1, 115200);
    gpio_set_function(4, GPIO_FUNC_UART);
    gpio_set_function(5, GPIO_FUNC_UART);
    uart_set_format(uart1, 8, 1, UART_PARITY_NONE);
    uart_set_hw_flow(uart1, false, false);
}
static inline void leds(bool a, bool b)
{
    // Reclaim the pins after a PWM effect when a mode needs steady levels.
    gpio_set_function(LED_A, GPIO_FUNC_SIO);
    gpio_set_function(LED_B, GPIO_FUNC_SIO);
    gpio_put(LED_A, a);
    gpio_put(LED_B, b);
}

static inline void led_brightness(uint pin, uint8_t level)
{
    if (level == 0 || level == 255)
    {
        gpio_set_function(pin, GPIO_FUNC_SIO);
        gpio_put(pin, level != 0);
        return;
    }
    if (gpio_get_function(pin) != GPIO_FUNC_PWM)
    {
        pwm_config config = pwm_get_default_config();
        pwm_config_set_wrap(&config, 255);
        pwm_config_set_clkdiv(&config, 64.0f); // About 9 kHz at the normal clock.
        pwm_init(pwm_gpio_to_slice_num(pin), &config, true);
        pwm_set_gpio_level(pin, level);
        gpio_set_function(pin, GPIO_FUNC_PWM);
    }
    else
        pwm_set_gpio_level(pin, level);
}
