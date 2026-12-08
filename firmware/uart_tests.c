/*
 * UART waveform exercises. Edit this array to change the lesson.
 *
 * The facilitator captures GP4 with the AD3 for the shared demonstration.
 * Participants select receiver settings in PuTTY to recover the messages.
 * No baud hint or debug banner is added to the transmitted signal.
 */
#include "common.h"
#include "uart_tests.h"

#define REPEAT_INTERVAL_US 2000000u

static const UartTest uart_tests[] = {
    {"Single-byte waveform", 9600, 8, 'N', 1, "A"},
    {"Seven-bit ASCII with even parity", 38400, 7, 'E', 1, "MEOW\r\n"},
    {"Recover the UART message", 115200, 8, 'O', 2, "Now_I_Know_My_UART\r\n"},
};

static unsigned int current_test_index = 0;
static uint64_t next_transmission_us = 0;

unsigned int uart_test_count(void)
{
    return sizeof(uart_tests) / sizeof(uart_tests[0]);
}

unsigned int uart_test_current_index(void)
{
    return current_test_index;
}

const UartTest *uart_test_current(void)
{
    return &uart_tests[current_test_index];
}

void uart_test_select(unsigned int index)
{
    current_test_index = index % uart_test_count();

    // Finish any old byte before changing the hardware baud divider.
    uart_tx_wait_blocking(uart1);
    uart_set_baudrate(uart1, uart_test_current()->baud_rate);
    const UartTest *test = uart_test_current();
    uart_parity_t parity = UART_PARITY_NONE;
    if (test->parity == 'E')
    {
        parity = UART_PARITY_EVEN;
    }
    else if (test->parity == 'O')
    {
        parity = UART_PARITY_ODD;
    }
    uart_set_format(uart1, test->data_bits, test->stop_bits, parity);
    next_transmission_us = time_us_64() + 500000;
}

void uart_test_transmit(void)
{
    const char *message = uart_test_current()->message;

    // Raw output preserves the single-byte test and CR/LF exactly.
    uart_write_blocking(uart1, (const uint8_t *)message, strlen(message));
    next_transmission_us = time_us_64() + REPEAT_INTERVAL_US;
}

void uart_test_update(uint64_t now_us)
{
    // Long idle gaps make repeated triggering and re-capture easier.
    if (now_us >= next_transmission_us)
    {
        uart_test_transmit();
    }
}
