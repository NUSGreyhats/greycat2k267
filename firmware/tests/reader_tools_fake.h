// Host-only hardware model. Included only with READER_TOOLS_TEST.
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
typedef unsigned uint;
typedef int uart_parity_t;
enum { UART_PARITY_NONE, UART_PARITY_EVEN, UART_PARITY_ODD };
enum { GPIO_IN, GPIO_OUT, GPIO_FUNC_SPI, GPIO_FUNC_UART };
#define UART1_IRQ 1
#define UART_UARTDR_FE_BITS (1u << 8)
#define UART_UARTDR_PE_BITS (1u << 9)
#define UART_UARTDR_BE_BITS (1u << 10)
#define UART_UARTDR_OE_BITS (1u << 11)
#define SPI_CPOL_0 0
#define SPI_CPHA_0 0
#define SPI_MSB_FIRST 0
#define BUTTON_A 19
#define BUTTON_B 20
#define BUTTON_MODE 21
#define VERSION "test"
#define uart1 1
#define spi1 1
#define __dmb() ((void)0)
typedef struct { uint32_t bit_rate; uint8_t stop_bits, parity, data_bits; } cdc_line_coding_t;
static cdc_line_coding_t fake_coding = {115200, 0, 0, 8};
static bool connected = true, pending_rx, writable = true, irq_on, spi_on;
static bool pins[32];
static int pin_mode[32];
static uint64_t ticks, release_at;
static unsigned spi_reads;
static uint32_t spi_address;
static bool jedec_command, good_id = true;
static struct { uint32_t dr, rsr; } fake_uart;
static unsigned char usb_input[8192], usb_output[65536], uart_output[8192];
static size_t usb_input_len, usb_input_pos, usb_output_len, uart_output_len;
static uint usb_capacity = 256;
static uint32_t applied_baud;
static uint applied_bits, applied_stops;
static uart_parity_t applied_parity;
static void feed_usb(const void *data, size_t n)
{
    assert(n <= sizeof usb_input);
    memcpy(usb_input, data, n);
    usb_input_len = n;
    usb_input_pos = 0;
}
static void clear_output(void) { usb_output_len = 0; usb_output[0] = 0; }
static int fake_printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int n = vsnprintf((char *)usb_output + usb_output_len,
                      sizeof usb_output - usb_output_len, format, args);
    va_end(args);
    assert(n >= 0 && (size_t)n < sizeof usb_output - usb_output_len);
    usb_output_len += (size_t)n;
    return n;
}
#define printf fake_printf
static uint32_t save_and_disable_interrupts(void) { return 0; }
static void restore_interrupts(uint32_t v) { (void)v; }
static void irq_set_enabled(uint irq, bool on) { (void)irq; irq_on = on; }
static void irq_clear(uint irq) { (void)irq; }
static void irq_set_exclusive_handler(uint irq, void (*handler)(void)) { (void)irq; (void)handler; }
static bool uart_is_readable(int u) { (void)u; bool p = pending_rx; pending_rx = false; return p; }
static bool uart_is_writable(int u) { (void)u; return writable; }
#define uart_get_hw(u) (&fake_uart)
static void uart_putc_raw(int u, uint8_t b) { (void)u; uart_output[uart_output_len++] = b; }
static void uart_set_irq_enables(int u, bool rx, bool tx) { (void)u; (void)rx; (void)tx; }
static void uart_deinit(int u) { (void)u; pending_rx = false; }
static void uart_init(int u, uint32_t baud) { (void)u; applied_baud = baud; }
static void uart_set_format(int u, uint bits, uint stops, uart_parity_t parity)
{ (void)u; applied_bits = bits; applied_stops = stops; applied_parity = parity; }
static void uart_set_hw_flow(int u, bool a, bool b) { (void)u; (void)a; (void)b; }
static void gpio_init(uint p) { pin_mode[p] = GPIO_IN; }
static void gpio_set_function(uint p, int f) { pin_mode[p] = f; }
static void gpio_set_dir(uint p, int d) { pin_mode[p] = d; }
static void gpio_put(uint p, bool v) { pins[p] = v; }
static void gpio_disable_pulls(uint p) { (void)p; }
static bool gpio_get(uint p)
{ return release_at && ticks >= release_at && p == BUTTON_A ? true : pins[p]; }
static void sleep_ms(uint ms) { ticks += ms * 1000; }
static void busy_wait_us_32(uint us) { ticks += us; }
static bool stdio_usb_connected(void) { return connected; }
static void stdio_flush(void) {}
static void leds(bool a, bool b) { (void)a; (void)b; }
static void tud_cdc_get_line_coding(cdc_line_coding_t *v) { *v = fake_coding; }
static uint tud_cdc_available(void) { return (uint)(usb_input_len - usb_input_pos); }
static uint tud_cdc_read(void *out, uint n)
{
    uint available = tud_cdc_available();
    if (n > available) n = available;
    memcpy(out, usb_input + usb_input_pos, n);
    usb_input_pos += n;
    return n;
}
static uint tud_cdc_write_available(void) { return usb_capacity; }
static uint tud_cdc_write(const void *data, uint n)
{
    assert(usb_output_len + n < sizeof usb_output);
    memcpy(usb_output + usb_output_len, data, n);
    usb_output_len += n;
    usb_output[usb_output_len] = 0;
    return n;
}
static void tud_cdc_write_flush(void) {}
static void spi_init(int s, uint baud) { (void)s; (void)baud; spi_on = true; }
static void spi_deinit(int s) { (void)s; spi_on = false; }
static void spi_set_format(int s, uint a, int b, int c, int d)
{ (void)s; (void)a; (void)b; (void)c; (void)d; }
static void spi_write_blocking(int s, const uint8_t *data, size_t n)
{
    (void)s;
    jedec_command = data[0] == 0x9f;
    if (n == 4 && data[0] == 3)
    {
        spi_address = (uint32_t)data[1] << 16 | (uint32_t)data[2] << 8 | data[3];
        spi_reads++;
    }
}
static void spi_read_blocking(int s, uint8_t fill, uint8_t *out, size_t n)
{
    (void)s; (void)fill;
    const uint8_t id[] = {0xef, 0x40, 0x18};
    for (size_t i = 0; i < n; ++i)
        out[i] = jedec_command ? (good_id ? id[i % 3] : 0) : (uint8_t)(spi_address + i);
}
