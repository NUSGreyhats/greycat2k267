#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { READER_OFF, READER_COMMAND, READER_BRIDGE } ReaderState;
typedef struct {
    ReaderState state;
    bool armed, reading, supported, automatic;
    uint32_t baud, receive_errors, rx_overruns, tx_overruns;
    uint8_t data_bits, stop_bits, progress;
    char parity;
} ReaderStatus;

void reader_tools_init(void);
bool reader_tools_boot_bridge(void);
void reader_tools_enter(ReaderState state);
// Consume a paired LF/CR after a command, including on entry from the badge.
void reader_tools_command_ending(int byte);
void reader_tools_leave(void);
ReaderStatus reader_tools_status(void);
bool reader_tools_echo_enabled(void);
void reader_tools_set_echo(bool enabled);
// Owns USB input while active. Returns true on Ctrl+] / EXIT.
bool reader_tools_poll(void);
