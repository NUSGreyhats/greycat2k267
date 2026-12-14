#define READER_TOOLS_TEST
#include "../reader_tools.c"

static void command(const char *text)
{
    char buffer[128];
    snprintf(buffer, sizeof buffer, "%s\n", text);
    feed_usb(buffer, strlen(buffer));
    assert(!reader_tools_poll());
}
static void assert_released(void)
{
    assert(!reader_tools_status().armed);
    const uint pins_to_check[] = {11, 12, 13, 14, 15, 16};
    for (uint i = 0; i < 6; ++i)
        assert(pin_mode[pins_to_check[i]] == GPIO_IN);
}
int main(void)
{
    memset(pins, 1, sizeof pins);
    reader_tools_init();
    assert_released();
    reader_tools_enter(READER_BRIDGE);
    assert(applied_baud == 115200 && applied_bits == 8 && applied_stops == 1);
    assert(irq_on && reader_tools_status().state == READER_BRIDGE);
    uint8_t binary[255];
    uint n = 0;
    for (uint i = 0; i < 256; ++i)
        if (i != 0x1d) binary[n++] = (uint8_t)i;
    feed_usb(binary, n); clear_output();
    assert(!reader_tools_poll());
    uart_interrupt();
    assert(uart_output_len == n && !memcmp(binary, uart_output, n));
    for (uint i = 0; i < 256; ++i)
    {
        fake_uart.dr = i; pending_rx = true; uart_interrupt();
    }
    for (uint i = 0; i < 4; ++i) reader_tools_poll();
    assert(usb_output_len == 256);
    for (uint i = 0; i < 256; ++i) assert(usb_output[i] == i);

    fake_coding = (cdc_line_coding_t){38400, 0, 2, 7};
    clear_output(); reader_tools_poll();
    assert(applied_baud == 38400 && applied_bits == 7 && applied_parity == UART_PARITY_EVEN);
    fake_coding.stop_bits = 1; reader_tools_poll();
    assert(!irq_on && !reader_tools_status().supported && usb_output_len == 0);
    const cdc_line_coding_t invalid_formats[] = {
        {299, 0, 0, 8}, {1000001, 0, 0, 8}, {115200, 0, 0, 9},
        {115200, 0, 3, 8}, {115200, 3, 0, 8}
    };
    for (uint i = 0; i < sizeof invalid_formats / sizeof invalid_formats[0]; ++i)
    {
        fake_coding = invalid_formats[i]; reader_tools_poll();
        assert(!irq_on && !reader_tools_status().supported && usb_output_len == 0);
    }
    fake_coding = (cdc_line_coding_t){115200, 2, 1, 8}; reader_tools_poll();
    assert(applied_stops == 2 && applied_parity == UART_PARITY_ODD);
    fake_uart.dr = UART_UARTDR_PE_BITS | 'x'; pending_rx = true; uart_interrupt();
    assert(reader_tools_status().receive_errors == 1);

    usb_capacity = 0;
    for (uint i = 0; i < QUEUE_SIZE + 7; ++i)
    { fake_uart.dr = 'x'; pending_rx = true; uart_interrupt(); }
    assert(reader_tools_status().rx_overruns == 7);
    writable = false;
    uint8_t burst[QUEUE_SIZE + 9]; memset(burst, 't', sizeof burst);
    feed_usb(burst, sizeof burst);
    for (uint i = 0; i < 10; ++i) reader_tools_poll();
    assert(reader_tools_status().tx_overruns == 0 && tud_cdc_available() == 9);
    assert(tx_queue.head - tx_queue.tail == QUEUE_SIZE);
    writable = true; uart_interrupt();
    reader_tools_poll(); uart_interrupt();
    assert(tud_cdc_available() == 0);
    feed_usb("\x1d", 1);
    assert(reader_tools_poll());
    assert(!irq_on && reader_tools_status().state == READER_COMMAND);
    assert_released(); usb_capacity = 256;

    clear_output(); feed_usb("STATUX\bS\r\n", 10); reader_tools_poll();
    assert(strstr((char *)usb_output, "STATUX\b \bS\r\nREADER 1.1 ") == (char *)usb_output);
    assert(!strstr((char *)usb_output, "\r\n\r\n"));
    clear_output(); feed_usb("\b\x7f", 2); reader_tools_poll();
    assert(usb_output_len == 0); // Erasing an empty line does not underflow.
    command("ECHO OFF"); assert(!reader_tools_echo_enabled());
    clear_output(); command("ID");
    assert(!strcmp((char *)usb_output, "ERR ARM first\r\n> "));
    connected = false; reader_tools_poll(); connected = true;
    assert(reader_tools_echo_enabled());

    command("UART 9600"); command("BRIDGE\r");
    assert(applied_baud == 9600 && applied_bits == 8 && applied_stops == 1);
    size_t before = uart_output_len;
    reader_tools_poll(); uart_interrupt();
    assert(uart_output_len == before); // Paired CRLF never leaks to target.
    feed_usb("\x1d", 1); assert(reader_tools_poll());
    command("AUTO"); command("BRIDGE");
    assert(applied_baud == 115200 && applied_stops == 2);
    feed_usb("\x1d", 1); assert(reader_tools_poll());

    clear_output(); command("ID");
    assert(strstr((char *)usb_output, "ERR ARM first"));
    command("READ 0x1000000 1"); command("READ 0 0"); command("READ 0 4294967296");
    assert_released();
    clear_output(); command("CLOCK 4999"); assert(strstr((char *)usb_output, "ERR CLOCK") && flash_half_period_us == 25u);
    clear_output(); command("CLOCK 100001"); assert(strstr((char *)usb_output, "ERR CLOCK") && flash_half_period_us == 25u);
    clear_output(); command("CLOCK fast"); assert(strstr((char *)usb_output, "ERR CLOCK") && flash_half_period_us == 25u);
    clear_output(); command("CLOCK 100000"); assert(strstr((char *)usb_output, "OK CLOCK 100000") && flash_half_period_us == 5u);
    clear_output(); command("CLOCK 20000"); assert(strstr((char *)usb_output, "OK CLOCK 20000") && flash_half_period_us == 25u);
    fake_bus_active = true; clear_output(); command("ARM");
    assert(strstr((char *)usb_output, "ERR bus active")); assert_released();
    fake_bus_active = false; command("ARM"); assert(reader_tools_status().armed);
    clear_output(); command("CLOCK 50000"); assert(strstr((char *)usb_output, "ERR CLOCK") && flash_half_period_us == 25u && reader_tools_status().armed);
    assert(pin_mode[11] == GPIO_OUT && pin_mode[12] == GPIO_IN &&
           pin_mode[13] == GPIO_OUT && pin_mode[14] == GPIO_OUT &&
           pin_mode[15] == GPIO_OUT && pin_mode[16] == GPIO_OUT);
    good_id = false; clear_output(); command("READ 0 32");
    assert(!reader_tools_status().reading && strstr((char *)usb_output, "ERR need ARM"));
    assert_released();
    good_id = true; command("ARM"); clear_output();
    unsigned ids_before = fake_id_reads;
    command("READ 0 65");
    assert(fake_id_reads - ids_before == 3);
    assert(reader_tools_status().reading);
    unsigned before_reads = spi_reads;
    usb_capacity = 0; reader_tools_poll(); assert(spi_reads == before_reads);
    usb_capacity = 64; // Match the Pico SDK's full-speed USB TX FIFO.
    for (uint i = 0; i < 24 && reader_tools_status().reading; ++i) reader_tools_poll();
    assert(!reader_tools_status().reading && spi_reads - before_reads == 4);
    assert(strstr((char *)usb_output, "BEGIN 00000000 65\r\n"));
    assert(strstr((char *)usb_output, "@00000040 40\r\n"));
    assert(strstr((char *)usb_output, "END 40C06FD8\r\n"));

    clear_output(); command("READ 0 64");
    fake_unstable = true;
    for (uint i = 0; i < 12 && reader_tools_status().reading; ++i) reader_tools_poll();
    fake_unstable = false;
    assert(!reader_tools_status().reading && strstr((char *)usb_output, "ERR unstable"));
    assert_released();
    command("ARM"); command("READ 0 1024"); clear_output(); reader_tools_poll();
    feed_usb("\x1d", 1); reader_tools_poll();
    assert(strstr((char *)usb_output, "ERR cancelled")); assert_released();
    command("ARM"); command("READ 0 1024"); clear_output(); reader_tools_poll();
    reader_tools_leave(); assert_released();
    assert(strstr((char *)usb_output, "ERR cancelled") && !strstr((char *)usb_output, "END "));
    reader_tools_enter(READER_COMMAND); command("ARM"); command("READ 0 64");
    connected = false; reader_tools_poll(); assert_released();
    assert(!reader_tools_status().reading);
    connected = true; command("ARM"); command("BRIDGE"); assert_released();
    feed_usb("\x1d", 1); assert(reader_tools_poll());
    feed_usb("EXIT\n", 5); assert(reader_tools_poll());
    reader_tools_leave(); assert_released();
    assert(reader_tools_status().state == READER_OFF);
    puts("PASS: binary bridge, formats, IRQ queues, errors, escape, reader guards, CRC, cancellation and pin release");
    return 0;
}
