#!/usr/bin/env python3
"""Upload data/vocab.csv to the word tester over the UART import protocol.

Frame: A5 | TYPE | LEN | PAYLOAD | CRC16(CCITT, over TYPE..PAYLOAD), low byte
first. The device answers 0x06 (ACK) or 0x15 + reason byte. Every frame is
acknowledged before the next one is sent (the MCU blocks on IAP inside a
critical section, so pipelining would overrun its UART).

Examples:
    python3 tools/vocab_import.py --port COM3 data/vocab.csv
    python3 tools/vocab_import.py --dry-run data/vocab.csv frames.bin
"""

import argparse
import pathlib
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import vocab_gen  # noqa: E402  (shares the CSV validation rules)

FRAME_START = 0xA5
HELLO, BEGIN, RECORD, END, ABORT = 0x01, 0x02, 0x03, 0x04, 0x05
ACK, NAK = 0x06, 0x15
REASONS = {
    b"F": "format error",
    b"C": "crc error",
    b"N": "not enough room",
    b"S": "save failed",
    b"T": "sequence error",
    b"A": "no import in progress",
}


def crc16(data, crc=0xFFFF):
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def frame(kind, payload=b""):
    body = bytes([kind, len(payload)]) + payload
    crc = crc16(body)
    return bytes([FRAME_START]) + body + bytes([crc & 0xFF, crc >> 8])


def record_payload(index, word):
    return bytes([index & 0xFF, index >> 8]) + word


def build_frames(rows):
    frames = [frame(HELLO), frame(BEGIN, bytes([len(rows), 0]))]
    for index, word in enumerate(rows):
        frames.append(frame(RECORD, record_payload(index, word)))
    frames.append(frame(END))
    return frames


def encode_word(spelling, part, meaning):
    """42-byte fixed Word record: spelling[17], part[4], meaning[21]."""
    data = spelling.encode("ascii").ljust(17, b"\0")
    data += part.encode("ascii").ljust(4, b"\0")
    data += meaning.ljust(21, b"\0")
    assert len(data) == 42
    return data


class SerialLink:
    def __init__(self, port, baud, timeout):
        try:
            import serial
        except ImportError:
            raise SystemExit("pyserial is required for --port: pip install pyserial")
        self.port = serial.Serial(port, baud, timeout=timeout)

    def write(self, data):
        self.port.write(data)
        self.port.flush()

    def read(self, size):
        return self.port.read(size)

    def close(self):
        self.port.close()


class FakeLink:
    """Record-only link used by --dry-run."""

    def __init__(self):
        self.out = bytearray()

    def write(self, data):
        self.out.extend(data)

    def read(self, size):
        return ACK.to_bytes(1, "big") if size == 1 else b""

    def close(self):
        pass


def exchange(link, data, timeout):
    link.write(data)
    reply = b""
    deadline = time.time() + timeout
    while time.time() < deadline:
        chunk = link.read(1)
        if not chunk:
            continue
        code = chunk[0]
        if code == ACK:
            return True, ""
        if code == NAK:
            reason = link.read(1)
            return False, REASONS.get(reason, f"unknown reason {reason!r}")
    return False, "timeout"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("csv", nargs="?", default="data/vocab.csv")
    parser.add_argument("--port", help="serial port, e.g. COM3 or /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=9600)
    parser.add_argument("--timeout", type=float, default=2.0)
    parser.add_argument("--dry-run", nargs="?", const="-", metavar="BIN",
                        help="do not use a port; optionally write the frames to BIN")
    args = parser.parse_args()

    rows = vocab_gen.load_rows(args.csv)
    words = [encode_word(spelling, part, meaning) for spelling, part, meaning, _ in rows]
    frames = build_frames(words)
    print(f"{len(words)} words, {sum(map(len, frames))} bytes in {len(frames)} frames")

    if args.dry_run is not None:
        link = FakeLink()
        if args.dry_run != "-":
            pathlib.Path(args.dry_run).write_bytes(b"".join(frames))
            print(f"wrote frames to {args.dry_run}")
    else:
        if not args.port:
            raise SystemExit("either --port or --dry-run is required")
        link = SerialLink(args.port, args.baud, args.timeout)

    ok = 0
    try:
        for index, data in enumerate(frames):
            good, reason = exchange(link, data, args.timeout)
            if not good:
                print(f"frame {index} rejected: {reason}")
                exchange(link, frame(ABORT), args.timeout)
                raise SystemExit(1)
            ok += 1
            if index >= 2 and index < len(frames) - 1:
                print(f"\rreceived {index - 1}/{len(words)}", end="", flush=True)
    finally:
        link.close()
    print(f"\nACK {ok}/{len(frames)} frames, vocabulary committed")


if __name__ == "__main__":
    main()
