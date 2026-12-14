import base64
import hashlib
import io
import os
import tempfile
import unittest
import zlib
from unittest.mock import patch
import spi_dump_pico2 as reader

class FakeProcess:
    def __init__(self, lines):
        self.stdout = io.StringIO(''.join(x + '\n' for x in lines))
        self.stderr = io.StringIO('')
        self.returncode = None
    def wait(self):
        self.returncode = 0
        return 0
    def poll(self):
        return self.returncode
    def terminate(self):
        self.returncode = -1

class CaptureTests(unittest.TestCase):
    def lines(self, jedec='ef4018,ef4018,ef4018', crc_adjust=0):
        data = bytes(bytearray(range(256))) * 16
        return [
            'ID ' + jedec + ' ACT 0',
            'D000000 ' + base64.b64encode(data).decode('ascii'),
            'C000000 %08x' % ((zlib.crc32(data) + crc_adjust) & 0xffffffff),
            'DONE',
        ], data

    def test_success_and_unexpected_id_and_crc(self):
        with tempfile.TemporaryDirectory() as folder:
            lines, data = self.lines()
            with patch.object(reader.subprocess, 'Popen', return_value=FakeProcess(lines)):
                path = os.path.join(folder, 'good.bin')
                digest = reader.acquire('COM8', 4096, path)
                with open(path, 'rb') as f:
                    self.assertEqual(f.read(), data)
                self.assertEqual(digest, hashlib.sha256(data).hexdigest())
            for name, jedec, delta in [('id', 'ffffffff,ef4018,ef4018', 0), ('crc', 'ef4018,ef4018,ef4018', 1)]:
                lines, _ = self.lines(jedec, delta)
                with patch.object(reader.subprocess, 'Popen', return_value=FakeProcess(lines)), \
                     patch.object(reader.subprocess, 'run') as cleanup:
                    cleanup.return_value.returncode = 0
                    with self.assertRaises(RuntimeError):
                        reader.acquire('COM8', 4096, os.path.join(folder, name + '.bin'))
                    self.assertTrue(cleanup.called)

if __name__ == '__main__':
    unittest.main()
