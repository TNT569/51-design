#!/usr/bin/env python3
"""Upload data/vocab.csv to the word tester over the UART import protocol.

Frame: A5 | TYPE | LEN | PAYLOAD. The device answers 0x06 (ACK) or 0x15 + a
reason byte. Every frame is acknowledged before the next one is sent (the MCU
blocks on IAP inside a critical section, so pipelining would overrun its UART).
There is no checksum: frames are short and the PC tool is the only writer.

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
BEGIN, RECORD, END, ABORT = 0x02, 0x03, 0x04, 0x05
ACK, NAK = 0x06, 0x15
REASONS = {
    b"F": "format error",
    b"N": "not enough room",
    b"S": "save failed",
    b"T": "sequence error",
    b"A": "no import in progress",
}


def frame(kind, payload=b""):
    return bytes([FRAME_START, kind, len(payload)]) + payload


def record_payload(index, word):
    return bytes([index & 0xFF, index >> 8]) + word


def build_frames(rows):
    frames = [frame(BEGIN, bytes([len(rows), 0]))]
    for index, word in enumerate(rows):
        frames.append(frame(RECORD, record_payload(index, word)))
    frames.append(frame(END))
    return frames


def encode_word(spelling, part, meaning):
    """34-byte fixed Word record: spelling[17], part[4], meaning[13]."""
    data = spelling.encode("ascii").ljust(17, b"\0")
    data += part.encode("ascii").ljust(4, b"\0")
    data += meaning.ljust(13, b"\0")
    assert len(data) == 34
    return data


class SerialLink:
    def __init__(self, port, baud, timeout):
        try:
            import serial
        except ImportError:
            raise SystemExit("pyserial is required for --port: pip install pyserial")
        try:
            self.port = serial.Serial(port, baud, timeout=timeout)
        except serial.SerialException as error:
            raise SystemExit(f"cannot open {port}: {error}\n"
                             "(check the port name, the USB-TTL driver and that no "
                             "other program holds the port)")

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


def read_byte(link, deadline):
    while time.time() < deadline:
        chunk = link.read(1)
        if chunk:
            return chunk
    return b""


def exchange(link, data, timeout):
    deadline = time.time() + timeout
    link.write(data)
    code = read_byte(link, deadline)
    if code == bytes([ACK]):
        return True, ""
    if code == bytes([NAK]):
        reason = read_byte(link, deadline)
        return False, REASONS.get(reason, f"unknown reason {reason!r}")
    if not code:
        return False, (f"timeout after {timeout:g}s "
                       "(is the device on menu item 3, 热词库导入?)")
    return False, f"unexpected reply 0x{code[0]:02X}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("csv", nargs="?", default="data/vocab.csv")
    parser.add_argument("--port", help="serial port, e.g. COM3 or /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=9600)
    parser.add_argument("--timeout", type=float, default=2.0)
    parser.add_argument("--retries", type=int, default=4,
                        help="how often to repeat BEGIN while the device is not "
                             "yet listening (default 4)")
    parser.add_argument("--dry-run", nargs="?", const="-", metavar="BIN",
                        help="do not use a port; optionally write the frames to BIN")
    args = parser.parse_args()

    rows = vocab_gen.load_rows(args.csv)
    words = [encode_word(spelling, part, meaning) for spelling, part, meaning in rows]
    frames = build_frames(words)
    print(f"{len(words)} words, {sum(map(len, frames))} bytes in {len(frames)} frames")
    if args.dry_run is None and not args.port:
        raise SystemExit("either --port or --dry-run is required")

    if args.dry_run is not None:
        link = FakeLink()
        if args.dry_run != "-":
            pathlib.Path(args.dry_run).write_bytes(b"".join(frames))
            print(f"wrote frames to {args.dry_run}")
    else:
        print(f"device must be on menu item 3 (热词库导入) before sending")
        link = SerialLink(args.port, args.baud, args.timeout)

    ok = 0
    committed = False
    try:
        for index, data in enumerate(frames):
            good, reason = exchange(link, data, args.timeout)
            if not good and index == 0:
                # The device only serves UART while the import screen is open;
                # repeat BEGIN instead of failing on the first silent second.
                for attempt in range(1, args.retries):
                    print(f"\nno reply to BEGIN, retrying "
                          f"({attempt + 1}/{args.retries}) ...")
                    good, reason = exchange(link, data, args.timeout)
                    if good:
                        break
            if not good:
                print(f"\nframe {index} rejected: {reason}")
                exchange(link, frame(ABORT), args.timeout)
                raise SystemExit(1)
            ok += 1
            if 1 <= index <= len(words):
                print(f"\rreceived {index}/{len(words)}", end="", flush=True)
            elif index == len(words) + 1:
                committed = True
    finally:
        link.close()
    print()
    if args.dry_run is not None:
        print(f"dry run: {ok}/{len(frames)} frames acknowledged by the fake link; "
              f"nothing was sent")
    elif committed:
        print(f"ACK {ok}/{len(frames)} frames, vocabulary committed")
    else:
        print(f"ACK {ok}/{len(frames)} frames, but END was not reached")


if __name__ == "__main__":
    main()
