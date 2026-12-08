"""Host protocol checks with synthetic transport; these are not badge tests."""
import io
import unittest
import zlib
from greycat import acquire, configure_reader_uart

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
