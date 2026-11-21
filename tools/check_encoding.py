#!/usr/bin/env python3
"""Reject source files whose encoding would corrupt GB2312 string literals.

Rules:
  * pure ASCII is always fine;
  * a file with non-ASCII bytes must be valid GB2312 and must NOT be valid
    UTF-8 (a UTF-8 Chinese source file would be fed to SDCC byte by byte);
  * byte 0xFF never appears in valid GB2312.
"""

import pathlib
import sys

SEARCH = ("src/*.c", "src/*.h", "inc/*.h")

# Generated ASCII-only tables must stay escaped: raw GB2312 bytes in a C string
# literal silently lose a byte when an editor or tool re-saves the file.
ASCII_ONLY = ("inc/vocab_builtin.h",)


def check(path):
    data = path.read_bytes()
    if path.name in {pathlib.Path(name).name for name in ASCII_ONLY}:
        if any(byte >= 0x80 for byte in data):
            return "must be pure ASCII (raw \\xNN escapes only)"
        return None
    if all(byte < 0x80 for byte in data):
        return None
    if b"\xff" in data:
        return "contains 0xFF, invalid GB2312"
    try:
        data.decode("utf-8")
    except UnicodeDecodeError:
        pass
    else:
        return "UTF-8 non-ASCII source, save it as GB2312"
    try:
        data.decode("gb2312")
    except UnicodeDecodeError as error:
        return f"invalid GB2312: {error}"
    return None


def main():
    failures = []
    for pattern in SEARCH:
        for path in sorted(pathlib.Path(".").glob(pattern)):
            problem = check(path)
            if problem:
                failures.append(f"{path}: {problem}")
    for failure in failures:
        print(failure)
    if failures:
        raise SystemExit(1)
    print("encoding check passed")


if __name__ == "__main__":
    main()
