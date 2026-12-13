"""Verify packaged bytes and write release provenance. Does not access hardware."""
from pathlib import Path
import hashlib
import json
import struct
import re
import subprocess

ROOT = Path(__file__).resolve().parent
cache = (ROOT/'build'/'CMakeCache.txt').read_text()
assert 'READER_TOOLS_LOOPBACK_TEST' not in cache, 'Do not package a UART loopback test build'
compiler = re.search(r'^CMAKE_C_COMPILER:(?:STRING|FILEPATH)=(.+)$', cache, re.MULTILINE)
assert compiler, 'Compiler missing from CMake cache'
compiler_version = subprocess.check_output([compiler[1], '--version']).decode().splitlines()[0]

def unpack_uf2(path):
    raw = path.read_bytes()
    assert len(raw) % 512 == 0, "Truncated UF2"
    memory = {}
    count = len(raw) // 512
    app_blocks=[]
    for i in range(count):
        block = raw[i*512:(i+1)*512]
        magic0, magic1, flags, address, size, number, total, family = struct.unpack_from('<8I', block)
        assert magic0 == 0x0A324655 and magic1 == 0x9E5D5157
        assert struct.unpack_from('<I', block,508)[0] == 0x0AB16F30
        assert flags & 0x2000 and family in (0xE48BFF59, 0xE48BFF57), f"Unexpected RP2350 family {family:08x}"
        assert size <= 476
        if family==0xE48BFF57:
            # Picotool prepends a separate absolute-family erratum workaround.
            # Its numbering is independent of the application's UF2 stream.
            assert address==0x10ffff00 and flags & 0x8000
        else:
            app_blocks.append((number,total))
        assert 0x10000000 <= address < 0x11000000
        for j,b in enumerate(block[32:32+size]):
            assert address+j not in memory, "Overlapping UF2 payloads"
            memory[address+j]=b
    assert app_blocks==[(i,len(app_blocks)) for i in range(len(app_blocks))]
    return memory

manifest = {
    "status": "compiled_and_file_verified; hardware_validation_incomplete",
    "sdk_version": "2.3.1",
    "sdk_commit": "079c6f39023649b154152db30f1d781e884879bc",
    "tinyusb_commit": "86ad6e56c1700e85f1c5678607a762cfe3aa2f47",
    "compiler": compiler_version,
    "picotool": "2.3.1",
    "files": {},
    "source_sha256": {},
}
for role in ('target','reader'):
    uf2 = ROOT/'release'/f'greycat-{role}.uf2'
    memory = unpack_uf2(uf2)
    binary = (ROOT/'build'/f'greycat_{role}.bin').read_bytes()
    for i,b in enumerate(binary):
        assert memory.get(0x10000000+i)==b, f"{role}: UF2 differs from compiled binary at {i}"
    manifest['files'][uf2.name] = {"sha256": hashlib.sha256(uf2.read_bytes()).hexdigest(), "bytes": uf2.stat().st_size, "application_bytes":len(binary)}
    if role=='target':
        assert len(binary) <= 8 * 1024 * 1024, 'Image overlaps name storage'
        marker = b'GREYCAT_LAB_V1\nowner='
        offset = binary.index(marker)
        assert b'unlock=CATNIP-2026\n' in binary and b'flag=AYCEP{external_flash_is_not_a_vault}' in binary
        for message in (b'MEOW\r\n', b'Now_I_Know_My_UART\r\n'):
            assert message in binary, 'UART exercise missing from compiled image'
        assert offset+117 < 256*1024
        manifest['training_record_flash_offset'] = offset
        manifest['training_record_flash_offset_hex'] = hex(offset)
for name in ('CMakeLists.txt','boards/greycat.h','common.h','target.c','reader.c','uart_tests.c','uart_tests.h','clock_diagnostics.c','clock_diagnostics.h','oled/oled.c','oled/oled.h','oled/display.c','oled/display.h','oled/menu.c','oled/menu.h','oled/font8x8.h','audio/audio.c','audio/audio.h','audio/meow_samples.h','audio/wav_to_samples.py','host/greycat.py'):
    manifest['source_sha256'][name]=hashlib.sha256((ROOT/name).read_bytes()).hexdigest()
for name in ('audio/speech.c', 'audio/speech.h', 'audio/feedback.c', 'audio/feedback.h',
             'audio/third_party/rsynth.h',
             'reader_tools.c', 'reader_tools.h', 'oled/menu_image.h',
             'oled/image_to_bitmap.py', 'oled/assets/greycat67.gif',
             'led_effects.c', 'led_effects.h', 'name_store.c', 'name_store.h'):
    manifest['source_sha256'][name] = hashlib.sha256((ROOT/name).read_bytes()).hexdigest()
(ROOT/'release'/'build-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print('PASS: both UF2 payloads match their compiled binaries; RP2350 packaging and embedded exercise data verified.')
print('Training record offset:',manifest['training_record_flash_offset_hex'])
