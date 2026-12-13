# Badge games

Use the TARGET firmware. Hold the badge with its component/button side facing you and the USB connector at the top. Looking from the cat-face side reverses left and right.

Top button is MODE. Bottom-left is A. Bottom-right is B.

## Choose a mode

Press MODE. The newly entered destination speaks its name: "LED pet", "Reaction",
"Memory", "UART lab", "Menu" or "Name". Speech waits while audio is playing,
so a busy buzzer never blocks the mode change. A and B presses give a short quiet
chirp.

The order loops: Name -> LED pet -> Reaction -> Memory -> UART lab -> Image -> Menu -> Name.
Menu is skipped without an OLED. After reset, the target stays in Name with
both eyes breathing and the startup meow. B opens Menu if the OLED is connected.
Idle eyes also hint at the current mode:
UART lab keeps both eyes on, Reaction flashes both eyes at the start of each
second, and Memory breathes one randomly selected eye at a time.

In the console, enter `mode name`, `mode pet`, `mode reaction`, `mode memory`,
`mode uart`, `mode image`, or `mode menu` to select an application directly. Menu requires an OLED; Image does not. Mode names are case-insensitive;
`mode LED pet` and `mode UART lab` also work. Bare `mode` still cycles to the next
application. Selecting a mode runs its normal entry/reset behaviour, including
when selecting the current mode. An invalid name prints usage and keeps the
current mode.

In Menu, both eyes breathe together: half a second fading up, half a second fading
down. Pong overrides this with its alternating pattern. In UART lab both eyes
stay on for all tests. A repeats the message; B changes test.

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

Press A or B to light its matching eye immediately while held. Hold for one
second to toggle that eye's persistent latch; holding longer toggles only once.
A short press goes dark on release unless already latched. To unlatch, hold for
one second again: the eye stays lit while pressed, then goes dark on release.
The settings survive mode changes until reset. Both eyes start off.

Press A and B together to meow. That gesture cancels pending LED toggles until
the buttons are released, so a long meow gesture does not change the latches.
Buttons held while entering LED pet are also ignored until released.

## Reaction game

1. Enter Reaction mode; the badge speaks "Reaction" and the eyes wink while idle.
2. Press and release A. Both eyes turn off and the race is armed.
3. Wait. After a random 1.5 to just under 4 seconds, both eyes light up.
4. Press B as quickly as you can.
5. Read your reaction time and best time in milliseconds in the target USB console. Press A to retry.

Pressing B before the eyes light up loses the round. Waiting over 10 seconds after the signal times out. Best time lasts until a hardware reset or power loss; it is not saved in flash. Timing includes the firmware's 25 ms button debounce, so this is a game rather than a calibrated reaction-time measurement.

## Memory game

1. Enter Memory mode; the badge speaks "Memory" and idles with one randomly chosen eye breathing at a time.
2. Press and release A to start.
3. Watch the eye sequence, then wait for it to finish.
4. Repeat it: A for left, B for right. Release the button between presses.
5. Each successful round repeats the sequence with one extra flash.

A wrong button, or pressing both together, ends the game. The console prints how many rounds you completed. Press A to restart. Completing 32 rounds prints a perfect result. MODE leaves the game at any point.

## Menu

The menu launches the other applications and retains the MicroPython demo's Pong
and display utilities. The selected item and Pong scores are also printed on the
USB console. LED toggles live in LED pet, so there are no separate D3/D4 menu
entries. Reader tools are reached with the USB console `bridge` / `reader`
commands, not from the menu.

1. With an OLED, press B on the startup Name screen to open Menu. You can also enter
   it with `mode menu`.
2. A moves to the next item and B selects it:
   - Name shows the welcome artwork; B returns to the list.
   - LED pet, Reaction, Memory, and UART lab switch to that application.
   - Pong starts a game against the badge.
   - Rotate switches the display between portrait and landscape.
   - SpamGame counts A and B presses for 60 seconds; A retries and B returns to the menu after the round.
   - Image loops the GreyCat animation, alternates the eyes every 0.1 s, and repeats "six seven".
3. Pong: hold A to move your paddle down and B to move it up. First to 5 wins. The left/right LEDs alternate every 0.5 seconds while playing
   and resume Menu's breathing pattern when the game ends or is exited. Hold A and B together to return
   to the menu.
4. On the Pong result screen B returns to the menu. In Image, B returns to Menu when an OLED is present, otherwise Name. Selecting
   Image again restarts the animation. Its original loop is 11 frames / 460 ms.

The list scrolls and uses shorter labels in portrait. Ctrl+] or MODE leaves the
bridge; EXIT or MODE leaves flash tools. Both return to the previous badge
application, which is Menu when launched from the console there. MODE leaves the
menu at any point.

## OLED

With the optional OLED fitted, each mode also shows its state on screen: the eyes in LED pet, the test number in UART lab (never its settings), and the game state and scores in Reaction and Memory. The games work the same without it.

The badge meows once at power-on, and in LED pet mode when A and B are pressed together. A and B presses also give a short quiet chirp, and changing destination speaks its label. Active games and reader tools suppress speech announcements. The games otherwise use only the eyes, buttons and the optional display.

## Reader tools

Normal power-on keeps the badge applications above. Type `bridge` / `reader` in
the USB console for UART or flash tools; there is no startup chord. MODE exits a
tool without advancing the application cycle. UART lab and games pause during
tool use; the OLED shows tool status. See `README.md`.
