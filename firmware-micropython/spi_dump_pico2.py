"""Read-only W25Q128 dump via Pico 2 MicroPython and the GP11-16 harness.

Target must be separately powered, grounded to the Pico, and held in reset.
Run: python spi_dump_pico2.py COM8 captures/target --target-held-reset
The command performs two 4 KiB probes followed by two full 16 MiB dumps.
"""
import argparse
import base64
import hashlib
import json
import os
import subprocess
import sys
import time
import zlib

CHUNK = 4096
FLASH_SIZE = 16 * 1024 * 1024
DEVICE = r'''
from machine import Pin, SoftSPI
import time, binascii, sys
PINS=(11,12,13,14,15,16)
pins={n:Pin(n,Pin.IN) for n in PINS}
cs,clk=pins[13],pins[15]
last=(cs.value(),clk.value()); changes=0
for n in range(5000):
    now=(cs.value(),clk.value())
    if now != last: changes+=1; last=now
if changes:
    print('BUS_ACTIVE %d' % changes)
else:
    try:
        cs.init(Pin.OUT,value=1); clk.init(Pin.OUT,value=0)
        for n in (11,12,14,16): pins[n].init(Pin.OUT,value=1)
        cs(0)
        for n in range(16):
            clk(1); time.sleep_us(5); clk(0); time.sleep_us(5)
        cs(1); time.sleep_us(20)
        spi=SoftSPI(baudrate=100000,polarity=0,phase=0,sck=clk,mosi=pins[14],miso=pins[12])
        pins[12].init(Pin.IN,Pin.PULL_UP)
        def command(data):
            cs(0); spi.write(bytes(data)); cs(1); time.sleep_us(50)
        command([0x66]); command([0x99]); time.sleep_us(100)
        ids=[]
        for n in range(3):
            cs(0); spi.write(b'\x9f'); ids.append(binascii.hexlify(spi.read(3)).decode()); cs(1); time.sleep_us(50)
        print('ID '+','.join(ids)+' ACT '+str(changes))
        if ids==['ef4018']*3:
            def read(addr):
                cs(0); spi.write(bytes([3,addr>>16,(addr>>8)&255,addr&255])); data=spi.read(CHUNK); cs(1); return data
            for addr in range(START, END, CHUNK):
                prev=read(addr); matched=False
                for attempt in range(8):
                    data=read(addr)
                    if data == prev:
                        matched=True; break
                    prev=data
                if not matched:
                    print('UNSTABLE %06x' % addr)
                    break
                sys.stdout.write('D%06X '%addr); sys.stdout.write(binascii.b2a_base64(data))
                print('C%06X %08x'%(addr,binascii.crc32(data)&0xffffffff))
            else:
                print('DONE')
    finally:
        for n in PINS: pins[n].init(Pin.IN)
'''


def acquire(port, length, output):
    command = 'CHUNK=%d\nSTART=0\nEND=%d\n' % (CHUNK, length) + DEVICE
    proc = subprocess.Popen(['mpremote', 'connect', port, 'exec', command], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, universal_newlines=True, bufsize=1)
    last_data = None
    next_offset = 0
    done = False
    identity = False
    digest = hashlib.sha256()
    try:
        with open(output, 'xb') as dest:
            for raw in proc.stdout:
                line = raw.rstrip('\r\n')
                if line.startswith('ID '):
                    print(line, flush=True)
                    if line != 'ID ef4018,ef4018,ef4018 ACT 0':
                        raise RuntimeError('Flash ID is not stable EF4018; no data accepted')
                    identity = True
                elif line.startswith('D') and not line == 'DONE':
                    if not identity or last_data is not None:
                        raise RuntimeError('Unexpected data before ID or checksum')
                    address, encoded = line[1:].split(' ', 1)
                    if int(address, 16) != next_offset:
                        raise RuntimeError('Unexpected chunk offset')
                    last_data = base64.b64decode(encoded, validate=True)
                    if len(last_data) != CHUNK:
                        raise RuntimeError('Incorrect chunk size')
                elif line.startswith('C'):
                    if last_data is None:
                        raise RuntimeError('Checksum without data')
                    address, checksum = line[1:].split()
                    if int(address, 16) != next_offset or int(checksum, 16) != zlib.crc32(last_data):
                        raise RuntimeError('Chunk CRC mismatch')
                    dest.write(last_data)
                    digest.update(last_data)
                    next_offset += len(last_data)
                    last_data = None
                    if next_offset % (256 * 1024) == 0 or next_offset == length:
                        print('%s: %d / %d bytes' % (os.path.basename(output), next_offset, length), flush=True)
                elif line == 'DONE':
                    done = True
                elif line.startswith(('BUS_ACTIVE', 'UNSTABLE')):
                    raise RuntimeError(line)
                elif line:
                    raise RuntimeError('Unexpected output: ' + line)
        rc = proc.wait()
        stderr = proc.stderr.read()
        if rc or not done or not identity or last_data is not None or next_offset != length:
            raise RuntimeError('Incomplete capture: %s' % (stderr.strip() or 'missing data or DONE'))
    except BaseException:
        if proc.poll() is None:
            proc.terminate()
            proc.wait()
        # Re-enter the REPL to interrupt a still-running target-side read and
        # return the six harness pins to inputs. If USB is gone, report that
        # cleanup could not be confirmed rather than claiming the pins are safe.
        cleanup = "from machine import Pin; [Pin(n, Pin.IN) for n in (11,12,13,14,15,16)]"
        try:
            result = subprocess.run(['mpremote', 'connect', port, 'exec', cleanup],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)
            if result.returncode:
                print('WARNING: could not confirm GPIO release; reset the Pico before releasing target reset.', file=sys.stderr)
        except (OSError, subprocess.SubprocessError):
            print('WARNING: could not confirm GPIO release; reset the Pico before releasing target reset.', file=sys.stderr)
        raise
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('port', help='MicroPython serial port, e.g. COM8')
    parser.add_argument('output', help='New output directory; existing paths are never overwritten')
    parser.add_argument('--target-held-reset', action='store_true', required=True,
                        help='Confirm target is powered, shares ground and is held in reset')
    args = parser.parse_args()
    os.makedirs(args.output, exist_ok=False)
    captures = []
    for label, length in [('probe-1', CHUNK), ('probe-2', CHUNK),
                          ('dump-1', FLASH_SIZE), ('dump-2', FLASH_SIZE)]:
        path = os.path.join(args.output, label + '.bin')
        print('Starting %s' % label, flush=True)
        sha = acquire(args.port, length, path)
        captures.append({'file': os.path.basename(path), 'bytes': length, 'sha256': sha})
        if label == 'probe-2':
            if captures[0]['sha256'] != sha:
                raise RuntimeError('Probe reads differ; full dumps not started')
            with open(path, 'rb') as probe:
                sample = probe.read()
            if sample == bytes([0xff]) * CHUNK or sample == bytes(CHUNK):
                raise RuntimeError('Probe is all FF or all 00; full dumps not started')
    if captures[2]['sha256'] != captures[3]['sha256']:
        raise RuntimeError('Full dumps differ; files retained for investigation')
    manifest = {'port': args.port, 'jedec': 'EF4018', 'length': FLASH_SIZE,
                'captures': captures, 'full_dumps_match': True,
                'captured_at': time.strftime('%Y-%m-%dT%H:%M:%S%z'),
                'wiring': {'cs':13,'miso':12,'io2':11,'mosi':14,'clk':15,'io3':16}}
    with open(os.path.join(args.output, 'manifest.json'), 'x') as f:
        json.dump(manifest, f, indent=2)
        f.write('\n')
    print('PASS: full dumps match SHA-256 ' + captures[2]['sha256'], flush=True)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        print('ERROR: ' + str(exc), file=sys.stderr)
        sys.exit(1)
