#!/usr/bin/env python3
"""用真实模型、瞄准器和伪终端验证串口链路，无需相机或实体控制器。"""
import os
import pathlib
import pty
import re
import select
import struct
import subprocess
import sys
import tempfile
import time

binary, root = map(pathlib.Path, sys.argv[1:3])

def crc(data):
    value = 0
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = ((value << 1) ^ (0x31 if value & 128 else 0)) & 255
    return value

def run(image, expect_valid, extra=()):
    master, slave = pty.openpty()
    try:
        proc = subprocess.Popen(
            [
                str(binary), '--config', str(root / 'configs/default.yaml'),
                '--image', str(image), '--loop', '--frames', '12',
                '--serial', os.ttyname(slave), *extra,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        wire = bytearray()
        deadline = time.monotonic() + 30
        while proc.poll() is None and time.monotonic() < deadline:
            if select.select([master], [], [], 0.05)[0]:
                wire.extend(os.read(master, 65536))
        if proc.poll() is None:
            proc.kill()
            raise AssertionError('offline process did not stop')
        while select.select([master], [], [], 0.05)[0]:
            wire.extend(os.read(master, 65536))
        out, err = proc.communicate(timeout=2)
        assert proc.returncode == 0, (out, err)
        assert len(wire) and len(wire) % 15 == 0, len(wire)
        packets = []
        for i in range(0, len(wire), 15):
            p = wire[i:i+15]
            assert p[0] == 5 and p[-1] == crc(p[1:14]), p.hex()
            d, e, debug, force = struct.unpack('<fiBi', p[1:14])
            assert debug == 0 and force == 0
            packets.append((d, e))
        assert packets[0] == (-1, 0) and packets[-1] == (-1, 0), packets
        valid = [e for d, e in packets if d == 25]
        errors = [int(x) for x in re.findall(r'valid=1 Pixel_Error=(-?\d+)', out)]
        if expect_valid:
            assert valid and errors and all(e in errors for e in valid), (packets, out)
        else:
            assert not valid and all(d == -1 and e == 0 for d, e in packets), (packets, out)
        print(f'{image.name}: packets={len(packets)} valid={len(valid)}')
    finally:
        os.close(master)
        os.close(slave)

run(root / 'tests/data/input.jpg', True)
with tempfile.TemporaryDirectory(prefix='dart-offline-') as temp:
    blank = pathlib.Path(temp) / 'blank.ppm'
    blank.write_bytes(b'P6\n640 384\n255\n' + bytes(640 * 384 * 3))
    run(blank, False)
