# Build from source

The editable application code is `target.c`, `reader.c`, `uart_tests.c`, `uart_tests.h`, `common.h` and `boards/greycat.h`. The optional OLED support for TARGET is in `oled/` (`oled.c`, `display.c`, `menu.c`, their headers and `font8x8.h`); it links `hardware_i2c` and `pico_multicore` into the target only. The OLED worker runs on core 1; everything else stays on core 0. Buzzer audio is in `audio/` (`audio.c`, `audio.h`, the generated `meow_samples.h` and its generator `wav_to_samples.py`); it links `hardware_dma`. `host/greycat.py` is the acquisition/console utility. `CMakeLists.txt` defines both images.

The experimental USB `say` command adds on-device formant synthesis in
`audio/speech.c` and `audio/speech.h`, using the vendored engine in
`audio/third_party/`. No recorded speech or host synthesizer is required. See
`audio/README.md` for the host synthesis tests and `audio/third_party/README.md`
for provenance and licensing.

## Dependencies

- Raspberry Pi Pico SDK 2.3.1, commit `079c6f39023649b154152db30f1d781e884879bc`.
- Its TinyUSB submodule, commit `86ad6e56c1700e85f1c5678607a762cfe3aa2f47`.
- Arm GCC for Cortex-M33. The actual compiler version is recorded in `release/build-manifest.json`; this combined build uses GNU Arm Embedded 10.3.1. `build.ps1` detects Arduino-Pico `pqt-gcc` by default, or accepts an explicit toolchain directory.
- CMake and Ninja. This release used CMake 4.5.1 and Ninja 1.13.2.
- Official Raspberry Pi picotool 2.3.1 for UF2 packaging and inspection.
- Python 3 for release verification. pyserial 3.5 is needed only for USB console/acquisition, not for compilation.

The prepared workspace already contains the SDK, TinyUSB, CMake, Ninja and picotool under its sibling `.tools` folder. `build.ps1` finds the installed Arduino-Pico compiler automatically. Run it from PowerShell:

```powershell
.\build.ps1
```

For another machine, obtain the dependencies and pass their paths explicitly:

```powershell
.\build.ps1 -SdkPath C:\dev\pico-sdk -ToolchainPath C:\dev\arm-gcc -CMake C:\dev\cmake\bin\cmake.exe -Ninja C:\dev\ninja.exe -Picotool C:\dev\picotool.exe
```

The source uses consistent formatting and explanatory comments, following the named-mode approach in the older Hackbadge firmware. `uart_tests.c` holds the editable UART lesson.

`clock_diagnostics.c` implements the target's USB-only `clocks` command. Its two runtime initialization hooks use priorities 00499 and 00501 around SDK 2.3.1's clock initialization at 00500. The hooks only save registers; USB printing and frequency counting occur later on command. Check those priorities when upgrading the SDK. The command reports live QMI memory-window-0 read settings, rather than the reader application's separate software SPI bus.

The script configures the custom GreyCat board, compiles both applications, packages each ELF into RP2350 Arm Secure UF2 with the picotool absolute-block workaround, inspects metadata and runs `verify_release.py`. That check compares the UF2 application bytes to the compiled binaries and confirms the training record is present. It writes hashes and the current exercise offset to `release/build-manifest.json`.

The SDK's picotool integration is disabled during compilation so packaging uses the explicitly selected official executable. USB stdio is enabled and UART stdio is disabled; the application owns UART1 directly. No Pico 2 LED, VSYS-monitor or power-control defaults are inherited.

To run the synthetic capture protocol checks:

```powershell
python -m unittest discover -s host -v
```

These synthetic checks do not establish external flash bus ownership during
target reset. `README.md` lists the remaining bench checks.

## Files in the source package

The ZIP includes all authored application/host source, build scripts, instructions, UF2 images, release hashes and dependency notices. The SDK, compiler and build-tool binaries are separate dependencies and are not included in the ZIP. Upstream SDK source is available at https://github.com/raspberrypi/pico-sdk/tree/2.3.1 and TinyUSB at https://github.com/hathach/tinyusb/tree/86ad6e56c1700e85f1c5678607a762cfe3aa2f47.

## PuTTY UART settings

In bridge mode, the shared reader module polls TinyUSB CDC line coding and
applies baud, data bits, N/E/O parity and one/two stop bits to UART1. The combined
badge enters it through the `bridge` console command; the standalone reader
starts there. Ctrl+] opens the normal badge console or standalone reader commands.
PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=0 prevents selecting 1200 baud from triggering
BOOTSEL. UART lab keeps its own fixed challenge transmitter settings.

## Combined reader implementation and tests

`reader_tools.c` / `reader_tools.h` contain the UART IRQ queues, USB bridge,
reader command parser, and incremental flash acquisition state machine. Both
images link this module. The combined badge dispatches USB exclusively to the
selected owner; the standalone reader is a small startup/command-mode wrapper.
Core 1 continues OLED transfers, while core 0 handles the tools. USB FIFO calls
briefly mask core-0 interrupts to exclude the SDK's TinyUSB background task.

From the repository root, run the host hardware-model checks with GCC:

```powershell
gcc -std=c11 -O2 -Wall -Wextra -Werror firmware/tests/test_reader_tools.c -o "$env:TEMP/test-reader-tools.exe"
& "$env:TEMP/test-reader-tools.exe"
python -m unittest discover -s firmware/host -v
```

The model covers pin release on entry, byte preservation, UART framing, queue
backpressure/overruns, Ctrl+] and CRLF transitions, flash ranges/identity, CRC,
USB stalls, read cancellation, and SPI release. It does not model electrical
wiring or emulate the target's flash bus mode.

An optional bench-only compile definition `READER_TOOLS_LOOPBACK_TEST` enables
UART1's internal hardware loopback when bridging. It tests the actual UART FIFOs,
interrupts and USB transport without a loopback wire; it does not verify external
TX/RX pin wiring. Never distribute this test image. `verify_release.py` rejects
CMake caches containing this definition and records the actual compiler version.

Run the on-device loopback bench check on that test image with:

```powershell
python firmware/tests/bench_bridge.py --port COM19 --loopback-image
```

On 13 December 2026, the connected badge passed 55,064 bytes across 9600/8N1,
38400/7E1, 115200/8O2 and 1000000/8N1, with zero UART errors or queue drops.
The OLED reported zero failed frames and UART lab settings were restored after
each bridge exit. This internal loopback result does not verify external wiring,
physical button operation, or external flash extraction.


## Menu selection checks

The OLED worker reports completion of its initial probe. Normal startup waits
at most 500 ms, then starts in Name regardless of the result. Menu is available
only while an OLED is detected; disconnecting it from Menu returns to Name.
The menu returns one-shot
application actions to the main loop, which performs the same transitions as the
console commands.

Run the menu model from the repository root:

```powershell
gcc -std=c11 -O2 -Wall -Wextra -Werror firmware/led_effects.c firmware/tests/test_menu.c -o "$env:TEMP/test-menu.exe"
& "$env:TEMP/test-menu.exe"
```

It covers the application launch actions, the Name/Pong/Image/SpamGame/Rotate menu
events with single consumption, wraparound/scrolling, portrait/landscape label
bounds, and half-second Pong LED alternation.
Animation checks cover frame deadlines, wraparound, delayed updates, replay,
and centred drawing in both orientations. See `oled/assets/README.md` to
regenerate the Image menu's preconverted GIF frames; no runtime decoder is used.


## LED effects

The OLED menu lists Name, LED pet, Reaction, Memory, UART lab, Image, SpamGame, Pong and
Rotate. MODE cycles Name, the four applications, Image, then Menu when OLED is present.
`led_effects.c` contains the independent pet latches and nonblocking timing
calculations, including the idle UART/reaction/memory patterns. LED pet lights
held eyes immediately and waits one second before toggling a latch; meow gestures
and buttons held during entry are suppressed until release. Menu uses hardware PWM
on both LED pins for a smooth 1 s breath, except while Pong alternates the eyes.
UART lab keeps both eyes on; idle Memory breathes one randomly chosen eye per
cycle. Image alternates eyes every 100 ms while repeating "six seven". Steady LED output reclaims the pins as
GPIO, keeping reaction/memory games and reader indicators independent of PWM.
Pong alternates the physical left/right eyes every 500 ms; Menu breathing resumes
on exit or the result screen.
The LED PWM slices are distinct from the GP25 audio PWM slice.

```powershell
gcc -std=c11 -O2 -Wall -Wextra -Werror firmware/led_effects.c firmware/tests/test_led_effects.c -o "$env:TEMP/test-led-effects.exe"
& "$env:TEMP/test-led-effects.exe"
```

Name storage uses two reserved 4 KiB sectors at flash offsets 0x800000 and 0x801000, between the firmware and legacy high-flash data. Writes coordinate with the OLED worker through `flash_safe_execute`, verify the new record, and refuse to overwrite unknown sector contents. The release verifier checks that the image does not overlap the reserved range.
