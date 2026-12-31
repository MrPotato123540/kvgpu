#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Type the keys of a script on a virtual kernel keyboard (needs /dev/uinput).

usage: uinput_keys.py KEYS DIRECTORY TEXT

KEYS has lines of "UPDATE KEY" at 60 updates a second. Typing starts when TEXT
appears in an hpl.log below DIRECTORY.
"""
import fcntl
import os
import struct
import sys
import time
from pathlib import Path

CODES = {"Down": 108, "Up": 103, "Left": 105, "Right": 106, "Return": 28, "K": 37, "V": 47}
EV_SYN, EV_KEY = 0, 1
UI_SET_EVBIT, UI_SET_KEYBIT, UI_DEV_CREATE = 0x40045564, 0x40045565, 0x5501


def main():
    steps = [line.split(None, 1) for line in Path(sys.argv[1]).read_text().splitlines() if line.strip()]
    fd = os.open("/dev/uinput", os.O_WRONLY)
    fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
    for code in range(1, 120):  # a full key set, so that it counts as a keyboard
        fcntl.ioctl(fd, UI_SET_KEYBIT, code)
    # struct uinput_user_dev: name, id (bus, vendor, product, version), ff_effects_max, 4 * ABS_CNT values
    os.write(fd, struct.pack("80sHHHHi256i", b"kvgpu test keyboard", 3, 1, 1, 1, 0, *([0] * 256)))
    fcntl.ioctl(fd, UI_DEV_CREATE)

    def send(kind, code, value):
        os.write(fd, struct.pack("qqHHi", 0, 0, kind, code, value))
        if kind == EV_KEY:
            os.write(fd, struct.pack("qqHHi", 0, 0, EV_SYN, 0, 0))

    deadline = time.time() + 50
    while not any(sys.argv[3] in p.read_text(errors="replace") for p in Path(sys.argv[2]).rglob("hpl.log")):
        if time.time() > deadline:
            sys.exit("the program never became ready")
        time.sleep(0.2)
    start = time.time() - int(steps[0][0]) / 60 + 1
    for update, key in steps:
        time.sleep(max(0.0, start + int(update) / 60 - time.time()))
        send(EV_KEY, CODES[key.strip()], 1)
        time.sleep(0.07)
        send(EV_KEY, CODES[key.strip()], 0)
    time.sleep(1)


if __name__ == "__main__":
    main()
