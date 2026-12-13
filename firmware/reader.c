/* Standalone reader image; shares the same tools as the combined badge. */
#include "common.h"
#include "reader_tools.h"
#include "pico/stdio_usb.h"

int main(void)
{
    board_init();
    reader_tools_init();
    reader_tools_enter(READER_BRIDGE);
    bool previous_mode = false;
    uint64_t mode_changed = 0;
    bool stable_mode = false;
    while (true)
    {
        bool raw_mode = !gpio_get(BUTTON_MODE);
        if (raw_mode != previous_mode)
        {
            previous_mode = raw_mode;
            mode_changed = time_us_64();
        }
        bool exit = false;
        if (raw_mode != stable_mode && time_us_64() - mode_changed >= 25000)
        {
            stable_mode = raw_mode;
            exit = raw_mode;
        }
        if (exit)
            reader_tools_enter(READER_COMMAND);
        if (exit || reader_tools_poll())
        {
            reader_tools_enter(READER_COMMAND);
            printf("OK COMMAND\r\n> ");
        }
        tight_loop_contents();
    }
}
