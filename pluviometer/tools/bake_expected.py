#!/usr/bin/env python3
import collections
import os
import struct
import sys
import zlib

WIDTH = 640
HEIGHT = 480

out_dir = sys.argv[1]
chunks = collections.OrderedDict()
lists = collections.OrderedDict()
done = False
finished = set()
for line in sys.stdin:
    parts = line.split()
    if not parts:
        continue
    if parts[0] == 'FRAMES_DONE':
        done = True
    elif parts[0] == 'F' and len(parts) == 3:
        chunks.setdefault(parts[1], []).append(parts[2])
    elif parts[0] == 'D' and len(parts) == 3:
        lists.setdefault(parts[1], []).append(parts[2])
    elif parts[0] == 'FEND' and len(parts) == 2:
        finished.add(parts[1])

if not done:
    sys.exit('Dolphin did not report FRAMES_DONE; nothing written')


def decode(hexchunks):
    data = bytes.fromhex(''.join(hexchunks))
    pixels = bytearray()
    prev = [0, 0, 0]
    for i in range(0, len(data), 5):
        run = (data[i] << 8) | data[i + 1]
        delta = data[i + 2:i + 5]
        for _ in range(run):
            prev = [(prev[c] + delta[c]) & 255 for c in range(3)]
            pixels += bytes(prev)
    if len(pixels) != WIDTH * HEIGHT * 3:
        sys.exit('frame has %d bytes, expected %d' % (len(pixels), WIDTH * HEIGHT * 3))
    return bytes(pixels)


def write_png(path, pixels):
    def chunk(tag, body):
        c = struct.pack('>I', len(body)) + tag + body
        return c + struct.pack('>I', zlib.crc32(tag + body) & 0xffffffff)

    rows = b''.join(b'\x00' + pixels[y * WIDTH * 3:(y + 1) * WIDTH * 3] for y in range(HEIGHT))
    new_data = b'\x89PNG\r\n\x1a\n' + \
               chunk(b'IHDR', struct.pack('>IIBBBBB', WIDTH, HEIGHT, 8, 2, 0, 0, 0)) + \
               chunk(b'IDAT', zlib.compress(rows, 9)) + \
               chunk(b'IEND', b'')
    if os.path.exists(path):
        with open(path, 'rb') as f:
            if f.read() == new_data:
                return
    with open(path, 'wb') as f:
        f.write(new_data)


bad = 0
for name in chunks:
    if name.endswith('@dl'):
        continue
    if name not in finished:
        sys.exit('%s: stream was cut off' % name)
    frame = decode(chunks[name])
    dl_name = name + '@dl'
    if dl_name in chunks and decode(chunks[dl_name]) != frame:
        print('%s: Dolphin immediate and display-list frames DIFFER' % name)
        bad += 1
    path = os.path.join(out_dir, name + '.png')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    write_png(path, frame)
    if name in lists:
        dl_path = os.path.join(out_dir, name + '.dl')
        new_dl = bytes.fromhex(''.join(lists[name]))
        write_dl = True
        if os.path.exists(dl_path):
            with open(dl_path, 'rb') as f:
                if f.read() == new_dl:
                    write_dl = False
        if write_dl:
            with open(dl_path, 'wb') as f:
                f.write(new_dl)
    print('%s: %d bytes' % (name, os.path.getsize(path)))

if bad:
    sys.exit('%d scene(s) where Dolphin disagrees with itself between immediate and display-list' % bad)
