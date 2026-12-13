# Facilitator answers

These are deliberate exercise values, not real credentials. Keep this file separate from participant hints if you want participants to discover the result.

- Flash marker: `GREYCAT_LAB_V1`.
- Unlock value: `CATNIP-2026`.
- UART command after recovery: `unlock CATNIP-2026`.
- Stored flag: `AYCEP{external_flash_is_not_a_vault}`.
- The final build's exact record offset is recorded in `release/build-manifest.json`.

The target accepts commands on both USB and physical UART. For the lesson, participants should connect to the reader's USB serial port and traverse the crossed UART wires. Use the target's direct USB serial console to diagnose issues or rehearse, while explaining that it bypasses the UART wiring exercise.

Flashing the UF2 programs the included application blocks. It does not guarantee the rest of the 16 MiB flash is erased. A full chip dump may contain old firmware/data outside the newly flashed range. Review captures before distributing them.

The games and firmware are preparation work. Successful compilation, file inspection and synthetic protocol tests are not evidence that the physical setup works.

## UART exercises

See `UART_LAB.md` for the three test messages, baud rates, expected bit times, controls and real AD3 capture steps. Select UART lab from the startup OLED menu or type `mode uart`; without an OLED the target starts in test 1 at 9600 baud. READER now boots into bridge mode and automatically follows PuTTY USB CDC settings. Participants set baud/data/parity/stop bits in PuTTY, with flow control None. The older UART <baud> command is an optional manual 8N1 override; AUTO or reader reset restores automatic following. Neither prepared image has been physically tested by the assistant.
