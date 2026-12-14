"""GreyCat workshop: USB UART bridge and verified read-only flash acquisition."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import time
import zlib


def strip_console_prompt(text):
    while text.startswith("> "):
        text = text[2:]
    return text.strip()


def line(port):
    data = port.readline()
    if not data.endswith(b"\n"):
        raise RuntimeError("Reader timed out or returned an incomplete line. Check USB, reset and wiring.")
    return strip_console_prompt(data.decode("ascii"))


def request(port, command):
    port.write(command.encode("ascii") + b"\n")
    port.flush()
    response = line(port)
    if response == command:  # Human consoles echo commands by default.
        response = line(port)
    return response


def configure_reader_uart(port, baud):
    """Configure the reader's physical UART, independently of USB CDC."""
    if not 300 <= baud <= 1000000:
        raise ValueError("UART baud must be between 300 and 1000000")
    response = request(port, f"UART {baud}")
    if response != f"OK UART {baud} 8N1":
        raise RuntimeError(f"UART configuration rejected: {response}")


def enter_reader_commands(port):
    """Select tools on a combined badge, or recover a standalone reader."""
    port.write(b"\x1d\nreader\n")
    port.flush()
    for _ in range(64):
        raw = port.readline()
        if not raw.endswith(b"\n"):
            raise RuntimeError("Reader command handshake timed out")
        # A bridge may have delivered arbitrary binary immediately before escape.
        reply = strip_console_prompt(raw.decode("ascii", "replace"))
        if reply in ("OK READER", "ERR unknown; HELP"):
            break  # Legacy standalone readers do not know the reader selector.
        if reply.startswith("ERR") or reply.startswith("Unknown command"):
            raise RuntimeError(f"Cannot enter reader tools: {reply}")
    else:
        raise RuntimeError("No reader command acknowledgement")
    identity = request(port, "STATUS")
    if not re.match(r"^READER 1\.(?:0|1) ", identity):
        raise RuntimeError(f"This is not the expected reader: {identity}")
    return identity


def acquire(port, offset, length):
    first = request(port, f"READ {offset} {length}")
    if first != f"BEGIN {offset:08X} {length}":
        raise RuntimeError(f"Read rejected: {first}")
    result = bytearray()
    while len(result) < length:
        row = line(port)
        match = re.fullmatch(r"@([0-9A-F]{8}) ([0-9A-F]{2,64})", row)
        if not match or int(match[1], 16) != offset + len(result):
            raise RuntimeError(f"Missing, reordered or invalid data at byte {len(result)}: {row!r}")
        data = bytes.fromhex(match[2])
        if len(result) + len(data) > length:
            raise RuntimeError("Reader sent more bytes than requested")
        result.extend(data)
    last = line(port)
    expected = f"END {zlib.crc32(result):08X}"
    if last != expected:
        raise RuntimeError(f"CRC mismatch or incomplete acquisition: {last!r}, expected {expected}")
    return bytes(result)


def main():
    import serial
    from serial.tools import list_ports, miniterm

    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--port", help="Reader USB serial port, e.g. COM7")
    sub = p.add_subparsers(dest="command")
    sub.add_parser("ports")
    sub.add_parser("status")
    uart_parser = sub.add_parser("uart")
    uart_parser.add_argument("--baud", type=int, default=115200,
                             help="Physical target UART baud, determined from its waveform")
    dump = sub.add_parser("dump")
    dump.add_argument("--passes", type=int, choices=(1, 2), default=2,
                      help="2 = read twice and compare (default); 1 = single CRC-checked pass, about twice as fast")
    dump.add_argument("--clock", type=int, default=0, help="Flash SPI clock in Hz (5000-100000); 0 keeps the reader default")
    dump.add_argument("--offset", type=lambda s: int(s, 0), default=0)
    dump.add_argument("--length", type=lambda s: int(s, 0), default=256 * 1024)
    dump.add_argument("--out", type=Path, default=Path("capture"))
    dump.add_argument("--target-held-reset", action="store_true", help="Confirm checked wiring, target powered at 3.3V, common ground and target RESET held")
    args = p.parse_args()
    if not args.command:
        p.error("Select a command: ports, status, uart, or dump")
    if args.command == "ports":
        for port in list_ports.comports():
            print(port.device, port.description)
        return
    if not args.port:
        p.error("--port is required")
    if args.command == "dump":
        if not args.target_held_reset:
            p.error("Check target wiring/power and hold target RESET, then add --target-held-reset")
        if not (0 <= args.offset < 16 * 1024 * 1024 and 0 < args.length <= 16 * 1024 * 1024 - args.offset):
            p.error("Acquisition must fit within the 16MiB target flash")
        args.out.mkdir(parents=True, exist_ok=True)
        if any((args.out / n).exists() for n in ("read-1.bin", "read-2.bin", "manifest.json")):
            p.error("Output contains a previous capture. Choose a new --out folder.")
    with serial.Serial(args.port, 115200, timeout=15, write_timeout=15) as port:
        time.sleep(0.3)
        port.reset_input_buffer()
        identity = enter_reader_commands(port)
        print(identity)
        if args.command == "status":
            return
        if args.command == "uart":
            # USB CDC line rate is independent of the reader's physical UART.
            configure_reader_uart(port, args.baud)
            print(request(port, "BRIDGE"))
            print("Target console: type help then Enter. Ctrl+] exits to your laptop.")
            terminal = miniterm.Miniterm(port, echo=True, eol="crlf")
            terminal.exit_character = "\x1d"
            terminal.start()
            try:
                terminal.join(True)
            except KeyboardInterrupt:
                pass
            finally:
                terminal.stop()
                port.write(b"\x1d")
            return
        try:
            clock_reply = request(port, f"CLOCK {args.clock}") if args.clock else ""
            if args.clock and not clock_reply.startswith("OK CLOCK "):
                raise RuntimeError(f"Reader rejected the requested clock: {clock_reply}")
            if args.clock:
                print(clock_reply, flush=True)
            if request(port, "ARM") != "OK ARMED":
                raise RuntimeError("Reader did not arm")
            jedec = request(port, "ID")
            if jedec != "ID EF4018":
                raise RuntimeError(f"Expected W25Q128JV EF4018, got {jedec}. Do not erase; check wiring/reset/power.")
            reads = []
            for i in (1, 2):
                print(f"Reading {args.length} bytes, pass {i}/2 ...", flush=True)
                data = acquire(port, args.offset, args.length)
                (args.out / f"read-{i}.bin").write_bytes(data)
                reads.append(data)
            match = len(set(reads)) == 1
            manifest = {
                "reader": identity, "jedec": jedec, "base_offset": args.offset,
                "length": args.length, "passes": args.passes, "two_reads_match": match if args.passes == 2 else None,
                "sha256": [hashlib.sha256(d).hexdigest() for d in reads],
                "crc32": [f"{zlib.crc32(d):08X}" for d in reads],
                "acquired_at": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
            }
            (args.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
            if not match:
                raise RuntimeError("The two reads differ. Original reads saved; check contacts, power, reset and bus mode.")
            print("PASS: byte counts and CRCs valid; both reads match." if args.passes == 2 else "PASS: byte count and CRC valid (single pass; compare against another read to confirm).")
            print("SHA-256:", manifest["sha256"][0])
            print("Saved:", args.out.resolve())
            print("Open read-1.bin in a hex editor and search ASCII GREYCAT_LAB_V1.")
        finally:
            port.write(b"RELEASE\n")
            port.flush()


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, UnicodeError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        sys.exit(1)
