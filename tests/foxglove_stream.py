#!/usr/bin/env python3
"""用 WebSocket 和伪终端核对 Foxglove 图像与实际写入的串口字段。"""

import collections
import json
import os
import pathlib
import pty
import select
import socket
import struct
import subprocess
import sys
import tempfile
import time


def connect(port):
    deadline = time.monotonic() + 8
    while True:
        try:
            return socket.create_connection(('127.0.0.1', port), timeout=2)
        except ConnectionRefusedError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.05)


def receive(stream):
    first, size = stream.read(2)
    assert first & 0x80 and not size & 0x80
    if size == 126:
        size = struct.unpack('!H', stream.read(2))[0]
    elif size == 127:
        size = struct.unpack('!Q', stream.read(8))[0]
    assert size < 16 * 1024 * 1024
    return first & 0x0f, stream.read(size)


def send_subscription(sock, channels):
    payload = json.dumps({
        'op': 'subscribe',
        'subscriptions': [
            {'id': index, 'channelId': channel['id']}
            for index, channel in enumerate(channels, 1)
        ],
    }, separators=(',', ':')).encode()
    mask = os.urandom(4)
    header = bytes([0x81, 0x80 | 126]) + struct.pack('!H', len(payload))
    if len(payload) < 126:
        header = bytes([0x81, 0x80 | len(payload)])
    sock.sendall(header + mask + bytes(byte ^ mask[i % 4] for i, byte in enumerate(payload)))


def protobuf_jpeg(message):
    # CompressedImage 的第二个 Protobuf 字段是 JPEG 字节。
    def varint(offset):
        value = 0
        for shift in range(0, 64, 7):
            byte = message[offset]
            offset += 1
            value |= (byte & 0x7f) << shift
            if byte < 0x80:
                return value, offset
        raise AssertionError('无效的 Protobuf 整数')

    offset = 0
    while offset < len(message):
        tag, offset = varint(offset)
        assert tag & 7 == 2
        size, offset = varint(offset)
        if tag >> 3 == 2:
            jpeg = message[offset:offset + size]
            assert jpeg.startswith(b'\xff\xd8') and jpeg.endswith(b'\xff\xd9')
            return jpeg
        offset += size
    raise AssertionError('缺少 JPEG 数据')


def sample_stream(port):
    with connect(port) as sock, sock.makefile('rb') as stream:
        sock.sendall((
            'GET / HTTP/1.1\r\n'
            f'Host: 127.0.0.1:{port}\r\n'
            'Upgrade: websocket\r\nConnection: Upgrade\r\n'
            'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n'
            'Sec-WebSocket-Version: 13\r\n'
            'Sec-WebSocket-Protocol: foxglove.sdk.v1\r\n\r\n'
        ).encode())
        status = stream.readline()
        assert b' 101 ' in status, status
        for line in stream:
            if line == b'\r\n':
                break
        else:
            raise AssertionError('WebSocket 握手响应不完整')

        topics = ('/raw_image', '/image', '/serial/send')
        channels = {}
        deadline = time.monotonic() + 10
        while not all(topic in channels for topic in topics):
            assert time.monotonic() < deadline
            opcode, payload = receive(stream)
            if opcode == 1:
                data = json.loads(payload)
                if data['op'] == 'advertise':
                    channels.update((entry['topic'], entry) for entry in data['channels'])

        for topic in topics[:2]:
            assert channels[topic]['schemaName'] == 'foxglove.CompressedImage'
        telemetry = channels[topics[2]]
        assert telemetry['encoding'] == 'json'
        assert telemetry['schemaEncoding'] == 'jsonschema'
        assert telemetry['schema']
        send_subscription(sock, [channels[topic] for topic in topics])

        images = collections.defaultdict(dict)
        packets = []
        while time.monotonic() < deadline:
            opcode, payload = receive(stream)
            if opcode != 2 or payload[0] != 1:
                continue
            subscription, timestamp = struct.unpack_from('<IQ', payload, 1)
            if subscription in (1, 2):
                images[timestamp][subscription] = protobuf_jpeg(payload[13:])
            elif subscription == 3:
                packet = json.loads(payload[13:])
                assert set(packet) == {'Distance', 'Pixel_Error'}
                assert type(packet['Pixel_Error']) is int
                packets.append((packet['Distance'], packet['Pixel_Error']))
            if (
                any(len(pair) == 2 and pair[1] != pair[2] for pair in images.values())
                and any(distance == 25 for distance, _ in packets)
            ):
                return packets
        raise AssertionError('未收到同一帧的两幅图像及有效串口数据')


def main(binary, root):
    with socket.socket() as listener:
        listener.bind(('127.0.0.1', 0))
        port = listener.getsockname()[1]

    master, slave = pty.openpty()
    try:
        with tempfile.TemporaryDirectory() as temp:
            config = pathlib.Path(temp) / 'test.yaml'
            config.write_text(
                f'detector:\n  xml: "{root / "assets/Katrin.xml"}"\n'
                f'  bin: "{root / "assets/Katrin.bin"}"\n'
                f'foxglove:\n  host: 127.0.0.1\n  port: {port}\n'
            )
            with subprocess.Popen(
                [
                    binary, '--config', config, '--image', root / 'tests/data/input.jpg',
                    '--loop', '--serial', os.ttyname(slave),
                ],
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
            ) as process:
                try:
                    packets = sample_stream(port)
                finally:
                    process.terminate()
                    try:
                        _, errors = process.communicate(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.communicate()
                        raise
                    if process.returncode:
                        print(errors, file=sys.stderr)

            assert process.returncode == 0
            wire = bytearray()
            while select.select([master], [], [], 0)[0]:
                wire.extend(os.read(master, 65536))
            assert len(wire) % 15 == 0
            written = collections.Counter(
                struct.unpack_from('<fi', wire, i + 1) for i in range(0, len(wire), 15)
            )
            assert not collections.Counter(packets) - written
    finally:
        os.close(master)
        os.close(slave)


main(*map(pathlib.Path, sys.argv[1:]))
