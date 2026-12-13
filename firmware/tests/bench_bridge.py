"""Exercise USB/UART transport on a badge running the internal-loopback test image.

This sends binary data. Disconnect external UART wiring before running it.
Restore the production firmware after the bench test.
"""
import argparse
from pathlib import Path
import sys
import threading
import time

import serial

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))
from greycat import enter_reader_commands, request, line


def run(port):
    with serial.Serial(port, 115200, timeout=0.1, write_timeout=5) as connection:
        time.sleep(0.3)
        connection.reset_input_buffer()
        identity = enter_reader_commands(connection)
        assert "ARMED=0" in identity, identity
        assert request(connection, "ID") == "ERR ARM first"
        assert request(connection, "READ 0 0").startswith("ERR range")
        assert request(connection, "READ 0 32").startswith("ERR need ARM")
        assert request(connection, "EXIT") == "OK CONSOLE"
        # OLED-equipped badges now boot into Menu. Select the lab explicitly
        # so the restoration assertions below have a known starting mode.
        connection.write(b"mode uart\n")
        connection.flush()
        selected = bytearray()
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            selected.extend(connection.read(4096))
            if b"Application: UART lab\r\n" in selected and selected.endswith(b"\r\n> "):
                break
        assert b"Application: UART lab\r\n" in selected, selected
        cases = [(9600, 8, "N", 1, 2040), (38400, 7, "E", 1, 4064),
                 (115200, 8, "O", 2, 16320), (1000000, 8, "N", 1, 32640)]
        for baud, bits, parity, stops, length in cases:
            connection.baudrate = baud
            connection.bytesize = bits
            connection.parity = parity
            connection.stopbits = stops
            connection.reset_input_buffer()
            connection.write(b"bridge\r\n")
            connection.flush()
            acknowledgement = line(connection)
            if acknowledgement == "bridge":
                acknowledgement = line(connection)
            assert acknowledgement.startswith("OK BRIDGE"), acknowledgement
            alphabet = bytes(x for x in range(1 << bits) if x != 0x1d)
            data = (alphabet * ((length + len(alphabet) - 1) // len(alphabet)))[:length]
            errors = []

            def writer():
                try:
                    connection.write(data)
                    connection.flush()
                except BaseException as error:
                    errors.append(repr(error))

            thread = threading.Thread(target=writer)
            thread.start()
            received = bytearray()
            deadline = time.monotonic() + 8
            while len(received) < len(data) and time.monotonic() < deadline:
                received.extend(connection.read(min(4096, len(data) - len(received))))
            thread.join(5)
            assert not thread.is_alive() and not errors, errors
            assert bytes(received) == data, (baud, len(data), len(received))
            connection.write(b"\x1d")
            connection.flush()
            assert line(connection) == "OK CONSOLE"
            assert request(connection, "reader") == "OK READER"
            identity = request(connection, "STATUS")
            assert "RXERR=0 RXDROP=0 TXDROP=0" in identity, identity
            print("PASS loopback: %d baud %d%s%d, %d bytes, zero errors/drops" %
                  (baud, bits, parity, stops, length), flush=True)
            assert request(connection, "EXIT") == "OK CONSOLE"
        connection.baudrate = 115200
        connection.bytesize = 8
        connection.parity = "N"
        connection.stopbits = 1
        connection.write(b"status\noled\n")
        connection.flush()
        time.sleep(0.2)
        report = connection.read(8192).decode("ascii", "replace")
        assert "UART test 1/3" in report and "9600 baud" in report and "failed 0" in report, report
        print("PASS: UART lab restored; OLED present, zero failed frames", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--loopback-image", action="store_true",
                        help="Confirm the test image is loaded and external UART wires are disconnected")
    arguments = parser.parse_args()
    if not arguments.loopback_image:
        parser.error("Use --loopback-image after loading the test image and removing external UART wires")
    run(arguments.port)
