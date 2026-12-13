# What runs on GreyCat

## Hardware

U7 is the RP2350 microcontroller: it executes instructions and controls the pins. U6 is a separate Winbond W25Q128JVSIQ flash chip with 16 MiB of persistent storage. The RP2350 also has 520 KiB of internal SRAM for temporary working data. SRAM contents are lost when power is removed; the program in flash survives.

Having an RP2350 identifies the hardware. It does not tell us whether the board has a native C application, CircuitPython, MicroPython or some other compatible firmware installed.

## Pico SDK

The Pico SDK is Raspberry Pi's C/C++ development kit. We write source code on the laptop and compile/link it with the SDK into machine instructions for the RP2350. The SDK provides functions for GPIO, UART, SPI, USB and other hardware.

The SDK itself is not an operating system installed as a separate service. The required SDK routines become part of the compiled application. Our application starts at boot and runs a main loop, using hardware interrupts where the SDK needs them. There is no Linux kernel, shell or Python interpreter in this build. This is commonly called bare-metal firmware.

## CircuitPython

CircuitPython is firmware containing a Python interpreter and hardware libraries. You install a compatible CircuitPython build, then normally edit a file such as `code.py` on its CIRCUITPY drive. At boot, the interpreter runs that Python application.

In that arrangement flash stores the interpreter firmware and a filesystem containing Python code/libraries/data. CircuitPython is convenient for live editing; native C gives us direct control over this lab's USB/UART/SPI behavior. Either approach needs a build/pin mapping compatible with the actual board. A UF2 extension alone does not establish compatibility.

Our supplied images do not contain CircuitPython. The Python utility in `host/greycat.py` runs on the laptop, not on either badge.

## Linux

Linux is an operating-system kernel normally used with a userspace containing programs, libraries and filesystems. A conventional Linux-based Raspberry Pi computer is a different device class from an RP2350 badge. This firmware does not run Linux. Experimental ports or emulation are separate projects, not part of this workshop.

## In flash and flashing

In flash means bytes are stored in U6 and persist after power-off. Flashing means erasing/programming flash sectors to install those bytes.

For our native target application, U6 contains boot metadata/startup code, compiled machine instructions, constant strings, the UART test messages and the deliberate flash exercise record. A dump contains raw bytes; it is not automatically a filesystem. A hex editor can find plain text even when the surrounding bytes are machine code.

The RP2350 boot ROM is permanent code inside the chip. During normal boot it locates the application in external flash and starts it. In the current RP2350 build, the boot ROM selects the flash access setup. Custom SDK XIP setup is not enabled. Therefore the board header's divider of 4 does not establish the actual running flash clock, and the selected boot2 source alone does not prove that Quad I/O is active. Code is fetched through the flash interface/cache, while writable state such as game scores lives in SRAM. Code that is linked to run from RAM is copied there during startup as needed.

The UF2 is the laptop-side installation file containing addressed program blocks. It is not an operating system or a Python script. Copying it to the ROM USB bootloader drive programs those blocks into U6. The bootloader drive is distinct from CircuitPython's CIRCUITPY application drive.

## Current prepared software

- TARGET: native C application built with Pico SDK 2.3.1. It provides three UART tests, the flash-discovery record, LED/button games, a menu with Pong, and optional SSD1306 OLED screens (`oled/`). The display is optional: without one, TARGET behaves the same.
- READER: another native C application built with the same SDK. It provides a configurable UART-to-USB bridge and read-only external SPI flash commands.
- Laptop: Python capture utility, serial terminal and AD3 WaveForms.

These describe the prepared files. The assistant has not flashed or inspected the currently running programs on the two physical badges, so their installed firmware is not established by the files on the laptop.

## References

- RP2350 hardware: https://www.raspberrypi.com/products/rp2350/
- Pico SDK: https://www.raspberrypi.com/documentation/pico-sdk/hardware.html
- CircuitPython code.py workflow: https://learn.adafruit.com/adafruit-metro-rp2350/creating-and-editing-code
- Pico microcontroller programming and Linux distinction: https://www.raspberrypi.com/documentation/microcontrollers/pico-series.html

## Flash clock correction

The previously quoted 37.5 MHz was an inference from 150 MHz system clock divided by the board-header value 4. On RP2350, custom SDK flash setup requires PICO_EMBED_XIP_SETUP, which this build does not enable. Inspection of the linked target confirms that its custom boot2 section is discarded. The actual boot-ROM-selected flash mode/divider must be read from the running QMI registers. Startup also changes clock sources, so a reset-only change in observed SCK is consistent with startup phases; the exact measured rates are not established by source arithmetic alone.

The current TARGET now supports `clocks` on its USB serial console. It reports the live configuration, hardware-counted system frequency, and saved register snapshots around SDK clock initialization. It cannot recover the boot-ROM waveform history, so the AD3 remains necessary to correlate register settings with the reset capture.
