/* Shared USB/UART bridge and read-only external SPI flash tools. */
#ifdef READER_TOOLS_TEST
#include "tests/reader_tools_fake.h"
#else
#include "common.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "pico/stdio_usb.h"
#include "tusb.h"
#endif
#include "reader_tools.h"
#include <stdio.h>
#include <string.h>

#define TARGET_FLASH_BYTES (16u * 1024u * 1024u)
#define FLASH_CS_PIN 17
#define FLASH_CLOCK_PIN 14
#define FLASH_MOSI_PIN 15
#define FLASH_MISO_PIN 12
_Static_assert(FLASH_CLOCK_PIN % 16 == 14 && FLASH_MOSI_PIN % 16 == 15 &&
               FLASH_MISO_PIN % 16 == 12, "External flash must use SPI1");

#define QUEUE_SIZE 2048u
#define QUEUE_MASK (QUEUE_SIZE - 1u)
typedef struct {
    uint8_t data[QUEUE_SIZE];
    volatile uint32_t head, tail;
} ByteQueue;
static ByteQueue rx_queue, tx_queue;
static ReaderState state;
static bool flash_interface_armed, uart_active;
static bool follow_usb_settings = true, usb_settings_seen;
static bool receiver_settings_supported = true;
static cdc_line_coding_t previous_usb_settings;
static uint32_t uart_baud_rate = 115200;
static uint8_t uart_data_bits = 8, uart_stop_bits = 1;
static char uart_parity_letter = 'N';
static volatile uint32_t uart_receive_errors, rx_overruns, tx_overruns;
static bool reading;
static uint32_t read_offset, read_length, read_done, read_crc;
static char read_line[88];
static uint read_line_count, read_line_sent, read_chunk_count;
static bool read_final;
static char command_line[128];
static uint command_length;
static bool command_overflow;
static int paired_ending;
static bool echo_enabled = true;
static bool console_connected;

bool reader_tools_echo_enabled(void) { return echo_enabled; }
void reader_tools_set_echo(bool enabled) { echo_enabled = enabled; }

static void reset_queues(void)
{
    rx_queue.head = rx_queue.tail = tx_queue.head = tx_queue.tail = 0;
}
static bool queue_put(ByteQueue *q, uint8_t byte)
{
    if (q->head - q->tail == QUEUE_SIZE)
        return false;
    q->data[q->head & QUEUE_MASK] = byte;
    __dmb();
    q->head++;
    return true;
}
static bool queue_get(ByteQueue *q, uint8_t *byte)
{
    if (q->head == q->tail)
        return false;
    __dmb();
    *byte = q->data[q->tail & QUEUE_MASK];
    __dmb();
    q->tail++;
    return true;
}
static void uart_interrupt(void)
{
    while (uart_is_readable(uart1))
    {
        uint32_t received = uart_get_hw(uart1)->dr;
        if (received & (UART_UARTDR_FE_BITS | UART_UARTDR_PE_BITS |
                        UART_UARTDR_BE_BITS | UART_UARTDR_OE_BITS))
        {
            uart_receive_errors++;
            uart_get_hw(uart1)->rsr = 0;
        }
        else if (!queue_put(&rx_queue, (uint8_t)received))
            rx_overruns++;
    }
    uint8_t byte;
    while (uart_is_writable(uart1) && queue_get(&tx_queue, &byte))
        uart_putc_raw(uart1, byte);
    uart_set_irq_enables(uart1, true, tx_queue.head != tx_queue.tail);
}
static void stop_uart(void)
{
    irq_set_enabled(UART1_IRQ, false);
    if (uart_active)
    {
        uart_set_irq_enables(uart1, false, false);
        uart_deinit(uart1);
    }
    uart_active = false;
    irq_clear(UART1_IRQ);
    reset_queues();
    gpio_init(4);
    gpio_init(5);
}
static void configure_uart(void)
{
    stop_uart();
    uart_init(uart1, uart_baud_rate);
    uart_set_format(uart1, uart_data_bits, uart_stop_bits,
                    uart_parity_letter == 'E' ? UART_PARITY_EVEN :
                    uart_parity_letter == 'O' ? UART_PARITY_ODD : UART_PARITY_NONE);
    uart_set_hw_flow(uart1, false, false);
    gpio_set_function(4, GPIO_FUNC_UART);
    gpio_set_function(5, GPIO_FUNC_UART);
#ifdef READER_TOOLS_LOOPBACK_TEST
    // Bench build only: exercise real UART FIFOs/IRQs without an external wire.
    uart_get_hw(uart1)->cr |= UART_UARTCR_LBE_BITS;
#endif
    uart_active = true;
    uart_set_irq_enables(uart1, true, false);
    irq_set_enabled(UART1_IRQ, true);
}
// USB FIFO operations and SDK USB background tasks share core 0. Short IRQ
// masking prevents re-entry into TinyUSB; core 1 never accesses USB or UART.
static int usb_read_byte(void)
{
    uint8_t byte;
    uint32_t saved = save_and_disable_interrupts();
    bool available = tud_cdc_available() && tud_cdc_read(&byte, 1) == 1;
    restore_interrupts(saved);
    return available ? byte : -1;
}
static bool usb_write(const void *data, uint count)
{
    uint32_t saved = save_and_disable_interrupts();
    bool ready = tud_cdc_write_available() >= count;
    if (ready)
    {
        tud_cdc_write(data, count);
        tud_cdc_write_flush();
    }
    restore_interrupts(saved);
    return ready;
}
static void follow_putty_uart_settings(void)
{
    if (!follow_usb_settings)
        return;
    cdc_line_coding_t settings;
    uint32_t saved = save_and_disable_interrupts();
    tud_cdc_get_line_coding(&settings);
    restore_interrupts(saved);
    if (usb_settings_seen && settings.bit_rate == previous_usb_settings.bit_rate &&
        settings.data_bits == previous_usb_settings.data_bits &&
        settings.parity == previous_usb_settings.parity &&
        settings.stop_bits == previous_usb_settings.stop_bits)
        return;
    previous_usb_settings = settings;
    usb_settings_seen = true;
    receiver_settings_supported = settings.bit_rate >= 300 && settings.bit_rate <= 1000000 &&
        settings.data_bits >= 5 && settings.data_bits <= 8 && settings.parity <= 2 &&
        (settings.stop_bits == 0 || settings.stop_bits == 2);
    if (!receiver_settings_supported)
    {
        stop_uart(); // Never send data using a silently substituted format.
        return;      // Report through STATUS/OLED, never in the raw byte stream.
    }
    uart_baud_rate = settings.bit_rate;
    uart_data_bits = settings.data_bits;
    uart_stop_bits = settings.stop_bits == 2 ? 2 : 1;
    uart_parity_letter = settings.parity == 1 ? 'O' : settings.parity == 2 ? 'E' : 'N';
    configure_uart();
}

// CS is active LOW. A short delay gives the external wiring time to settle.
static void select_flash_chip(bool on)
{
    gpio_put(FLASH_CS_PIN, !on);
    busy_wait_us_32(2);
}
static void arm_flash_interface(void)
{
    // Call only after explicit ARM. Before ARM all harness pins are inputs.
    gpio_put(FLASH_CS_PIN, 1);
    gpio_set_dir(FLASH_CS_PIN, GPIO_OUT);
    spi_init(spi1, 100000);
    spi_set_format(spi1, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(FLASH_CLOCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(FLASH_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_set_function(FLASH_MISO_PIN, GPIO_FUNC_SPI);
    flash_interface_armed = true;
}
// Release all four harness signals before the target MCU is allowed to run.
static void release_flash_interface(void)
{
    if (flash_interface_armed)
    {
        gpio_put(FLASH_CS_PIN, 1);
        spi_deinit(spi1);
    }
    const uint pins[] = {FLASH_CS_PIN, FLASH_CLOCK_PIN, FLASH_MOSI_PIN, FLASH_MISO_PIN};
    for (uint i = 0; i < 4; i++)
    {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_disable_pulls(pins[i]);
    }
    flash_interface_armed = false;
}
// 0x9F returns manufacturer, memory type and capacity; expected EF 40 18.
static void read_jedec_id(uint8_t data[3])
{
    uint8_t byte = 0x9f;
    select_flash_chip(true);
    spi_write_blocking(spi1, &byte, 1);
    spi_read_blocking(spi1, 0, data, 3);
    select_flash_chip(false);
}
static bool target_flash_matches_expected_id(void)
{
    uint8_t data[3];
    read_jedec_id(data);
    return data[0] == 0xef && data[1] == 0x40 && data[2] == 0x18;
}
// Standard reflected CRC32, matching Python zlib.crc32 on the host.
static uint32_t update_crc32(uint32_t crc, uint8_t data)
{
    crc ^= data;
    for (uint i = 0; i < 8; i++)
        crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
    return crc;
}
// Accept decimal or 0x-prefixed hexadecimal; reject overflow and trailing text.
static bool parse_unsigned_integer(const char *text, uint32_t *value)
{
    if (!text || !*text)
        return false;
    uint32_t count = 0, base = 10;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
    {
        base = 16;
        text += 2;
        if (!*text)
            return false;
    }
    while (*text)
    {
        char byte = *text++;
        uint32_t digit;
        if (byte >= '0' && byte <= '9')
            digit = byte - '0';
        else if (byte >= 'a' && byte <= 'f')
            digit = byte - 'a' + 10;
        else if (byte >= 'A' && byte <= 'F')
            digit = byte - 'A' + 10;
        else
            return false;
        if (digit >= base || count > (UINT32_MAX - digit) / base)
            return false;
        count = count * base + digit;
    }
    *value = count;
    return true;
}

static bool handle_command(char *command_line)
{
    char *context = NULL;
    char *command_name = strtok_r(command_line, " ", &context);
    if (!command_name)
        return false;
    if (!strcmp(command_name, "reader"))
        printf("OK READER\r\n");
    else if (!strcmp(command_name, "EXIT"))
        return true;
    else if (!strcmp(command_name, "ECHO"))
    {
        char *value = strtok_r(NULL, " ", &context);
        if (!value || (strcmp(value, "ON") && strcmp(value, "OFF")) ||
            strtok_r(NULL, " ", &context))
            printf("ERR use ECHO ON or ECHO OFF\r\n");
        else
        {
            echo_enabled = !strcmp(value, "ON");
            printf("OK ECHO %s\r\n", echo_enabled ? "ON" : "OFF");
        }
    }
    else if (!strcmp(command_name, "HELP"))
        printf("\r\n=== GreyCat Reader Help ===\r\n"
               "\r\nUART ADAPTER\r\n"
               "  BRIDGE           Forward USB <-> UART: GP4 TX / GP5 RX\r\n"
               "                   Ctrl-] or MODE leaves the bridge.\r\n"
               "  AUTO             Follow terminal baud and framing settings\r\n"
               "  UART <baud>      Set manual baud at 8N1 (300-1000000)\r\n"
               "  ERRORS           Show UART receive errors and queue drops\r\n"
               "\r\nEXTERNAL FLASH - READ ONLY\r\n"
               "  ARM              Enable the external SPI flash interface\r\n"
               "  ID               Read the flash identification\r\n"
               "  READ <off> <len>  Read bytes; use decimal or 0x hexadecimal\r\n"
               "  RELEASE          Return flash signals to inputs\r\n"
               "                   Hold the other target in RESET while armed.\r\n"
               "                   Check 3.3V wiring and shared ground first.\r\n"
               "                   No write or erase commands are provided.\r\n"
               "\r\nCONSOLE\r\n"
               "  STATUS           Show UART settings and flash armed state\r\n"
               "  HELP             Show this help\r\n"
               "  ECHO ON|OFF      Show/hide typed commands (default ON)\r\n"
               "  EXIT             Leave the reader session\r\n"
               "\r\nOn the combined badge, EXIT or MODE returns to the badge console.\r\n"
               "Use uppercase commands and press Enter.\r\n");
    else if (!strcmp(command_name, "STATUS"))
        printf("READER 1.1 SPI1 100000 MODE0 CS%u CLK%u MOSI%u MISO%u ARMED=%u UART1 TX4 RX5 %lu "
               "%u%c%u AUTO=%u SUPPORTED=%u RXERR=%lu RXDROP=%lu TXDROP=%lu\r\n",
               FLASH_CS_PIN, FLASH_CLOCK_PIN, FLASH_MOSI_PIN, FLASH_MISO_PIN,
               flash_interface_armed, (unsigned long)uart_baud_rate, uart_data_bits,
               uart_parity_letter, uart_stop_bits, follow_usb_settings,
               receiver_settings_supported, (unsigned long)uart_receive_errors,
               (unsigned long)rx_overruns, (unsigned long)tx_overruns);
    else if (!strcmp(command_name, "AUTO"))
    {
        follow_usb_settings = true;
        usb_settings_seen = false;
        printf("OK AUTO; PuTTY settings control the UART receiver\r\n");
    }
    else if (!strcmp(command_name, "ERRORS"))
    {
        printf("UART receive errors: %lu; RX overruns: %lu; TX overruns: %lu\r\n",
               (unsigned long)uart_receive_errors, (unsigned long)rx_overruns,
               (unsigned long)tx_overruns);
    }
    else if (!strcmp(command_name, "UART"))
    {
        char *baud_text = strtok_r(NULL, " ", &context);
        uint32_t requested_baud;
        if (!parse_unsigned_integer(baud_text, &requested_baud) || strtok_r(NULL, " ", &context) ||
            requested_baud < 300 || requested_baud > 1000000)
        {
            printf("ERR UART baud must be between 300 and 1000000\r\n");
            return false;
        }
        follow_usb_settings = false;
        receiver_settings_supported = true;
        uart_data_bits = 8;
        uart_stop_bits = 1;
        uart_parity_letter = 'N';
        uart_baud_rate = requested_baud;
        printf("OK UART %lu 8N1\r\n", (unsigned long)uart_baud_rate);
    }
    else if (!strcmp(command_name, "ARM"))
    {
        arm_flash_interface();
        printf("OK ARMED\r\n");
    }
    else if (!strcmp(command_name, "RELEASE"))
    {
        release_flash_interface();
        printf("OK RELEASED\r\n");
    }
    else if (!strcmp(command_name, "BRIDGE"))
    {
        reader_tools_enter(READER_BRIDGE);
        printf("OK BRIDGE; Ctrl-] or MODE exits\r\n");
        stdio_flush();
    }
    else if (!strcmp(command_name, "ID"))
    {
        if (!flash_interface_armed)
        {
            printf("ERR ARM first\r\n");
            return false;
        }
        uint8_t data[3];
        read_jedec_id(data);
        printf("ID %02X%02X%02X\r\n", data[0], data[1], data[2]);
    }
    else if (!strcmp(command_name, "READ"))
    {
        char *offset_text = strtok_r(NULL, " ", &context),
             *length_text = strtok_r(NULL, " ", &context);
        uint32_t offset, length;
        if (!parse_unsigned_integer(offset_text, &offset) ||
            !parse_unsigned_integer(length_text, &length) || strtok_r(NULL, " ", &context) ||
            !length || offset >= TARGET_FLASH_BYTES || length > TARGET_FLASH_BYTES - offset)
        {
            printf("ERR range; use decimal or 0x hex, within 16MiB\r\n");
            return false;
        }
        if (!flash_interface_armed || !target_flash_matches_expected_id())
        {
            printf("ERR need ARM and W25Q128JV ID EF4018; check power/reset/wiring\r\n");
            return false;
        }
        read_offset = offset;
        read_length = length;
        read_done = 0;
        read_crc = 0xffffffff;
        reading = true;
        read_line_count = read_line_sent = 0;
        leds(true, false);
        printf("BEGIN %08lX %lu\r\n", (unsigned long)offset, (unsigned long)length);
        stdio_flush();
    }
    else
        printf("ERR unknown; HELP\r\n");
    return false;
}

static void poll_read(void)
{
    uint32_t saved = save_and_disable_interrupts();
    uint space = tud_cdc_write_available();
    restore_interrupts(saved);
    if (!space)
        return;
    if (!read_line_count)
    {
        read_line_sent = 0;
        read_final = read_done == read_length;
        if (read_final)
        {
            read_chunk_count = 0;
            read_line_count = (uint)snprintf(read_line, sizeof read_line,
                "END %08lX\r\n", (unsigned long)(read_crc ^ 0xffffffff));
        }
        else
        {
            uint32_t address = read_offset + read_done;
            uint count = read_length - read_done;
            if (count > 32)
                count = 32;
            uint8_t data[32], command[] = {3, address >> 16, address >> 8, address};
            select_flash_chip(true);
            spi_write_blocking(spi1, command, sizeof command);
            spi_read_blocking(spi1, 0, data, count);
            select_flash_chip(false);
            int n = snprintf(read_line, sizeof read_line, "@%08lX ", (unsigned long)address);
            for (uint i = 0; i < count; ++i)
            {
                n += snprintf(read_line + n, sizeof read_line - (size_t)n, "%02X", data[i]);
                read_crc = update_crc32(read_crc, data[i]);
            }
            read_line[n++] = '\r';
            read_line[n++] = '\n';
            read_line_count = (uint)n;
            read_chunk_count = count;
        }
    }
    // A hex row is longer than the default 64-byte USB TX FIFO. Stream it
    // across polls instead of waiting for an impossible whole-row reservation.
    uint count = read_line_count - read_line_sent;
    if (count > space)
        count = space;
    if (usb_write(read_line + read_line_sent, count))
        read_line_sent += count;
    if (read_line_sent == read_line_count)
    {
        read_done += read_chunk_count;
        read_line_count = 0;
        if (read_final)
        {
            reading = false;
            leds(false, true);
            printf("> ");
        }
    }
}

void reader_tools_init(void)
{
    state = READER_OFF;
    release_flash_interface();
    irq_set_exclusive_handler(UART1_IRQ, uart_interrupt);
    irq_set_enabled(UART1_IRQ, false);
}

bool reader_tools_boot_bridge(void)
{
    for (uint i = 0; i <= 25; ++i)
    {
        if (gpio_get(BUTTON_A) || gpio_get(BUTTON_B) || gpio_get(BUTTON_MODE))
            return false;
        if (i < 25)
            sleep_ms(1);
    }
    return true;
}

void reader_tools_enter(ReaderState next)
{
    bool fresh = state == READER_OFF;
    if (fresh)
    {
        // UART1 may currently belong to the badge application.
        uart_active = true;
        follow_usb_settings = true;
        uart_baud_rate = 115200;
        uart_data_bits = 8;
        uart_stop_bits = 1;
        uart_parity_letter = 'N';
        receiver_settings_supported = true;
        uart_receive_errors = rx_overruns = tx_overruns = 0;
    }
    stop_uart();
    release_flash_interface();
    reading = false;
    read_line_count = read_line_sent = 0;
    command_length = 0;
    command_overflow = false;
    paired_ending = 0;
    state = next;
    console_connected = stdio_usb_connected();
    usb_settings_seen = false;
    leds(false, false);
    if (next == READER_BRIDGE)
    {
        if (follow_usb_settings)
            follow_putty_uart_settings();
        else if (receiver_settings_supported)
            configure_uart();
    }
}

void reader_tools_command_ending(int byte)
{
    if (state != READER_OFF)
        paired_ending = byte == '\r' ? '\n' : '\r';
}

void reader_tools_leave(void)
{
    bool interrupted = reading;
    bool partial_line = read_line_count && read_line_sent;
    reading = false;
    release_flash_interface();
    stop_uart();
    state = READER_OFF;
    command_length = 0;
    command_overflow = false;
    leds(false, false);
    if (interrupted && stdio_usb_connected())
    {
        if (partial_line)
            printf("\r\n");
        printf("ERR cancelled\r\n");
    }
}

ReaderStatus reader_tools_status(void)
{
    return (ReaderStatus){
        .state = state, .armed = flash_interface_armed, .reading = reading,
        .supported = receiver_settings_supported, .automatic = follow_usb_settings,
        .baud = uart_baud_rate, .data_bits = uart_data_bits,
        .stop_bits = uart_stop_bits, .parity = uart_parity_letter,
        .receive_errors = uart_receive_errors, .rx_overruns = rx_overruns,
        .tx_overruns = tx_overruns,
        .progress = read_length ? (uint8_t)((uint64_t)read_done * 100 / read_length) : 0
    };
}

bool reader_tools_poll(void)
{
    if (state == READER_OFF)
        return false;
    if (!stdio_usb_connected())
    {
        console_connected = false;
        echo_enabled = true;
        paired_ending = 0;
        reading = false;
        release_flash_interface();
        uint32_t saved = save_and_disable_interrupts();
        reset_queues();
        restore_interrupts(saved);
        command_length = 0;
        command_overflow = false;
        return false;
    }
    if (!console_connected)
    {
        console_connected = true;
        if (state == READER_COMMAND)
            printf("> ");
    }
    if (reading)
    {
        poll_read();
        return false;
    }
    if (state == READER_BRIDGE)
        follow_putty_uart_settings();
    for (uint budget = 0; budget < 256; ++budget)
    {
        // Let USB bulk backpressure hold host data when UART is slower.
        if (state == READER_BRIDGE && receiver_settings_supported &&
            tx_queue.head - tx_queue.tail == QUEUE_SIZE)
            break;
        int byte = usb_read_byte();
        if (byte < 0)
            break;
        if (paired_ending)
        {
            int expected = paired_ending;
            paired_ending = 0;
            if (byte == expected)
                continue;
        }
        if (state == READER_BRIDGE)
        {
            if (byte == 0x1d)
            {
                reader_tools_enter(READER_COMMAND);
                return true;
            }
            if (!receiver_settings_supported || !queue_put(&tx_queue, (uint8_t)byte))
                tx_overruns++;
            else
            {
                uint32_t saved = save_and_disable_interrupts();
                // PL011 TX IRQ needs an initial FIFO fill before its first
                // threshold transition. Also kick after an empty queue refills.
                uart_interrupt();
                restore_interrupts(saved);
            }
        }
        else if (byte == 0x1d)
        {
            if (echo_enabled && command_length)
                printf("\r\n");
            command_length = 0;
            command_overflow = false;
        }
        else if (byte == '\r' || byte == '\n')
        {
            if (echo_enabled)
                printf("\r\n");
            bool exit = false;
            if (command_overflow)
                printf("ERR line too long\r\n");
            else if (command_length)
            {
                command_line[command_length] = 0;
                exit = handle_command(command_line);
            }
            reader_tools_command_ending(byte);
            command_length = 0;
            command_overflow = false;
            if (exit)
                return true;
            if (state == READER_COMMAND && !reading)
                printf("> ");
            // CRLF after BRIDGE is a line ending, not a target command byte.
            if (state != READER_COMMAND || reading)
                break;
        }
        else if (byte == 8 || byte == 127)
        {
            if (command_length)
            {
                command_length--;
                if (echo_enabled)
                    printf("\b \b");
            }
        }
        else if (byte >= 32 && byte < 127)
        {
            if (command_length < sizeof command_line - 1)
            {
                command_line[command_length++] = (char)byte;
                if (echo_enabled)
                    printf("%c", byte);
            }
            else
                command_overflow = true;
        }
    }
    if (state == READER_BRIDGE && receiver_settings_supported)
    {
        uint8_t bytes[64];
        uint count = 0;
        uint32_t saved = save_and_disable_interrupts();
        uint available = tud_cdc_write_available();
        if (available > sizeof bytes)
            available = sizeof bytes;
        while (count < available && queue_get(&rx_queue, &bytes[count]))
            count++;
        if (count)
        {
            tud_cdc_write(bytes, count);
            tud_cdc_write_flush();
        }
        restore_interrupts(saved);
    }
    return false;
}
