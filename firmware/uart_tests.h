#pragma once

#include <stdint.h>

// Each exercise fixes its transmitter settings. The participant must select
// matching receiver settings; changing the receiver must not change this table.
typedef struct
{
    const char *name;
    uint32_t baud_rate;
    uint8_t data_bits;
    char parity;
    uint8_t stop_bits;
    const char *message;
} UartTest;

unsigned int uart_test_count(void);
unsigned int uart_test_current_index(void);
const UartTest *uart_test_current(void);
void uart_test_select(unsigned int index);
void uart_test_transmit(void);
void uart_test_update(uint64_t now_us);
