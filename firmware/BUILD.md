# Build from source

The editable application code is `target.c`, `reader.c`, `uart_tests.c`, `uart_tests.h`, `common.h` and `boards/greycat.h`. The optional OLED support for TARGET is in `oled/` (`oled.c`, `display.c`, `menu.c`, their headers and `font8x8.h`); it links `hardware_i2c` and `pico_multicore` into the target only. The OLED worker runs on core 1; everything else stays on core 0. Buzzer audio is in `audio/` (`audio.c`, `audio.h`, the generated `meow_samples.h` and its generator `wav_to_samples.py`); it links `hardware_dma`. `host/greycat.py` is the acquisition/console utility. `CMakeLists.txt` defines both images.

## Dependencies

- Raspberry Pi Pico SDK 2.3.1, commit `079c6f39023649b154152db30f1d781e884879bc`.
- Its TinyUSB submodule, commit `86ad6e56c1700e85f1c5678607a762cfe3aa2f47`.
- Arm GCC for Cortex-M33. This release used the installed Arduino-Pico `pqt-gcc` package 5.0.0-9576866, GCC 16.1.0.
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

`clock_diagnostics.c` implements the target's USB-only `clocks` command. Its two runtime initialization hooks use priorities 00499 and 00501 around SDK 2.3.1's clock initialization at 00500. The hooks only save registers; USB printing and frequency counting occur later on command. Check those priorities when upgrading the SDK. The command reports live QMI memory-window-0 read settings, rather than the reader application's unrelated SPI1 settings.

The script configures the custom GreyCat board, compiles both applications, packages each ELF into RP2350 Arm Secure UF2 with the picotool absolute-block workaround, inspects metadata and runs `verify_release.py`. That check compares the UF2 application bytes to the compiled binaries and confirms the training record is present. It writes hashes and the current exercise offset to `release/build-manifest.json`.

The SDK's picotool integration is disabled during compilation so packaging uses the explicitly selected official executable. USB stdio is enabled and UART stdio is disabled; the application owns UART1 directly. No Pico 2 LED, VSYS-monitor or power-control defaults are inherited.

To run the synthetic capture protocol checks:

```powershell
python -m unittest discover -s host -v
```

These checks do not test the physical badges or establish external flash bus ownership during target reset. `README.md` lists the remaining bench checks.

## Files in the source package

The ZIP includes all authored application/host source, build scripts, instructions, UF2 images, release hashes and dependency notices. The SDK, compiler and build-tool binaries are separate dependencies and are not included in the ZIP. Upstream SDK source is available at https://github.com/raspberrypi/pico-sdk/tree/2.3.1 and TinyUSB at https://github.com/hathach/tinyusb/tree/86ad6e56c1700e85f1c5678607a762cfe3aa2f47.

## PuTTY UART settings

The reader polls TinyUSB CDC line coding in its main loop and applies baud, data bits, N/E/O parity and one/two stop bits to UART1. It starts in bridge mode. Ctrl+] opens the facilitator console. PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=0 prevents a student selecting 1200 baud from triggering BOOTSEL. The target table fixes each transmitter configuration independently, so PuTTY configures the receiver rather than changing the answer.
