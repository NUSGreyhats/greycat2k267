"""Retry the second pass of an interrupted Pico 2 SPI capture without replacing files."""
import argparse
import hashlib
import json
import os
import time
from spi_dump_pico2 import acquire, CHUNK, FLASH_SIZE


def file_hash(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('port')
    parser.add_argument('directory')
    parser.add_argument('--target-held-reset', action='store_true', required=True)
    args = parser.parse_args()
    first = os.path.join(args.directory, 'dump-1.bin')
    if os.path.getsize(first) != FLASH_SIZE:
        raise RuntimeError('First pass is not a full 16 MiB')
    with open(first, 'rb') as f:
        first_chunk = f.read(CHUNK)
    for label in ('probe-1.bin', 'probe-2.bin'):
        with open(os.path.join(args.directory, label), 'rb') as f:
            if f.read() != first_chunk:
                raise RuntimeError('Original probe does not match first dump')
    index = 1
    while os.path.exists(os.path.join(args.directory, 'retry-%02d-probe-1.bin' % index)):
        index += 1
    prefix = os.path.join(args.directory, 'retry-%02d-' % index)
    for n in (1, 2):
        path = prefix + 'probe-%d.bin' % n
        print('Starting retry probe %d' % n, flush=True)
        acquire(args.port, CHUNK, path)
        with open(path, 'rb') as f:
            if f.read() != first_chunk:
                raise RuntimeError('Retry probe differs from the first full dump')
    second = prefix + 'dump-2.bin'
    print('Starting second 16 MiB pass', flush=True)
    second_sha = acquire(args.port, FLASH_SIZE, second)
    first_sha = file_hash(first)
    if first_sha != second_sha:
        raise RuntimeError('Full dumps differ; both are retained')
    manifest = {'port': args.port, 'jedec': 'EF4018', 'length': FLASH_SIZE,
                'captures': [{'file': os.path.basename(first), 'sha256': first_sha},
                             {'file': os.path.basename(second), 'sha256': second_sha}],
                'full_dumps_match': True,
                'verified_at': time.strftime('%Y-%m-%dT%H:%M:%S%z'),
                'wiring': {'cs':13,'miso':12,'io2':11,'mosi':14,'clk':15,'io3':16}}
    with open(prefix + 'manifest.json', 'x') as f:
        json.dump(manifest, f, indent=2)
        f.write('\n')
    print('PASS: full dumps match SHA-256 ' + first_sha, flush=True)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, RuntimeError) as exc:
        parser_message = 'ERROR: ' + str(exc)
        print(parser_message, flush=True)
        raise SystemExit(1)
