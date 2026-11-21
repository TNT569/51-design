#!/usr/bin/env python3
"""End-to-end UI check in uCsim (no EEPROM, no UART).

Build with `make sim` first, then run this script with `s51` on PATH. It drives
the four keys over P1 and compares the 4x16 DDRAM rows captured by the
simulator display backend, decoded as GB2312.
"""

import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
IMAGE = ROOT / "build" / "sim" / "main.hex"
MAP = ROOT / "build" / "sim" / "main.map"

KEY_UP, KEY_DOWN, KEY_OK, KEY_CANCEL = 0, 1, 2, 3
SHORT_STEPS = 28000
IDLE_STEPS = 160000
LONG_STEPS = 600000


class Screen:
    def __init__(self, address):
        self.address = address
        # The firmware uses the 8052's 256-byte internal XRAM (the same RAM the
        # STC89C52RC has), so the simulator keeps its xram chip enabled.
        self.commands = ["step 60000"]
        self.expected = []

    def press(self, key, rows=None, long=False):
        pins = 0xFF ^ (1 << key)
        self.commands.extend([
            f"set hardware port[1] {pins:#x}",
            f"step {LONG_STEPS if long else SHORT_STEPS}",
            "set hardware port[1] 0xff",
            f"step {IDLE_STEPS}",
        ])
        if rows is not None:
            self.commands.append(self.dump())
            self.expected.append(expect(rows))

    def dump(self):
        return (f"dump iram {self.address:#x} "
                f"{self.address + 63:#x} 64")

    def rows(self, *rows):
        self.commands.append(self.dump())
        self.expected.append(expect(rows))


def expect(rows):
    """Rows are GB2312 strings padded to exactly 16 DDRAM bytes with spaces."""
    padded = []
    for row in rows:
        data = row.encode("gb2312")
        if len(data) > 16:
            raise SystemExit(f"row too wide ({len(data)} bytes): {row!r}")
        padded.append(data.ljust(16, b" "))
    return padded


def symbol_address():
    match = re.search(r"^\s+([0-9A-F]+)\s+_lcd_sim_screen",
                      MAP.read_text(encoding="utf-8"), re.M)
    if not match:
        raise SystemExit("lcd_sim_screen not found; run `make sim` first")
    return int(match.group(1), 16)


def run(screen):
    screen.commands.append("quit")
    result = subprocess.run(
        ["s51", "-q", "-t", "C52", "-X", "11059200", "-c", "-", str(IMAGE)],
        input="\n".join(screen.commands) + "\n",
        capture_output=True, text=True, timeout=120, check=True,
    )
    dumps = re.findall(
        rf"0x0*{screen.address:x}[ \t]+((?:[0-9a-f]{{2}} ){{63}}[0-9a-f]{{2}})",
        result.stdout)
    received = []
    for dump in dumps:
        data = bytes.fromhex(dump)
        received.append([data[row * 16:(row + 1) * 16] for row in range(4)])
    return received


def main():
    menu = [" >1.每日背词".strip(), " 2.重点错词(00)", " 3.热词库导入",
            " 4.清空/设置"]
    screen = Screen(symbol_address())
    screen.rows(*menu)

    # Daily round: word 1 has a two page meaning.
    screen.press(KEY_OK, ["[001/012]普通", "abandon", "v.", "[按OK看释义]"])
    screen.press(KEY_DOWN, ["[002/012]普通", "accurate", "a.", "[按OK看释义]"])
    screen.press(KEY_UP, ["[001/012]普通", "abandon", "v.", "[按OK看释义]"])
    screen.press(KEY_OK, ["[001/012] v.", "abandon", "放弃,遗弃,抛弃,",
                          "1/2 X记错 V掌握"])
    screen.press(KEY_DOWN, ["[001/012] v.", "abandon", "舍弃",
                            "2/2 X记错 V掌握"])
    screen.press(KEY_UP, ["[001/012] v.", "abandon", "放弃,遗弃,抛弃,",
                          "1/2 X记错 V掌握"])
    # Judge the first word as known: next ungraded word follows after 300 ms.
    screen.press(KEY_OK, ["[002/012]普通", "accurate", "a.", "[按OK看释义]"])
    # Second word answered wrong, so the error book gets one entry.
    screen.press(KEY_OK, ["[002/012] a.", "accurate", "准确的,精确的",
                          "X记错 V掌握"])
    screen.press(KEY_CANCEL, ["[003/012]普通", "benefit", "n.", "[按OK看释义]"])
    # Leave to the menu: the error counter must show one wrong word.
    screen.press(KEY_CANCEL, [" >1.每日背词".strip(), " 2.重点错词(01)",
                              " 3.热词库导入", " 4.清空/设置"])
    # Error book: enter, remove the only word, menu counter returns to 00.
    screen.press(KEY_DOWN, [" 1.每日背词", ">2.重点错词(01)", " 3.热词库导入",
                            " 4.清空/设置"])
    screen.press(KEY_OK, ["[错词01/01]", "accurate", "a.", "[按OK看释义]"])
    screen.press(KEY_OK, ["[错词01/01]", "accurate", "准确的,精确的",
                          "X保留 V消灭"])
    screen.press(KEY_OK, [" 1.每日背词", ">2.重点错词(00)", " 3.热词库导入",
                          " 4.清空/设置"])

    # Back to the daily round: it resumes at the saved word, so the two words
    # graded before are counted as done and only the rest is asked again.
    screen.press(KEY_UP, [">1.每日背词", " 2.重点错词(00)", " 3.热词库导入",
                          " 4.清空/设置"])
    screen.press(KEY_OK, ["[003/012]普通", "benefit", "n.", "[按OK看释义]"])

    # Finish the round: OK/OK for every remaining word until the result page.
    remaining = 10
    for _ in range(remaining):
        screen.press(KEY_OK)  # reveal
        screen.press(KEY_OK)  # mark known
    screen.rows("已答:12 掌握:12", "正确率:100%", "", "OK:重测 X:菜单")

    actual = run(screen)
    if actual != screen.expected:
        for index, (want, got) in enumerate(zip(screen.expected, actual)):
            if want != got:
                print(f"screen {index} mismatch")
                print("  expected:", [w.decode("gb2312", "replace") for w in want])
                print("  received:", [g.decode("gb2312", "replace") for g in got])
        if len(actual) != len(screen.expected):
            print(f"expected {len(screen.expected)} dumps, got {len(actual)}")
        raise SystemExit(1)
    print(f"verified {len(actual)} screens in the 12864 simulator UI")


if __name__ == "__main__":
    main()
