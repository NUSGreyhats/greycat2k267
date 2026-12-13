# GreyCat workshop firmware

Updated 13 December 2026. The combined badge image includes the UART lab,
optional SSD1306 OLED, games, recorded meow, experimental robotic speech,
bidirectional USB-to-UART bridge, and read-only external flash tools.

## Status

Both images build and are verified against their packaged RP2350 Arm Secure
UF2 payloads. Nineteen synthetic host protocol tests, shared reader hardware-model
tests, host speech tests, and on-device UART internal loopback tests pass.
Physical UART wiring, startup-button behaviour,
and external flash bus ownership still require bench checks on the two badges.
The UART lesson is in `UART_LAB.md`; tool behaviour is described below.

## Flash and select a role

The same `release/greycat-target.uf2` can be flashed to both badges. Normal
startup opens Name, whether or not an OLED is detected.
There is no startup button chord; to use a badge as the adapter, type `bridge` or
`reader` at its USB console after boot. The selected role is not saved across
resets.

For flashing, disconnect the inter-badge wires, hold SW9 USB_BOOT while plugging
in USB, and copy the UF2 to the bootloader drive. If needed, keep USB_BOOT held
while pressing and releasing SW10 RESET. Wait for restart before reconnecting.
`release/greycat-reader.uf2` remains available as a standalone reader that always
starts in bridge mode; it uses the same bridge/flash implementation.

## Combined reader tools

From the normal USB console, type `bridge` or `reader` followed by Enter.

- `bridge`: USB bytes go to **GP4 TX**, and bytes on **GP5 RX** return over USB.
  There is no local echo or line-ending conversion. PuTTY line settings configure
  the actual UART: 300?1,000,000 baud, 5?8 data bits, N/E/O parity, 1/2 stop bits.
  Unsupported formats stop forwarding; the OLED/reader STATUS reports them.
- Ctrl+] (byte 0x1D from USB) or MODE exits the bridge. Ctrl+] from UART passes
  through to USB. A paired CRLF/LFCR ending the bridge command is consumed at
  entry; subsequent raw bytes are preserved. Banners and games never enter the
  bridge stream. A 2 KiB queue in each direction and UART interrupts decouple
  USB/UART timing. Host-to-UART queue saturation applies USB backpressure;
  unthrottled UART receive overflow and invalid-format drops are counted.
- `reader`: enter the flash command console. Commands are uppercase: `HELP`,
  `STATUS`, `ERRORS`, `AUTO`, `UART <baud>`, `ARM`, `RELEASE`, `ID`,
  `READ <offset> <length>`, `BRIDGE`, and `EXIT`. `UART` selects manual 8N1;
  `AUTO` restores following USB settings when bridge mode starts.
- `EXIT` or MODE leaves flash tools and restores the previous badge application.
  Its game state is reset on tool entry. The five existing MODE applications
  are unchanged. UART lab transmissions and UART command parsing are suspended
  while either tool owns the pins. Other applications restore UART to 115200/8N1;
  UART lab restores its selected challenge settings.
- SPI stays as inputs until `ARM`. `RELEASE`, exiting tools, entering the bridge,
  or closing/disconnecting USB releases the SPI signals. Reads advance one
  32-byte chunk at a time; MODE/disconnection aborts a read without a success
  trailer. CS is high while waiting for USB output space. The OLED reports
  configuration/errors or armed/read progress, never received payloads.

For bidirectional UART, cross TX to RX in both directions and connect ground:
**adapter GP4 TX ? target GP5 RX; target GP4 TX ? adapter GP5 RX; GND ? GND**.
Power badges separately by USB; do not join their 3.3 V rails. Flash tools access
another device's external flash through the harness below, not their own XIP
flash. The other target must remain held in reset during extraction.

## Buttons, UART tests and games

TARGET starts in Name with both eyes breathing. Press B to open Menu when an OLED
is connected, or use MODE to cycle applications. Select UART lab or type `mode uart` for
the exercises in `UART_LAB.md`.

- A = bottom-left button, SW2, GP19 (viewed from the button side with MODE above). In UART mode it repeats the current transmission.
- B = bottom-right button, SW6, GP20. In UART mode it selects the next of three tests.
- MODE = top button, SW7, GP21. It cycles Name -> LED pet -> reaction -> memory -> UART lab -> Image -> menu -> Name, skipping menu when no OLED is detected. Each A or B press plays a short quiet chirp; mode changes speak the destination. Reset opens Name with the startup meow.
- Eye paired with A/left = D4, GP1. Eye paired with B/right = D3, GP29. The target swaps the original physical LED order in set_eyes().

The three tests use 9600/8N1, 38400/7E1 and 115200/8O2. They repeat every two seconds. Participants work in pairs using TARGET and READER, and change PuTTY settings on READER USB to recover messages. Only the facilitator needs an AD3 to demonstrate the GP4 waveform on the shared screen. No fixed-baud debug banner is mixed into the exercise signal.

The optional LED pet, reaction game and memory game remain available. In pet mode, pressing A/B lights the matching eye; holding for one second
toggles its persistent latch. Name makes both eyes fade together over a
two-second cycle; Menu uses a one-second cycle. UART lab keeps both eyes on. Reaction mode briefly flashes both eyes at the start of each second; idle memory randomly chooses one eye to breathe per two-second cycle. Active games drive the eyes themselves. In reaction mode A starts and B reacts when both eyes light. In memory mode A starts, then A/B repeat the eye sequence. Game text, scores and a controls banner go to target USB. See `GAMES.md` for the full instructions. The eye/button interaction needs no laptop or OLED; reading numerical scores needs a serial terminal.

Menu mode lists Name, LED pet, Reaction, Memory, UART lab, Image, SpamGame, Pong and
Rotate. Name shows the welcome artwork and speaks its label; B leaves it and the
Pong result screen. Labels are shortened in portrait so every item fits, and the
list scrolls as needed. Selecting an application uses its normal mode-entry
behaviour; reader tools are not in the menu and are reached with the `bridge` or
`reader` console commands. Startup waits up to 500 ms for the initial OLED
probe. Connecting a display later does not change the active application. In the menu A moves to the next item and B selects. In Pong hold A to move down and B to move up; hold A+B to return to the menu. During Pong the eyes alternate every 0.5 seconds. In Image the eyes alternate every 0.1 seconds and the badge repeats "six seven"; MODE or `mode image` can select it without an OLED. B leaves Image for Menu if an OLED is connected, otherwise Name. B also leaves the Pong result screen. MODE always leaves the menu.

The buzzer (BZ1, a passive magnetic buzzer on GP25) plays a recorded meow at maximum volume. In normal badge startup it meows once at power-on, on the USB command `meow`, and in LED pet mode when A and B are pressed together. Every A or B press also triggers a quiet 25 ms, 2.7 kHz chirp, and destination changes speak a short label through the same buzzer; the startup meow and other active sounds take priority, so chirps are dropped rather than queued. Speech announcements are suppressed during reader tools and active games. GP25 is undriven at all other times. BZ1 has no transistor driver, so GP25 drives the coil directly, outside its rated current, for about 0.6 seconds per meow. See `audio/README.md`. A display is not required.

Experimental robotic speech is available over USB: `say` speaks "Hello. I am Grey
Cat." and `say hello there` synthesizes a short English phrase entirely on the
badge. Use letters, spaces and basic punctuation, up to 80 characters and four
seconds of speech. `status` reports audio activity. See `audio/README.md` for
limits, synthesis details and source credits.

## Optional OLED

TARGET drives a 128x64 SSD1306 OLED on I2C1: SDA GP26, SCL GP27, address 0x3C, 300 kHz, with the internal pull-ups enabled (the PCB has no I2C pull-up resistors). READER does not use it. The code lives in `oled/`:

- `oled.c`/`oled.h`: the driver.
- `display.c`/`display.h`: the screen for each mode.
- `menu.c`/`menu.h`: the menu, Pong and the image.
- `font8x8.h`: MicroPython's 8x8 font, MIT licence.

The display shows a "Hello I'm GreyCat" splash at boot, then a screen for the current mode:

- LED pet: the two eyes.
- UART lab: the test number and the A/B controls only. Baud rate, framing and messages are never shown, because they are the exercise's answers.
- Reaction and memory: the game state and scores.
- Menu: the menu screens.
- A correct `unlock` shows an "UNLOCKED" screen for 3 seconds.

It works like the MicroPython demo: a worker on core 1 sends the whole picture to the panel continuously, about 45 frames per second. Each command is its own transfer, followed by the full 1 KB frame in one transfer. The main loop on core 0 only draws into RAM, and only when something changes.

Continuous sending is needed. A picture sent once vanished after a short while on the bench, and resending repairs any glitch within one frame. On the bench at 300 kHz, 506 frames were sent with no failures.

The badge must not depend on the display:

- **No waiting on core 0:** all I2C traffic is on core 1. Buttons, UART timing and games are unaffected whether or not a panel is fitted.
- **Timeouts:** every I2C transfer has a timeout. A one-off failure is repaired by the next frame. After five failed frames in a row, the panel is treated as missing and reconnected.
- **Hot-plug:** while the panel is missing, core 1 re-checks every 2 seconds, so a panel plugged in later starts working without a reset.

USB `status` and the `info` command report `OLED: found` or `not found`.

Facilitator commands on TARGET USB:

- `oled` prints the connection counters, the SDA/SCL idle levels and an I2C address scan.
- `oled <hz>` changes the I2C speed until the next reset (for example `oled 100000`). It also resets the counters, so you can compare reliability.

## First console check

TARGET exposes a native USB CDC serial console for facilitator checks and game scores. Select TARGET's COM port in PuTTY or Arduino Serial Monitor; 115200/8N1 is a convenient terminal setting, but TARGET ignores USB line-coding settings. Windows and the badge handle USB packet framing and timing. The banner appears when a terminal asserts DTR; send `help` if it does not appear. Bridge mode (including the standalone READER) applies USB line settings to physical UART1. The target's workshop UART boots at 9600/8N1 for test 1.

Commands: `help`, `info`, `hint`, `unlock <word>`, `mode`, `reset`. USB additionally accepts `status`, `name`, `clocks`, `oled`, `meow`, `say [text]`, `next`, `repeat`, `bridge`, and `reader`. End each command with Enter. `reset` resets the game state and reprints the USB controls; it does not reboot or erase the badge. Reaction best time remains until a hardware reset or power loss.

The exercise deliberately embeds a harmless training record in the target firmware. UART provides a hint. Participants read external flash, find `GREYCAT_LAB_V1`, recover the value after `unlock=`, then return to the UART console to use it. Changing the badge name writes to two reserved flash sectors; normal game play does not write flash. See `FACILITATOR.md` for the expected answer.

## UART between the badges

Power both badges separately by USB and connect only these signals with power disconnected:

- TARGET J6 pad 10, GP4 TX -> READER J6 pad 12, GP5 RX.
- TARGET J6 pad 12, GP5 RX <- READER J6 pad 10, GP4 TX.
- TARGET J6 pad 3 or 4, GND -> READER J6 pad 3 or 4, GND.

Leave the 3.3 V pins unconnected between the two USB-powered badges. Read pad numbers from the actual board; the bottom view is mirrored. Reader USB serial commands are uppercase. READER now starts in bridge mode and follows PuTTY serial settings automatically; set flow control to None. No BRIDGE command is needed after reset. For interactive target commands, include the optional reverse TX/RX wire. Ctrl+] returns the combined badge to its normal console, or the standalone reader to its command console. The selected exercise repeats every two seconds. It does not print the baud rate on physical UART.

For the workshop, students should use the READER USB port so they actually traverse the physical UART wires. TARGET USB powers it; its own USB console is a facilitator convenience.

## Flash harness

The target flash is U6, Winbond W25Q128JVSIQ, 16 MiB, SOIC-8. The PCB LCSC property and JLC assembly database both select C97521, which maps to this exact part. The generic schematic value is W25Q128JVS and its linked DTR datasheet is not sufficient to identify the selected suffix. The user's reported top marking, 25Q128JVS0, is consistent with a possible misreading of 25Q128JVSQ; an unambiguous marking/photo would confirm the physical suffix. U1 is optional volatile PSRAM and is excluded from the local assembly BOM/placement. Target J6/J7 do not expose the dedicated flash bus. A prepared connection to U6 or verified points on its nets is required. This is separate from the three UART wires above.

With power disconnected, prepare and check these connections:

- TARGET U6 pin 1 CS# -> READER GP17, J7 pad 12.
- TARGET U6 pin 6 CLK -> READER GP14, J7 pad 6.
- TARGET U6 pin 5 DI/IO0 -> READER GP15 MOSI, J7 pad 8.
- TARGET U6 pin 2 DO/IO1 -> READER GP12 MISO, labelled GP12 on J7.
- TARGET U6 pin 4 GND -> READER GND, J7 pad 3 or 4.

Each badge is powered by its own USB cable. Do not connect their 3.3 V rails together. Check that the target flash has 3.3 V from its own badge. Check U6 pin-1 orientation, continuity and adjacent-pin shorts before powering the setup. Secure and strain-relieve the wires.

Pin correction, 10 December 2026: the earlier reader used GP16 for MISO, but GP16 is an SPI0 RX pin and cannot feed this SPI1 receiver. Reflash the corrected reader and move that one lead to GP12 (SPI1 RX). STATUS now reports READER 1.1 and MISO12. CLK GP14, MOSI GP15 and manually driven CS GP17 stay the same. The source now checks the SPI1 signal pin choices at compile time.

Hold TARGET SW10 RESET throughout the flash read. READER must keep running. The reader starts with its four SPI harness pins as inputs; `ARM` enables SPI1 at 100 kHz, mode 0, and `RELEASE` returns those pins to inputs. Disconnect or power down before changing the harness. A clamped reset is the planned method, but actual bus release and repeatable reads still require verification on this board revision.

For the selected W25Q128JVSIQ, QE is factory fixed to 1, pins 3 and 7 are IO2/IO3, and HOLD is disabled. Standard SPI still works. Our reader does not use those two pins: leave their existing PCB connections alone and do not add WP/HOLD pull-ups for this selected part. An actually substituted IM/JM variant would require reassessment; the generic schematic's DTR datasheet link must not be mistaken for evidence of that substitution.

Minimum flash breakout: four wires from U6 pins 1, 2, 5 and 6, plus target ground from a convenient J6/J7 ground pad instead of soldering directly to U6 pin 4. No wire from U6 pin 8 to the reader is required with both badges USB-powered. Pin 8 can be checked with a multimeter for local 3.3 V. Keep unused pins and leads insulated. Identify pin 1 using the chip's index mark; top-view numbering runs 1-4 down one side and 5-8 back up the opposite side.

If U1 PSRAM is fitted, its select must remain high while the target is reset. The PCB already provides R16, a 10 kOhm pull-up from U1 pin 1 / the U1 side of JP10 to 3.3 V. Confirm R16 is populated before considering another pull-up; if fitted and intact, no extra PSRAM-select resistor is needed. Both programs also drive GP0 high while running. No bridge cutting is part of the initial setup.

Expected JEDEC ID: `EF4018`. All FF, all 00 or inconsistent IDs are failures to diagnose. The reader provides no flash write/erase commands and does not automatically issue reset/mode-change commands to the target flash. Known limitation: the boot-ROM-selected flash mode/divider has not been read back. If the flash is in a continuous-read state, holding MCU reset alone may leave it in that state. A verified mode-exit/power-up procedure is still required before this extraction path can be called ready. If the ID fails despite correct power/wiring/reset, check protocol state and capture the bus before changing firmware assumptions.

## Save a verified flash capture

The supplied Python utility is for prototype flash testing. The participant UART exercise uses PuTTY directly, without Python. See UART_LAB.md for automatic receiver settings and paired-badge wiring. It transfers ASCII hex over USB and reconstructs raw bytes, verifies offsets, byte count and CRC32, then compares two independent reads and records SHA-256 values.

From the `firmware` folder, install the one host dependency and list ports:

```powershell
python -m pip install -r host/requirements.txt
python host/greycat.py ports
```

Use the READER port in place of COM7. Close other programs using that port.

```powershell
python host/greycat.py --port COM7 status
python host/greycat.py --port COM7 uart --baud 9600
```

Exit UART with Ctrl+]. For flash, check the harness, power both badges and clamp TARGET RESET, then run:

```powershell
python host/greycat.py --port COM7 dump --target-held-reset --out captures/first
```

This reads the first 256 KiB twice. It is a region read, not a full-chip dump. The entire prepared target program and training record fit inside that range. The output folder contains `read-1.bin`, `read-2.bin` and `manifest.json`. Existing capture files are never silently overwritten. In a hex editor, search ASCII `GREYCAT_LAB_V1` and record the result's file offset. For a nonzero acquisition base, flash offset = acquisition base + file offset.

To read the entire 16 MiB chip instead, add `--length 0x1000000` and choose a fresh output folder. This takes much longer because the reader intentionally uses a conservative bus speed and hex transfer. Start with the default region.

After the utility finishes, confirm READER `STATUS` reports `ARMED=0`, power down, remove the harness or leave its SPI pins released, then release TARGET RESET and verify normal operation. If the utility crashes mid-transfer, reset READER before releasing TARGET RESET.

## Preparation still needed

- Flash and test both prototypes, including bootloader recovery.
- Check button mapping, LED polarity and practical visibility.
- Record actual UART output through the two-badge bridge.
- Make and photograph the flash harness and target reset clamp.
- Confirm flash identity, power/reset sequence and two repeatable reads.
- Measure extraction time and test recovery from a loose connection.
- Measure BZ1's coil resistance and consider a transistor driver for the buzzer on the next board revision. The firmware drives it directly from GP25 at full volume.
- Produce the participant setup pack and replace slide placeholders using real observations.

## Bench equipment

- Two badges, labelled TARGET and READER.
- Two USB data cables for the badges, plus the AD3's USB data cable. Provide enough laptop ports or a hub for all three devices when capturing waveforms.
- About ten short signal/ground leads for one complete test setup at a time. Receive-only UART between badges uses two leads; a third lead enables commands back to the target. Flash between badges uses five leads, and observing all four SPI signals with AD3 needs four more signal connections plus AD3 ground. The AD3 flywire harness can provide its own capture leads.
- AD3 with its flywire/probe leads and WaveForms installed. Use logic-analyzer inputs to observe the bus while the reader drives it; do not enable a second set of driven outputs on the same signals. The AD3 is useful for the waveform lesson and troubleshooting, but the reader performs the flash acquisition.
- Multimeter for supply/continuity/short checks.
- Insulated clamp that reliably holds TARGET RESET.
- Soldering iron, solder/flux, fine insulated wire and strain relief for the target flash harness, unless a suitable tested clip/harness is already available. Headers or soldered leads are also needed if the GPIO connectors are bare pads.
- A few 10 kOhm resistors for the optional pull-ups described above, if the assembled circuit needs them.

Keep both badges USB-powered for this first test. Leave AD3 power supplies unconnected and share signal ground. Reuse the leads between UART and flash tests, or bring extra if leaving both setups connected.

## Sources

Pin mapping comes from the supplied `greycat.kicad_pcb` and RP2350 schematic. This build uses Raspberry Pi Pico SDK 2.3.1 and picotool 2.3.1. The custom board definition targets RP2350A with 16 MiB external flash; it does not inherit Pico 2 LED or power-control pin assignments.

- Pico SDK: https://github.com/raspberrypi/pico-sdk/tree/2.3.1
- Raspberry Pi hardware APIs: https://www.raspberrypi.com/documentation/pico-sdk/hardware.html
- RP2350 documentation: https://www.raspberrypi.com/documentation/microcontrollers/silicon.html
- Winbond W25Q128JV datasheet: https://www.winbond.com/resource-files/W25Q128JV%20RevM%2005132024%20Plus.pdf

## Actual flash clock

The board header contains PICO_FLASH_SPI_CLKDIV=4, but this RP2350 build does not enable PICO_EMBED_XIP_SETUP. Its custom boot2 setup is discarded from the linked application, leaving flash setup to the boot ROM. The earlier nominal 37.5 MHz statement was not established for the actual running image. Read the system clock and QMI timing/mode registers to verify them. See FIRMWARE_EXPLAINED.md.

To read the actual running setup, flash the current TARGET UF2, open TARGET's own USB serial console and send `clocks` followed by Enter. This is a USB-only facilitator command in `clock_diagnostics.c`; it does not print on the participant UART or change the system/flash clock settings.

It prints the SDK's system-frequency record, a hardware frequency-counter measurement relative to clk_ref, the live QMI flash divider, the calculated active SCK rate, read prefix/address/data lane widths, SDR/DTR and raw registers. SPI mode 0 is the fixed clock polarity/phase of the QMI memory-mapped interface; it is distinct from single/dual/quad transfer width. A disabled read-command prefix indicates a continuous-read format. The calculated SCK excludes idle gaps and is not an oscilloscope measurement.

Two startup hooks save raw clock-control and QMI registers immediately before and after the SDK's clock initialization. The command prints those snapshots alongside the current state. They do not observe earlier boot-ROM probing or temporary intermediate sources inside initialization. Changes in the register snapshots help narrow the cause of reset-only timing changes but do not by themselves prove the frequency of every captured pulse.

## What to test next

1. UART first: select UART lab (`mode uart`) and use test 1, probe GP4 / J6 pad 10 with the AD3, and decode the single byte. Press B to move through all three tests and record the actual settings/messages. See UART_LAB.md.
2. Verify two-badge UART in PuTTY: connect target TX to reader RX and common ground, set flow control to None, and verify baud/data/parity/stop settings all reach READER. Recover all three messages and save a transcript. Use STATUS after Ctrl+] for receiver diagnostics; reset READER to return to automatic bridge mode.
3. Flash extraction: hold the target MCU in reset, verify flash identity through the prepared harness, then obtain two matching region reads. Resolve the flash protocol/reset procedure if identity fails. A running badge's own QSPI trace is passive observation, not an external dump.
4. Save real wiring photos, UART traces/logs and the verified dump, then update the slide placeholders.

The core lesson is UART discovery and external flash acquisition. Detailed boot-ROM clock transitions are optional facilitator material, relevant when diagnosing the reader's bus mode rather than a required student exercise. The `clocks` command can be used once to record the setup; it need not become a separate investigation before the UART lesson is tested.

## Change the badge name

On the USB console, enter `name`, then enter a new name of 1-16 printable ASCII characters. An empty line cancels. The saved name appears on the Name screen and persists across reset and power loss. If the reserved flash sectors contain unknown data or a safe flash write fails, the name is changed for the current session only and the console reports that it will be lost on reset.

Set the Name screen font with `fontsize small` or `fontsize large`; `fontsize auto` restores the original sizing. Enter `fontsize` to show the current choice. Long names wrap onto multiple lines. The font setting is saved with the name and follows the same storage fallback.
