# Badge games

Use the TARGET firmware. Hold the badge with its component/button side facing you and the USB connector at the top. Looking from the cat-face side reverses left and right.

Top button is MODE. Bottom-left is A. Bottom-right is B.

## Choose a mode

Press MODE and count the eye blinks. The count tells you the mode you have just entered.

- 1 blink: LED pet.
- 2 blinks: UART lab.
- 3 blinks: Reaction game.
- 4 blinks: Memory game.
- 5 blinks: Menu.

The order loops. After reset, the target starts directly in UART lab test 1 without a mode announcement. Pressing MODE from there enters Reaction and gives 3 blinks.

The steady eye indication inside UART lab is separate: test 1 both off, test 2 left on, test 3 right on. A repeats the message; B changes test.

## Read instructions and scores

Connect TARGET by a USB data cable. Select its COM port in PuTTY, Arduino Serial Monitor, or another serial terminal. Use 115200, 8N1 and no flow control as the usual terminal setup. No reader badge or UART wires are needed for this console.

This is native USB CDC. TARGET ignores the terminal's baud, data-bit, parity and stop-bit requests: the USB controller, TinyUSB and Windows handle the USB packets and timing. The correct COM port still matters. This differs from READER, which deliberately applies its USB serial settings to its physical UART pins for the challenges.

A controls banner appears when the terminal opens with DTR asserted. If your terminal does not show it, send `help` followed by Enter. Select a newline/CR line ending in Arduino Serial Monitor. Changing mode also prints the controls. Scores and game messages appear here.

The startup banner shows live mode/OLED/audio status, quick sound commands,
reader-tool selectors, and controls for the current application. `help` prints
the grouped command reference: Sound, Badge, Reader tools, UART lab, Storage
challenge, and Diagnostics. Mode changes and game resets
show only the current application's controls. In reader command mode, uppercase
`HELP` lists the UART adapter, external flash, and console commands.

Both USB command consoles echo accepted characters as you type. Backspace or
Delete erases the previous character; Enter starts the response on a new line.
The `> ` prompt appears when a console is ready for another command, including
after a flash read completes. Raw bridge mode has no prompt.
Turn terminal-side local echo off to avoid seeing each character twice. Use
`echo off` / `echo on` in the badge console, or `ECHO OFF` / `ECHO ON` in reader
commands. Echo defaults to on again after USB disconnects. The raw UART bridge
never adds local echo, and physical UART commands are not echoed by the badge.

## LED pet

The cat does a little left/right wink every 4 seconds. Hold A to keep the left eye lit, or B to keep the right eye lit. Press A and B together and the cat meows on the buzzer. There is no score.

## Reaction game

1. Enter the mode with 3 blinks.
2. Press and release A. Both eyes turn off.
3. Wait. After a random 1.5 to just under 4 seconds, both eyes light up.
4. Press B as quickly as you can.
5. Read your reaction time and best time in milliseconds in the target USB console. Press A to retry.

Pressing B before the eyes light up loses the round. Waiting over 10 seconds after the signal times out. Best time lasts until a hardware reset or power loss; it is not saved in flash. Timing includes the firmware's 25 ms button debounce, so this is a game rather than a calibrated reaction-time measurement.

## Memory game

1. Enter the mode with 4 blinks.
2. Press and release A to start.
3. Watch the eye sequence, then wait for it to finish.
4. Repeat it: A for left, B for right. Release the button between presses.
5. Each successful round repeats the sequence with one extra flash.

A wrong button, or pressing both together, ends the game. The console prints how many rounds you completed. Press A to restart. Completing 32 rounds prints a perfect result. MODE leaves the game at any point.

## Menu

The menu is the MicroPython demo's menu, ported to this firmware. It is easiest to use with the optional OLED fitted. Without a display, the LED items still work, and the selected item and Pong scores are printed on the target USB console.

1. Enter the mode with 5 blinks.
2. A moves to the next item and B selects it:
   - LED D3 / LED D4 toggle that eye.
   - Pong starts a game against the badge.
   - Rotate switches the display between portrait and landscape.
   - Image shows a smiley.
3. Pong: hold A to move your paddle down and B to move it up. First to 5 wins. Hold A and B together to return to the menu.
4. On the Pong result screen and the image, B returns to the menu.

MODE leaves the menu at any point.

## OLED

With the optional OLED fitted, each mode also shows its state on screen: the eyes in LED pet, the test number in UART lab (never its settings), and the game state and scores in Reaction and Memory. The games work the same without it.

The badge meows once at power-on, and in LED pet mode when A and B are pressed together. The other games use only the eyes, buttons and the optional display.

## Reader tools

Normal power-on keeps the badge applications above. Hold MODE+A+B at startup
for the UART adapter, or type `bridge` / `reader` in the USB console for UART or
flash tools. MODE exits a tool without advancing the application cycle. UART lab
and games pause during tool use; the OLED shows tool status. See `README.md`.
