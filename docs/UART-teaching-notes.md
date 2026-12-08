# UART teaching notes

The slides keep the short version. These are the details to explain while showing the badge and traces.

## What participants do

Work in pairs minimally. One target badge, one reader badge. Start with 9600/8N1 as the guided wiring test, then work out the other two configurations from the shared traces and recover their messages in PuTTY.

They do not need an oscilloscope. You capture TARGET GP4 with the AD3 and share the trace. They need a data cable for each badge, target TX to reader RX, and a common ground. Use a third signal wire only if teaching commands back to the target.

Use the reader's COM port for the UART exercises. Opening the target's USB console bypasses the physical UART and reveals facilitator information.

## Buttons and eyes

All left/right directions below are from the component/button side, USB at the top. Looking at the cat face reverses them.

- Top MODE: SW7, GP21.
- Bottom-left A: SW2, GP19.
- Bottom-right B: SW6, GP20.
- A-side eye: D4, GP1.
- B-side eye: D3, GP29.

Press MODE and count the flashes. That count announces the mode you just entered:

- 1 blink: LED pet.
- 2 blinks: UART lab.
- 3 blinks: Reaction game.
- 4 blinks: Memory game.

Reset starts directly in UART lab test 1, without a blink announcement. Pressing MODE from there enters Reaction, with 3 blinks. Continue around the loop to return to UART lab.

In UART lab, A repeats and B changes test. The target also transmits automatically every 2 seconds. Steady eye state is separate from the mode announcement: test 1 both off, test 2 left on, test 3 right on.

## Find the UART pins

Show RP2350 datasheet PDF page 18, printed page 17, Table 3. Read across GPIO4 and GPIO5 to alternate function F2: UART1 TX and UART1 RX.

The table gives possible functions. The firmware selects the UART function; it does not activate every function in the row at once. GPIO number is different from physical chip pin number. UART1 is an internal peripheral, not a header number.

J6 exposes GP4 and GP5. GP4 is J6 pad 10 and GP5 is J6 pad 12. Pads 3/4 are GND. Use the silkscreen and checked board view; do not infer pad numbering from a mirrored photo.

With power off, connect TARGET GP4 TX to READER GP5 RX and GND to GND. Power each badge by USB. Leave their 3.3 V rails separate. For optional two-way interaction, reader GP4 TX goes to target GP5 RX.

These are 3.3 V logic signals. A 3.3 V power wire is not the UART signal. Do not assume a board uses these levels simply because another device did; RS-232 electrical levels are different.

## UART versus USB

UART is useful for debug logs because it is simple and needs little hardware/software. A target can expose TX/RX pads without implementing a USB device. USB is convenient for a PC but needs a USB controller, a software stack and device enumeration. Our RP2350 supports both; the application chooses the output path.

The reader receives UART bytes in hardware, then forwards those bytes to its native USB CDC interface. It does not print the electrical bits as a stream of the characters 0 and 1. Think of the bridge as doing the UART function of a WCH-LinkE; WCH-LinkE has other debug/programming functions too.

USB CDC means Communications Device Class. The USB serial interface appears as a COM port. On the PC, Windows handles USB packets and presents their data as a serial byte stream. PuTTY or Arduino Serial Monitor opens that stream; it does not decode the USB electrical signal.

For target game scores: C printf -> SDK/TinyUSB -> RP2350 USB controller -> USB packets -> Windows USB serial driver -> terminal text. USB has its own negotiated timing and packet format. Select the correct target COM port. 115200/8N1 is a conventional terminal setting, but this target firmware ignores USB line-coding settings.

For the reader: PuTTY setting -> Windows -> USB CDC line-coding request -> reader firmware -> UART1 baud/format registers. Our reader implements this deliberately. PuTTY knows the COM port and requested settings; it does not know UART1 or GPIO4/5. The reader firmware chooses them. The USB link itself does not start travelling at 9600 bit/s when you choose 9600.

## Small UART details to teach

- Asynchronous means no shared clock wire. Both chips still have internal clocks.
- Idle is HIGH. A normal start bit is LOW for one bit period.
- Use a falling edge after idle as a candidate start anchor. Not every falling edge starts a frame.
- Draw equal bit cells. Read the stable middle of each cell, not the transition.
- If the start edge is t0 and a bit takes T, the first data bit centre is t0 + 1.5T. Later data centres are one T apart.
- Data goes least significant bit first: d0, d1, and so on.
- To write conventional binary, reverse only the data bits into d7...d0 or d6...d0. Exclude start, parity and stop.
- A long flat LOW/HIGH can contain several equal bits. Bits do not require transitions.
- Narrow ringing spikes near transitions are not additional bit cells.
- Baud is symbols per second, not transitions per second and not the receiver's oversampling frequency.
- For binary UART, one symbol carries one bit, so baud equals line bit rate.
- Estimate T using several intervals that fit integer multiples of a candidate bit time. The shortest observed interval might still cover multiple bits.
- 9600 baud means T is about 104.17 microseconds; 38400 means 26.04; 115200 means 8.68.
- A frame has start, data, optional parity and stop. Eight data bits does not mean eight total frame bits.
- Even parity makes the total number of 1s in data plus parity even. Odd parity makes it odd. Do not count start or stop bits.
- Parity detects an odd number of flipped covered bits, misses even numbers, and does not correct errors.
- Stop is HIGH for the agreed duration. It can merge with HIGH data/parity or later idle, so a boundary may have no edge.
- A frame is not the same as a whole message. A string contains multiple character frames.
- ASCII maps numbers to characters; UART framing only delivers the numbers. Not every received byte is printable text.
- CR/LF are actual transmitted control characters. The A test has neither; repeated As accumulate on one line.
- Both UART ends need matching settings and a shared voltage reference. Each start bit allows fresh timing alignment.
- Wrong settings can give junk, partial output, or nothing. Our reader discards parity/framing-error bytes.
- Old text stays on screen after changing settings. Judge the next transmission.
- Transmission is deterministic. Inferring its configuration from limited evidence can be ambiguous.
- Form a hypothesis, then check several frames, parity and plausible text. One character is weak evidence.
- 7E1 and 8N1 both occupy 10 bit cells. The putative parity bit could instead be an eighth data bit.
- One stop bit plus idle can look like two stop bits. An 8O1 receiver can often read an 8O2 sender, so readable text alone cannot prove two stops.
- RP2350 hardware UART supports 5–8 data bits; we are not offering 9E2.

## Baud and payload rate

With M distinguishable symbols and an ideal uncoded mapping, bit rate is baud times log2(M). Four levels can carry two bits per symbol, so 9600 baud could carry 19200 line bits/s. This general example is not the binary UART signal on these pins. The correction is that bit rate can exceed baud, not the other way around in that example.

Payload is lower than line bit rate. Continuous 9600/8N1 uses 1 start + 8 data + 1 stop = 10 line bits per character. That permits 960 characters/s or 7680 data bits/s, before message gaps. Our firmware deliberately waits between messages.

## Guided decode: A

9600, 8N1. Start 0; data in arrival order 1 0 0 0 0 0 1 0; stop 1.

Write data as d7...d0: 01000001 = 0x41 = A. The one character frame takes about 1.0417 ms. In the supplied trace, the first falling edge is around -0.104 ms; the final HIGH stop starts around 0.833 ms.

In PuTTY select Serial and the reader COM port, speed 9600, data bits 8, parity None, stop bits 1, flow control None. Confirm A appears before moving on.

## Exercise answers

Test 2 is 38400, 7E1, MEOW followed by CR/LF. Each frame has 10 cells and takes about 260.42 microseconds.

For M: start 0; data 1 0 1 1 0 0 1; parity 0; stop 1. Conventional binary 1001101 is 0x4D. Four 1s already gives even parity, so parity is 0.

M alone also fits 8N1 because its parity cell is 0. E has data 1 0 1 0 0 0 1, which has three 1s, so even parity is 1. Treating that parity as d7 gives 0xC5 rather than ASCII E. O and W also require parity 1. Checking the whole word gives better evidence for 7E1.

Test 3 is 115200, 8O2, Now_I_Know_My_UART followed by CR/LF. Each frame has 12 cells and takes about 104.17 microseconds.

The first character is N: start 0; data 0 1 1 1 0 0 1 0; parity 1; stops 1 1. Conventional binary 01001110 is 0x4E. Four data 1s requires odd parity 1. The start and d0 are both LOW, so they merge; parity and the stops are all HIGH and also merge. Explain the stop-bit ambiguity rather than claiming two stops are always uniquely identifiable.

## Change PuTTY without restarting

Right-click the title bar, choose Change Settings, then Connection -> Serial. Change speed/data/parity/stop, leave flow control None, and Apply. Wait for the next repeated message or press target A.

If stuck, Ctrl+] opens the reader command console. STATUS reports the actual receiver configuration. AUTO then BRIDGE, or resetting the reader, restores automatic USB setting following after a manual override.

## Games at the end

Use the target's own USB port for the games. The banner and help command list the controls. A terminal that does not assert DTR may need help followed by Enter to request them. In Arduino Serial Monitor, enable a newline/CR line ending when sending commands.

LED pet: the cat winks left then right every 4 seconds. Hold A or B to light the matching eye. No score.

Reaction: enter with 3 blinks. Press A, wait 1.5 to just under 4 seconds, then press B when both eyes light. Early B loses. After 10 seconds without reacting it times out. The console reports milliseconds and best time. A retries. Best time is held in RAM, not flash. The 25 ms debounce contributes to measured time; this is a game, not a calibrated measurement.

Memory: enter with 4 blinks. Press A, watch the sequence, then repeat it using A=left and B=right. Release between presses. Every correct round adds one flash. A wrong press or both buttons together ends the game, and the console reports completed rounds. A restarts. Maximum is 32 rounds. MODE leaves either game.

The buzzer remains undriven. No OLED is fitted. The numerical results need a laptop terminal; the LEDs provide the play signals.

## What still needs bench checking

The new mode order and USB banner compile and are file-verified, but have not been tested on a badge by the assistant. Reflash the updated target, open/reopen its console, check the banner, count all four mode announcements, then play one reaction and memory round. Confirm the UART challenges still work through the reader.

Your supplied traces and PuTTY screenshots are real evidence of the earlier challenge messages. They do not show terminal settings or establish that this newly rebuilt image has been flashed.

The flash lesson still needs its tested harness photo, actual chip identity/read log and matching saved dumps. The source deck's flash placeholders are retained. Do not call the external flash acquisition verified until those checks pass.

## Sources

- Local firmware: target.c, reader.c, common.h, uart_tests.c and GAMES.md.
- RP2350 DS-4, PDF page 18 / printed 17: https://datasheets.raspberrypi.com/rp2350/rp2350-datasheet.pdf
- Pico SDK hardware UART API: https://www.raspberrypi.com/documentation/pico-sdk/hardware.html
- PuTTY manual: https://the.earth.li/~sgtatham/putty/latest/htmldoc/Chapter3.html
- Official WCH-Link reference photo/manual: https://www.wch.cn/uploads/file/20240829/1724894517211808.pdf
- Your supplied badge photos, UART captures and PuTTY results.
