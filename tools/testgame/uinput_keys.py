#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Play an input script on a virtual kernel keyboard and mouse (needs /dev/uinput).

usage: uinput_keys.py KEYS DIRECTORY TEXT

KEYS has lines of "UPDATE KEY", "UPDATE Move X Y" and "UPDATE Click" at 60
updates a second. It starts when TEXT appears in an hpl.log below DIRECTORY.
"""
import fcntl
import os
import struct
import sys
import time
from pathlib import Path

CODES = {"Down": 108, "Up": 103, "Left": 105, "Right": 106, "Return": 28, "K": 37, "V": 47}
EV_SYN, EV_KEY, EV_REL = 0, 1, 2
BTN_LEFT, BTN_RIGHT = 0x110, 0x111
UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_RELBIT, UI_DEV_CREATE = 0x40045564, 0x40045565, 0x40045566, 0x5501


def create(name, bits):
    """A new input device; bits lists (request, value)."""
    fd = os.open("/dev/uinput", os.O_WRONLY)
    for request, value in bits:
        fcntl.ioctl(fd, request, value)
    # struct uinput_user_dev: name, id (bus, vendor, product, version), ff_effects_max, 4 * ABS_CNT values
    os.write(fd, struct.pack("80sHHHHi256i", name, 3, 1, 1, 1, 0, *([0] * 256)))
    fcntl.ioctl(fd, UI_DEV_CREATE)
    return fd


def send(fd, *events):
    for kind, code, value in (*events, (EV_SYN, 0, 0)):
        os.write(fd, struct.pack("qqHHi", 0, 0, kind, code, value))


def main():
    steps = [line.strip().split(None, 1) for line in Path(sys.argv[1]).read_text().splitlines() if line.strip()]
    # A full key set, so that it counts as a keyboard.
    keyboard = create(b"kvgpu test keyboard", [(UI_SET_EVBIT, EV_KEY)] + [(UI_SET_KEYBIT, c) for c in range(1, 120)])
    mouse = create(b"kvgpu test mouse", [
        (UI_SET_EVBIT, EV_KEY), (UI_SET_KEYBIT, BTN_LEFT), (UI_SET_KEYBIT, BTN_RIGHT),
        (UI_SET_EVBIT, EV_REL), (UI_SET_RELBIT, 0), (UI_SET_RELBIT, 1)])

    deadline = time.time() + 50
    while not any(sys.argv[3] in p.read_text(errors="replace") for p in Path(sys.argv[2]).rglob("hpl.log")):
        if time.time() > deadline:
            sys.exit("the program never became ready")
        time.sleep(0.2)
    start = time.time() - int(steps[0][0]) / 60 + 1
    for update, step in steps:
        time.sleep(max(0.0, start + int(update) / 60 - time.time()))
        if step.startswith("Move"):
            x, y = map(int, step.split()[1:])
            send(mouse, (EV_REL, 0, x), (EV_REL, 1, y))
            continue
        fd, code = (mouse, BTN_LEFT) if step == "Click" else (keyboard, CODES[step])
        send(fd, (EV_KEY, code, 1))
        time.sleep(0.07)
        send(fd, (EV_KEY, code, 0))
    time.sleep(1)


if __name__ == "__main__":
    main()
