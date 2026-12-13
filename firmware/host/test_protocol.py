"""Host protocol checks with synthetic transport; these are not badge tests."""
import io
import unittest
import zlib
from greycat import acquire, configure_reader_uart, enter_reader_commands, request

class FakePort:
    def __init__(self, response):
        self.response = io.BytesIO(response)
        self.sent = b""
    def readline(self): return self.response.readline()
    def write(self, data): self.sent += data
    def flush(self): pass

def response(data, base=0):
    lines = [f"BEGIN {base:08X} {len(data)}"]
    lines += [f"@{base+i:08X} {data[i:i+32].hex().upper()}" for i in range(0, len(data), 32)]
    lines += [f"END {zlib.crc32(data):08X}"]
    return ("\r\n".join(lines)+"\r\n").encode()

class ProtocolTest(unittest.TestCase):
    def test_request_with_prompt_and_optional_echo(self):
        for prefix in (b"> STATUS\r\n", b"> "):
            port = FakePort(prefix + b"READER 1.1 SPI1 ARMED=0\r\n")
            self.assertEqual(request(port, "STATUS"), "READER 1.1 SPI1 ARMED=0")
    def test_reader_entry_with_console_prompts(self):
        port = FakePort(b"> \r\n> reader\r\nOK READER\r\n> STATUS\r\nREADER 1.1 SPI1 ARMED=0\r\n> ")
        self.assertEqual(enter_reader_commands(port), "READER 1.1 SPI1 ARMED=0")
    def test_request_skips_command_echo(self):
        port = FakePort(b"STATUS\r\nREADER 1.1 SPI1 ARMED=0\r\n")
        self.assertEqual(request(port, "STATUS"), "READER 1.1 SPI1 ARMED=0")
    def test_acquire_with_command_echo(self):
        port = FakePort(b"READ 0 3\r\n" + response(b"abc"))
        self.assertEqual(acquire(port, 0, 3), b"abc")
    def test_combined_reader_entry(self):
        port = FakePort(b"OK CONSOLE\r\n\r\nOK READER\r\nREADER 1.1 SPI1 ARMED=0\r\n")
        self.assertEqual(enter_reader_commands(port), "READER 1.1 SPI1 ARMED=0")
        self.assertEqual(port.sent, b"\x1d\nreader\nSTATUS\n")
    def test_legacy_reader_entry(self):
        port = FakePort(b"OK COMMAND\r\nERR unknown; HELP\r\nREADER 1.0 SPI1 ARMED=0\r\n")
        self.assertTrue(enter_reader_commands(port).startswith("READER 1.0 "))
    def test_reader_entry_discards_binary_before_escape_ack(self):
        port = FakePort(b"\x00\xfftailOK CONSOLE\r\nOK READER\r\nREADER 1.1 SPI1 ARMED=0\r\n")
        self.assertTrue(enter_reader_commands(port).startswith("READER 1.1 "))
    def test_reader_rejects_unexpected_identity(self):
        with self.assertRaisesRegex(RuntimeError, "expected reader"):
            enter_reader_commands(FakePort(b"OK READER\nNOT A READER\n"))
    def test_reader_rejects_missing_selector(self):
        with self.assertRaisesRegex(RuntimeError, "Cannot enter reader"):
            enter_reader_commands(FakePort(b"Unknown command. Try help.\n"))
    def test_cancelled_transfer_rejected(self):
        with self.assertRaises(RuntimeError):
            acquire(FakePort(b"BEGIN 00000000 32\nERR cancelled\n"), 0, 32)
    def test_reader_uart_baud_handshake(self):
        port = FakePort(b"OK UART 9600 8N1\r\n")
        configure_reader_uart(port, 9600)
        self.assertEqual(port.sent, b"UART 9600\n")
    def test_reader_uart_rejects_wrong_acknowledgement(self):
        with self.assertRaises(RuntimeError):
            configure_reader_uart(FakePort(b"OK UART 115200 8N1\r\n"), 9600)
    def test_reader_uart_rejects_invalid_baud_before_transmitting(self):
        for baud in (0, -1, 1000001):
            port = FakePort(b"")
            with self.assertRaises(ValueError): configure_reader_uart(port, baud)
            self.assertEqual(port.sent, b"")
    def test_binary_roundtrip_and_partial_last_row(self):
        data = bytes(range(256)) + b"\x00\xff\r\n\x1a"
        port = FakePort(response(data, 4096))
        self.assertEqual(acquire(port, 4096, len(data)), data)
        self.assertEqual(port.sent, b"READ 4096 261\n")
    def test_changed_byte_rejected(self):
        port = FakePort(response(bytes(range(32))).replace(b"000102", b"FF0102"))
        with self.assertRaisesRegex(RuntimeError,"CRC"): acquire(port,0,32)
    def test_missing_row_rejected(self):
        r = response(bytes(range(64))).splitlines(keepends=True)
        with self.assertRaises(RuntimeError): acquire(FakePort(b"".join(r[:1]+r[2:])),0,64)
    def test_truncated_read_rejected(self):
        with self.assertRaises(RuntimeError): acquire(FakePort(response(b"abc")[:-5]),0,3)
    def test_rejected_command(self):
        with self.assertRaises(RuntimeError): acquire(FakePort(b"ERR ARM first\r\n"),0,3)
    def test_wrong_range_header_rejected(self):
        with self.assertRaises(RuntimeError): acquire(FakePort(response(b"abc",32)),0,3)

if __name__ == "__main__": unittest.main()
