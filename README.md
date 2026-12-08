# GreyCat2k267

GreyCat badge hardware and the AYCEP hardware workshop firmware.

## Start here

- [Hardware design](hardware/greycat): KiCad design, component selection and board files.
- [Flash the badges and connect them](firmware/README.md): setup, wiring and current test status.
- [UART lesson](firmware/UART_LAB.md): participant setup, three challenges and facilitator answers.
- [Badge games](firmware/GAMES.md): button labels, mode counts and USB console instructions.
- [Build from source](firmware/BUILD.md): dependencies and build steps.
- [Teaching notes](docs/UART-teaching-notes.md): explanations and details for the facilitator.

## Firmware

Each pair uses a target badge and a reader badge. Both are native C applications for RP2350, built with the Raspberry Pi Pico SDK. No OLED is required.

The target sends three UART challenges and provides the LED pet, reaction and memory games. The reader forwards the target's UART to USB serial, using the receive settings selected in PuTTY. It also provides the read-only SPI commands for the separate flash exercise.

Ready-to-flash images are in [firmware/release](firmware/release). Source code is included alongside the instructions. These images are compiled and file-verified. The latest mode-order/banner update still needs a badge check, and external flash extraction still needs a verified physical setup and matching reads.

## Where to change things

- [target.c](firmware/target.c): application modes, buttons, eye LEDs and games. LED pet animations are in `update_led_pet()`.
- [uart_tests.c](firmware/uart_tests.c): the three messages, baud rates and framing settings.
- [reader.c](firmware/reader.c): USB/UART bridge and external flash reader commands.
- [common.h](firmware/common.h): shared pin definitions and board setup.
- [clock_diagnostics.c](firmware/clock_diagnostics.c): the target's optional USB `clocks` command.

Keep game/debug messages on the target USB console so the physical UART contains only the selected exercise signal.

## Current controls

Viewed from the button/component side, USB at the top: MODE is the top button, A is bottom-left and B is bottom-right.

- 1 blink: LED pet.
- 2 blinks: UART lab.
- 3 blinks: Reaction game.
- 4 blinks: Memory game.

Reset starts directly in UART lab test 1, without a mode blink announcement. In UART lab, A repeats and B changes test. Game instructions and scores use the target's own USB COM port.
