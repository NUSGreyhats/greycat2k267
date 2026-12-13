# UART lesson: two badges and PuTTY

Participants work in pairs, with one TARGET and one READER. Participants do not need an oscilloscope. The facilitator probes TARGET GP4 with the AD3 to demonstrate the waveform and shares it on the laptop/projector. Participants then use PuTTY to discover receive settings and recover each message.

## What USB does here

The badges have native USB serial, not an automatic USB-to-UART adapter. Opening TARGET USB directly would display its facilitator console and would bypass the UART exercise. Changing PuTTY settings on that console alone would not demonstrate decoding an electrical UART signal.

The revised READER implements the bridge: TARGET UART TX -> READER UART RX -> READER USB -> PuTTY. USB CDC settings from PuTTY reconfigure the reader's actual UART receiver. The target's transmitter settings remain fixed by its selected challenge. The firmware does not compare the settings and fake a result; it forwards bytes actually received by UART hardware and drops parity/framing-error bytes.

## Wire each pair

With power disconnected, connect:

- TARGET J6 pad 10 / GP4 / TX -> READER J6 pad 12 / GP5 / RX.
- TARGET J6 pad 3 or 4 / GND -> READER J6 pad 3 or 4 / GND.

Those two leads are enough for the receive-only exercise. Use pad numbers from the actual board, not a mirrored view. Each badge is powered by its own USB cable. Keep the 3.3 V rails separate.

Optional third lead: READER GP4 TX -> TARGET GP5 RX, if participants will type commands back into TARGET. It is not needed simply to recover transmitted messages.

## Prepare the images

Flash the combined greycat-target.uf2 from release/ to both badges. Start TARGET
normally, then choose UART lab from its OLED menu or type `mode uart`. Without
an OLED it starts directly in UART challenge 1. On the adapter badge, hold MODE+A+B during
power-on/reset and release all three to start the bidirectional bridge. It follows
PuTTY line settings automatically. You can also type `bridge` in the normal USB
console. The optional standalone greycat-reader.uf2 always boots into bridge mode.
Both images share the same reader tools. Ctrl+] or MODE leaves the bridge; on the
combined image this restores the normal badge console and previous application.
Use `reader` there for uppercase flash-reader commands; `EXIT` returns.

Identify the READER COM port by connecting it first and noting the port, then power TARGET. The target's own USB port is for facilitator commands such as status and clocks.

## Participant workflow

1. Open PuTTY, choose Serial and select the READER COM port.
2. Under Connection -> Serial, choose speed, data bits, parity and stop bits. Set flow control to None.
3. Wait for the repeated transmission. Wrong settings may give garbage, missing characters or no output.
4. Adjust the serial settings using Change Settings, or close/reopen the session with the new settings. The reader applies USB line-coding updates to its UART receiver.
5. Once a message is recovered, record the settings and message. Press TARGET button B / SW6 for the next challenge.

Bottom-left A / SW2 retransmits the current challenge. Bottom-right B / SW6 changes challenge. Top MODE / SW7 cycles LED pet (1 blink), Reaction (2), Memory (3), UART lab (4), Menu (5), then loops. Reset opens Menu when an OLED is detected, otherwise UART lab test 1. Select UART lab before starting the lesson. Stay in UART lab during the exercise; pressing MODE from there enters Menu.

## Facilitator challenge settings

The editable table is in uart_tests.c. Keep this answer section and source away from participants until the walkthrough.

1. 9600 baud, 8N1: single byte A, ASCII 0x41. It repeats without a newline. The data bits arrive as 1 0 0 0 0 0 1 0, least-significant bit first. Use this for the waveform explanation.
2. 38400 baud, 7E1: MEOW followed by CR/LF.
3. 115200 baud, 8O2: Now_I_Know_My_UART followed by CR/LF.

Messages repeat every two seconds. UART lab leaves both LEDs off; the OLED or USB status shows the test number. Menu uses the breathing effect. Target USB status reports the selected settings without automatically printing the answer.

8N1 means eight data bits, no parity, one stop bit. 7E1 means seven data bits, even parity, one stop bit. 8O2 means eight data bits, odd parity and two stop bits. RP2350 hardware UART supports 5-8 data bits, so 9E2 is not offered.

A real receiver does not necessarily reject every mismatched format. In particular, an 8O1 receiver can often receive an 8O2 transmitter: the extra stop bit looks like idle time. Some other mismatches also decode certain bytes correctly. Therefore a readable message alone does not uniquely prove every framing setting. Teach stop bits with the shared waveform and grade the reasoning rather than requiring artificial failure for every wrong setting.

## Facilitator AD3 demonstration

Probe TARGET GP4 / J6 pad 10. For the oscilloscope, use scope 1+ on GP4 and scope 1- on target ground. For logic decoding, use an AD3 digital input on GP4 plus shared ground. Keep capture pins as inputs and AD3 supplies disconnected. Capture the UART pin, not U6 flash CLK.

Explain idle HIGH, start LOW, data least-significant bit first, optional parity and stop HIGH. Start with A: distinguish its one-bit intervals from runs of repeated zeros. Baud is approximately 1 / bit time. Demonstrate the different frames with manual decoder settings; participants use the shared trace as evidence.

Nominal bit times: 104.17 microseconds at 9600; 26.04 at 38400; 8.68 at 115200. These are calculated, not measured badge results. Save actual traces and screenshots for the workshop.

## Reader diagnostics and flash access

Ctrl+] leaves bridge mode. On the combined badge, type `reader` in the normal console to open reader commands; the standalone image opens them directly. STATUS prints its current baud/framing, AUTO state and whether the requested settings are supported. ERRORS counts received parity/framing/break/overrun errors. AUTO followed by BRIDGE restores automatic PuTTY control after a manual override. Resetting READER also restores automatic bridge mode.

UART <baud> remains a facilitator override for the older Python helper and sets 8N1 manually; it disables automatic USB setting following until AUTO or a reader reset. Participants do not need this command. HELP, ARM, ID, READ and RELEASE remain available for the separate flash exercise.

Baud-rate-triggered BOOTSEL reset is disabled so choosing 1200 baud does not unexpectedly reboot the reader. Unsupported UART configurations such as 9 data bits, mark/space parity or 1.5 stop bits are reported and not passed through as a different format.

## Validation before class

Host tests and file verification do not replace physical wiring validation. On the exact Windows/PuTTY setup, verify that changing baud, data bits, parity and stop bits reaches the reader, compare STATUS to PuTTY, and recover all three known messages. Repeat after closing/reopening PuTTY and after resetting each badge. Check the optional return wire only if teaching interactive commands.

Flash-clock startup diagnostics are optional facilitator material. The UART lesson uses GP4 and does not require explaining the MCU's boot-ROM flash-clock transitions.

References: Pico SDK UART API https://www.raspberrypi.com/documentation/pico-sdk/hardware.html and PuTTY serial settings https://www.puttyssh.org/0.77/htmldoc/Chapter4.html

## Physical controls

Viewed from the button side with the triangle pointing up, top is MODE (SW7/GP21), bottom-left is A (SW2/GP19), bottom-right is B (SW6/GP20). The target pairs A with D4/GP1 and B with D3/GP29 so the LED pet and memory game follow the physical button sides. This swap is centralized in target.c set_eyes(); the reader LED mapping is unchanged. Verify both sides after flashing.

Game instructions and scores use TARGET's own USB COM port; see GAMES.md. Its controls banner prints on a terminal connection or the USB help command. TARGET ignores USB line-coding requests, so 115200/8N1 is a convenient terminal setting, not a baud rate that must be discovered. READER deliberately applies those same requests to its hardware UART, so the challenge settings do matter there.
