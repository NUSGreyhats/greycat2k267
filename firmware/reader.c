/*
 * READER application: a USB-to-UART bridge and read-only external flash reader.
 *
 * Commands are received over USB. SPI pins remain inputs until ARM is issued.
 * The SPI reader uses opcode 0x03, 24-bit addresses and 32-byte chunks.
 * No erase/program commands are exposed to participants.
 *
 * Known bench limitation: ARM does not yet recover a target flash left in
 * continuous-read mode by its MCU. Confirm the reset/power/mode procedure
 * before claiming that a successful build proves a successful extraction.
 */
#include "common.h"
#include "hardware/sync.h"
#include "tusb.h"
#define TARGET_FLASH_BYTES (16u * 1024u * 1024u)
#define FLASH_CS_PIN 17
#define FLASH_CLOCK_PIN 14
#define FLASH_MOSI_PIN 15
#define FLASH_MISO_PIN 12
// RP2350 datasheet Table 3: all three hardware SPI signals must use SPI1.
// GP16 is SPI0 RX, so it cannot receive data clocked by our SPI1 peripheral.
// CS is driven as an ordinary GPIO and does not need a hardware SPI CS pin.
_Static_assert(FLASH_CLOCK_PIN % 16 == 10 || FLASH_CLOCK_PIN % 16 == 14,
               "Flash clock must use an SPI1 SCK pin");
_Static_assert(FLASH_MOSI_PIN % 16 == 11 || FLASH_MOSI_PIN % 16 == 15,
               "Flash MOSI must use an SPI1 TX pin");
_Static_assert(FLASH_MISO_PIN % 16 == 8 || FLASH_MISO_PIN % 16 == 12,
               "Flash MISO must use an SPI1 RX pin, not SPI0 RX");
// Fresh readers start in bridge mode. Ctrl+] opens facilitator commands.
static bool uart_bridge_active = true, flash_interface_armed = false;
static uint32_t uart_baud_rate = 115200;
static uint8_t uart_data_bits = 8;
static uint8_t uart_stop_bits = 1;
static char uart_parity_letter = 'N';
static bool follow_usb_settings = true;
static bool usb_settings_seen = false;
static bool receiver_settings_supported = true;
static cdc_line_coding_t previous_usb_settings;
static uint32_t uart_receive_errors = 0;

static void follow_putty_uart_settings(void)
{
    if (!follow_usb_settings)
        return;

    // USB CDC carries PuTTY's settings in SET_LINE_CODING requests.
    // Copy them atomically, then configure UART outside the USB interrupt.
    cdc_line_coding_t settings;
    uint32_t interrupt_state = save_and_disable_interrupts();
    tud_cdc_get_line_coding(&settings);
    restore_interrupts(interrupt_state);
    if (usb_settings_seen && settings.bit_rate == previous_usb_settings.bit_rate &&
        settings.data_bits == previous_usb_settings.data_bits &&
        settings.parity == previous_usb_settings.parity &&
        settings.stop_bits == previous_usb_settings.stop_bits)
        return;
    previous_usb_settings = settings;
    usb_settings_seen = true;

    // USB stop bits: 0=1, 1=1.5, 2=2. USB parity: 0=N, 1=O, 2=E, 3=M, 4=S.
    receiver_settings_supported = settings.bit_rate >= 300 && settings.bit_rate <= 1000000 &&
                                  settings.data_bits >= 5 && settings.data_bits <= 8 &&
                                  settings.parity <= 2 && settings.stop_bits != 1 &&
                                  settings.stop_bits <= 2;
    if (!receiver_settings_supported)
    {
        printf("\r\nUnsupported setup: use 5-8 data bits, N/E/O parity, 1 or 2 stop bits, "
               "300-1000000 baud.\r\n");
        return;
    }
    uart_parity_t parity = UART_PARITY_NONE;
    if (settings.parity == 1)
        parity = UART_PARITY_ODD;
    if (settings.parity == 2)
        parity = UART_PARITY_EVEN;
    uint stop_bits = settings.stop_bits == 2 ? 2 : 1;
    uart_tx_wait_blocking(uart1);
    uart_set_baudrate(uart1, settings.bit_rate);
    uart_set_format(uart1, settings.data_bits, stop_bits, parity);
    uart_baud_rate = settings.bit_rate;
    uart_data_bits = settings.data_bits;
    uart_stop_bits = stop_bits;
    uart_parity_letter = settings.parity == 1 ? 'O' : settings.parity == 2 ? 'E' : 'N';
    // Clear old-configuration bytes; the target repeats its transmission.
    while (uart_is_readable(uart1))
        (void)uart_get_hw(uart1)->dr;
    uart_get_hw(uart1)->rsr = 0;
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
// USB command mode is separate from the byte-for-byte physical UART bridge.
static void handle_command(char *command_line)
{
    char *context = NULL;
    char *command_name = strtok_r(command_line, " ", &context);
    if (!command_name)
        return;
    if (!strcmp(command_name, "HELP"))
        printf(VERSION
               " READER\r\nHELP | STATUS | AUTO | ERRORS | UART <baud> | ARM | RELEASE | ID | READ "
               "<offset> <length> | BRIDGE\r\nARM only with target held RESET and checked "
               "3.3V wiring. No erase/write commands.\r\n");
    else if (!strcmp(command_name, "STATUS"))
        printf("READER 1.1 SPI1 100000 MODE0 CS%u CLK%u MOSI%u MISO%u ARMED=%u UART1 TX4 RX5 %lu "
               "%u%c%u AUTO=%u SUPPORTED=%u\r\n",
               FLASH_CS_PIN, FLASH_CLOCK_PIN, FLASH_MOSI_PIN, FLASH_MISO_PIN,
               flash_interface_armed, (unsigned long)uart_baud_rate, uart_data_bits,
               uart_parity_letter, uart_stop_bits, follow_usb_settings,
               receiver_settings_supported);
    else if (!strcmp(command_name, "AUTO"))
    {
        follow_usb_settings = true;
        usb_settings_seen = false;
        printf("OK AUTO; PuTTY settings control the UART receiver\r\n");
    }
    else if (!strcmp(command_name, "ERRORS"))
    {
        printf("UART receive errors: %lu\r\n", (unsigned long)uart_receive_errors);
    }
    else if (!strcmp(command_name, "UART"))
    {
        char *baud_text = strtok_r(NULL, " ", &context);
        uint32_t requested_baud;
        if (!parse_unsigned_integer(baud_text, &requested_baud) || strtok_r(NULL, " ", &context) ||
            requested_baud < 300 || requested_baud > 1000000)
        {
            printf("ERR UART baud must be between 300 and 1000000\r\n");
            return;
        }
        uart_tx_wait_blocking(uart1);
        follow_usb_settings = false;
        receiver_settings_supported = true;
        uart_set_baudrate(uart1, requested_baud);
        uart_set_format(uart1, 8, 1, UART_PARITY_NONE);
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
        release_flash_interface();
        while (uart_is_readable(uart1))
            uart_getc(uart1);
        uart_bridge_active = true;
        printf("OK BRIDGE; Ctrl-] (0x1D) exits\r\n");
    }
    else if (!strcmp(command_name, "ID"))
    {
        if (!flash_interface_armed)
        {
            printf("ERR ARM first\r\n");
            return;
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
            return;
        }
        if (!flash_interface_armed || !target_flash_matches_expected_id())
        {
            printf("ERR need ARM and W25Q128JV ID EF4018; check power/reset/wiring\r\n");
            return;
        }
        printf("BEGIN %08lX %lu\r\n", (unsigned long)offset, (unsigned long)length);
        stdio_flush();
        leds(true, false);
        uint32_t crc = 0xffffffff;
        uint8_t data[32];
        // End each short transaction before printing; no huge RAM buffer needed.
        for (uint32_t bytes_read = 0; bytes_read < length;)
        {
            uint32_t address = offset + bytes_read, count = length - bytes_read;
            if (count > sizeof data)
                count = sizeof data;
            uint8_t byte[] = {3, address >> 16, address >> 8, address};
            select_flash_chip(true);
            spi_write_blocking(spi1, byte, 4);
            spi_read_blocking(spi1, 0, data, count);
            select_flash_chip(false);
            printf("@%08lX ", (unsigned long)address);
            for (uint32_t i = 0; i < count; i++)
            {
                printf("%02X", data[i]);
                crc = update_crc32(crc, data[i]);
            }
            printf("\r\n");
            bytes_read += count;
        }
        printf("END %08lX\r\n", (unsigned long)(crc ^ 0xffffffff));
        stdio_flush();
        leds(false, true);
    }
    else
        printf("ERR unknown; HELP\r\n");
}
// Ctrl+] leaves bridge mode; otherwise collect one bounded USB command line.
int main(void)
{
    board_init();
    release_flash_interface();
    char command_line[128];
    uint command_length = 0;
    bool command_overflow = false;
    while (true)
    {
        follow_putty_uart_settings();
        int byte = getchar_timeout_us(0);
        if (uart_bridge_active)
        {
            if (byte == 0x1d)
            {
                uart_bridge_active = false;
                printf("\r\nOK COMMAND\r\n");
            }
            else if (byte >= 0)
                uart_putc_raw(uart1, byte);
            for (uint count = 0; count < 256 && uart_is_readable(uart1); count++)
            {
                uint32_t received = uart_get_hw(uart1)->dr;
                uint32_t errors = received & (UART_UARTDR_FE_BITS | UART_UARTDR_PE_BITS |
                                              UART_UARTDR_BE_BITS | UART_UARTDR_OE_BITS);
                if (errors)
                {
                    uart_receive_errors++;
                    uart_get_hw(uart1)->rsr = 0;
                }
                else if (receiver_settings_supported)
                {
                    putchar_raw(received & UART_UARTDR_DATA_BITS);
                }
            }
        }
        else if (byte >= 0)
        {
            if (byte == '\r' || byte == '\n')
            {
                if (command_overflow)
                    printf("ERR line too long\r\n");
                else if (command_length)
                {
                    command_line[command_length] = 0;
                    handle_command(command_line);
                }
                command_length = 0;
                command_overflow = false;
            }
            else if (byte >= 32 && byte < 127)
            {
                if (command_length < 127)
                    command_line[command_length++] = byte;
                else
                    command_overflow = true;
            }
        }
        tight_loop_contents();
    }
}
