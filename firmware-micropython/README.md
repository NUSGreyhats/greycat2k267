# GreyCat MicroPython OLED demo (backup)

These files were copied unchanged from a GreyCat badge running MicroPython, on 13 December 2026. The badge was on COM8 and the copy was made with `mpremote cp`. The SHA-256 of each copy matched a hash computed on the badge:

| File | Bytes | SHA-256 |
|------|-------|---------|
| `main.py` | 14972 | `233352c1002b288cd430a2bacbc8b712b2d5cc81a45566c550485c9bd17c94a8` |
| `ssd1306.py` | 5084 | `58c76a8d61f343fa2218d6a4c80523f775790d81195e20e8e9bf526c460d754d` |

`ssd1306.py` is the standard MicroPython SSD1306 driver from `micropython-lib`. `main.py` is the GreyCat app.

This is separate from the C workshop firmware in `../firmware/`. Flashing a workshop UF2 erases the MicroPython install and these files.

## MicroPython build on the badge

As reported by `sys.implementation` and `os.uname()`:

| Field | Value |
|-------|-------|
| Version | MicroPython v1.29.0, build date 2026-08-24 |
| Board build | `WAVESHARE_RP2350B_CORE` (machine: "Waveshare RP2350B Core with RP2350") |
| Toolchain | GNU 16.1.0, MinSizeRel |
| `_mpy` | 7942 |
| Threading | `_thread` available (reported as `unsafe`, i.e. no GIL) |

Official builds for this board are at https://micropython.org/download/WAVESHARE_RP2350B_CORE/. Pick the v1.29.0 release.

**This build was made for a different chip.** GreyCat uses an RP2350A (QFN-60), and this build targets Waveshare's RP2350B board. The demo runs because every GPIO it uses also exists on the RP2350A. However, the build's board pin names, flash size and default pins are not GreyCat's. A GreyCat-specific board definition, or the generic `RPI_PICO2` build, would be a cleaner choice. Test it on the badge before switching.

## Installing

1. Hold SW9 USB_BOOT while plugging in USB, then copy the MicroPython `.uf2` onto the bootloader drive.
2. Copy the files to the badge:

```powershell
python -m pip install mpremote
mpremote connect COM8 cp firmware-micropython/ssd1306.py firmware-micropython/main.py :
mpremote connect COM8 reset
```

Use the badge's actual COM port. `main.py` runs automatically at boot. To get back to the REPL, connect with `mpremote connect COM8 repl` and press Ctrl+C.

## Hardware used by `main.py`

| Function | Pin | Notes |
|----------|-----|-------|
| OLED SDA / SCL | GP26 / GP27 | I2C1, 300 kHz, SSD1306 128x64 at 0x3C |
| Up | GP20 (SW6) | active low |
| Down | GP19 (SW2) | active low |
| Select | GP21 (SW7) | active low |
| LED D3 | GP29 | |
| LED D4 | GP1 | |

The button and LED pins match `../firmware/common.h`.

## What it does

- Shows a welcome screen ("Hello I'm GreyCat"). Select opens the menu.
- Menu items:
  - toggle D3
  - toggle D4
  - Pong against a simple computer player, first to 5; hold Up+Down to quit
  - Rotate, which switches between portrait and landscape
  - Image, a smiley face
- The second core sends the framebuffer to the OLED in a continuous loop. If there's an I2C error, it prints an I2C scan and the main loop stops.
- The screen is drawn in portrait (64x128) and rotated onto the 128x64 panel one pixel at a time.

## Dumping another GreyCat's flash (`spi_dump.py`)

`spi_dump.py` runs on the PC. It uses this MicroPython badge as a read-only SPI reader for the W25Q128JV flash (U6) on a second GreyCat. It was tested on 13 December 2026, and two full reads of the first 256 KiB matched byte for byte.

Wiring (U6 pin -> reader GPIO, verified on the bench):

| U6 pin | Signal | Reader GPIO |
|---|---|---|
| 1 | CS# | GP5 |
| 2 | DO | GP4 |
| 3 | WP# / IO2 | GP3 (driven high) |
| 5 | DI / IO0 | GP6 |
| 6 | CLK | **GP8** |
| 7 | HOLD# / IO3 | **GP7** (driven high) |
| 4 / 8 | GND / VCC | not driven; join the two boards' GND with a wire |

1. Power the target GreyCat from its own USB cable and connect GND between the two boards.
2. Hold the target in reset for the whole read. Either hold SW10, or tie RUN (SW10 pad 1) to GND. RUN has no other external connections on this PCB.
3. Run the dump:

```powershell
python firmware-micropython/spi_dump.py COM8 0 0x40000 firmware-micropython/captures/dump-a.bin
python firmware-micropython/spi_dump.py COM8 0 0x40000 firmware-micropython/captures/dump-b.bin
certutil -hashfile firmware-micropython\captures\dump-a.bin SHA256
certutil -hashfile firmware-micropython\captures\dump-b.bin SHA256
```

Only trust a dump if two full reads have the same SHA-256.

Notes:
- **Speed:** the default is 100 kHz, about 43 s per 256 KiB. At 250 kHz and 1 MHz the bench leads gave bit errors.
- **Continuous-read mode:** after the target has run, its flash stays in quad continuous-read mode even when the RP2350 is reset. The script sends the exit sequence (IO0–IO3 high for 16 clocks) and a soft reset (66h/99h) before reading.
- **Safety checks:** the script stops if the ID is not `EF4018` or if CS/CLK are toggling, which means the target isn't in reset. It never sends write-enable, program or erase commands.
- **What the per-chunk check misses:** if the target briefly leaves reset, a whole block can read as all `FF` twice in a row and still pass. That's why you compare two full dumps.
- **Rest of the badge:** running the script interrupts `main.py` on the reader badge. Press RESET afterwards to restart the OLED app.

## Known issues (not yet tested on the badge)

- **No button pull-ups enabled.** The buttons are set up as `Pin.IN` without pull-ups, while the C firmware enables the chip's internal pull-ups. If the PCB has no pull-up resistors on these buttons, they will read randomly. Use `Pin.PULL_UP` if needed.
- **Weak I2C pull-ups.** Only the chip's internal pull-ups (about 50 kOhm) are on SDA/SCL, which is marginal at 300 kHz unless the OLED module has its own.
- **Screen tearing in portrait.** In portrait mode, the main loop writes the framebuffer without a lock while the second core is sending it.
- **Slow Pong.** The pixel-by-pixel rotation is slow in Python, so Pong probably runs slower than its 40 ms frame interval.
