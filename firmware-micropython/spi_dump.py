"""Read-only dump of another GreyCat's W25Q128JV flash, using a MicroPython GreyCat as the reader.

Runs on the PC. It sends a small MicroPython program to the reader badge with
`mpremote exec`, which bit-bangs SPI (SoftSPI) to the target flash and streams
the data back as base64.

Usage:
    python spi_dump.py PORT START LENGTH OUT.bin [BAUD]
    python spi_dump.py COM8 0 0x40000 captures/devboard-0x0-256k.bin

Wiring (target flash U6 pin -> reader GPIO):
    1 CS#  -> GP5      2 DO   -> GP4      3 WP#   -> GP3 (driven high)
    5 DI   -> GP6      6 CLK  -> GP8      7 HOLD# -> GP7 (driven high)
    4 GND / 8 VCC: not driven. Power the target from its own USB and join
    the two boards' GND with a wire.

Hold the target RP2350 in reset for the whole read (SW10, or RUN tied to GND).

Read-only: the only commands sent are the continuous-read exit (IO0-IO3 high
for 16 clocks), soft reset 66h/99h, JEDEC ID 9Fh and Read Data 03h. No
write-enable, program or erase command is ever sent.

Verification: the badge reads each 4 KiB chunk until two consecutive reads
have equal CRC32 (up to 8 retries) and the PC re-checks that CRC. This does not
catch a whole region reading as FF because the target briefly left reset.
Always take two full dumps and compare them.
"""
import binascii
import hashlib
import json
import os
import subprocess
import sys
import time
import zlib

if len(sys.argv) < 5:
    sys.exit(__doc__)
PORT, START, LENGTH, OUT = sys.argv[1], int(sys.argv[2], 0), int(sys.argv[3], 0), sys.argv[4]
BAUD = int(sys.argv[5]) if len(sys.argv) > 5 else 100000  # 250 kHz+ gave bit errors on our leads
CH = 4096
FLASH_BYTES = 16 * 1024 * 1024
if START % CH or LENGTH % CH or LENGTH <= 0 or START + LENGTH > FLASH_BYTES:
    sys.exit('START and LENGTH must be 4 KiB aligned and within 16 MiB')
if os.path.exists(OUT):
    sys.exit('refusing to overwrite ' + OUT)

DEVICE_CODE = r'''
from machine import Pin, SoftSPI
import time, binascii, sys
for n in range(2,10): Pin(n,Pin.IN)
# Abort if the target MCU is still using the bus (CS/CLK toggling).
cs=Pin(5,Pin.IN); ck=Pin(8,Pin.IN); t=0; l=(cs.value(),ck.value())
for i in range(5000):
    v=(cs.value(),ck.value())
    if v!=l: t+=1; l=v
if t:
    print("BUS ACTIVE", t)
    raise RuntimeError("Target bus active; keep target in reset")
cs=Pin(5,Pin.OUT,value=1); clk=Pin(8,Pin.OUT,value=0)
# Exit quad continuous-read mode left by the target's XIP: IO0..IO3 high, 16 clocks.
for n in (6,4,3,7): Pin(n,Pin.OUT,value=1)
cs(0)
for i in range(16):
    clk(1); time.sleep_us(5); clk(0); time.sleep_us(5)
cs(1); time.sleep_us(20)
spi=SoftSPI(baudrate=BAUD,polarity=0,phase=0,sck=Pin(8),mosi=Pin(6),miso=Pin(4))
Pin(4,Pin.IN,Pin.PULL_UP)   # no answer reads FF rather than floating
buf=bytearray(CH)
def cmd(c):
    cs(0); spi.write(bytes(c)); cs(1)
def rd(a):
    cs(0); spi.write(bytes([3,a>>16,(a>>8)&255,a&255])); spi.readinto(buf); cs(1)
try:
    cmd([0x66]); cmd([0x99]); time.sleep_us(100)
    cs(0); spi.write(bytes([0x9f])); i=spi.read(3); cs(1)
    print('ID', binascii.hexlify(i).decode(), 'ACT', t)
    if i==bytes([0xef,0x40,0x18]) and t==0:
        t0=time.ticks_ms(); retries=0
        for a in range(START, END, CH):
            rd(a); c1=binascii.crc32(buf)
            for k in range(8):
                rd(a); c2=binascii.crc32(buf)
                if c2==c1: break
                c1=c2; retries+=1
            sys.stdout.write('D%06X '%a); sys.stdout.write(binascii.b2a_base64(buf))
            print('C%06X %08X %d'%(a, c2, 1 if c2==c1 else 0))
        print('MS', time.ticks_diff(time.ticks_ms(),t0), 'RETRIES', retries)
finally:
    for n in range(2,10): Pin(n,Pin.IN)
'''

dev = 'BAUD=%d\nCH=%d\nSTART=%d\nEND=%d\n' % (BAUD, CH, START, START + LENGTH) + DEVICE_CODE
t0 = time.time()
r = subprocess.run(['mpremote', 'connect', PORT, 'exec', dev],
                   stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                   universal_newlines=True, timeout=36000)
lines = r.stdout.splitlines()
print(lines[0] if lines else r.stderr)
if not lines or not lines[0].startswith('ID ef4018 ACT 0'):
    sys.exit('Flash not ready: expected ID ef4018 and a quiet bus. Check wiring, GND and target reset.')

data, crc = {}, {}
for ln in lines:
    if ln.startswith('D'):
        a, b = ln[1:].split(' ', 1)
        data[int(a, 16)] = binascii.a2b_base64(b)
    elif ln.startswith('C'):
        a, c, ok = ln[1:].split()
        if ok == '1':
            crc[int(a, 16)] = int(c, 16)
    elif ln.startswith('MS'):
        print('device', ln)
expect = list(range(START, START + LENGTH, CH))
missing = [a for a in expect if a not in data or a not in crc]
bad = [a for a in expect if a in data and a in crc and zlib.crc32(data[a]) != crc[a]]
print('chunks', len(expect), 'unverified', [hex(a) for a in missing], 'crc mismatch', [hex(a) for a in bad])
if missing or bad:
    sys.exit(1)

blob = b''.join(data[a] for a in expect)
os.makedirs(os.path.dirname(OUT) or '.', exist_ok=True)
with open(OUT, 'wb') as f:
    f.write(blob)
manifest = {
    'port': PORT, 'start': hex(START), 'length': LENGTH, 'jedec': 'ef4018',
    'sha256': hashlib.sha256(blob).hexdigest(),
    'method': 'SoftSPI %d Hz mode0 CS=GP5 CLK=GP8 DI=GP6 DO=GP4; each 4KiB chunk sent only '
              'after two consecutive reads had equal CRC32; host re-checks CRC32' % BAUD,
    'captured': time.strftime('%Y-%m-%d %H:%M:%S'), 'host_seconds': round(time.time() - t0, 1),
}
with open(OUT + '.json', 'w') as f:
    json.dump(manifest, f, indent=2)
print(json.dumps(manifest, indent=2))
