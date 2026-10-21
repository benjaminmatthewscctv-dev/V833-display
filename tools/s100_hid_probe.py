r"""Poll a Spektrum Smart S100 charger over USB HID (ISDT debug protocol).

The S100 is an ISDT-made charger. It enumerates as USB HID, VID 0x28E9 PID 0x028A,
product string "SMART Device", and answers the read-only ISDT commands used by
https://github.com/maxried/isdttool. Verified 2026-10-11: version reply = S100,
HW 1.0.0.1, BL 2.0.0.1, App 1.0.0.11; metrics (0xDE) returns a 26-byte 0xDF packet.

The ISDT C4 field layout that isdttool uses does NOT match the S100 exactly
(it reports "charging / NiMH / AA" with nothing plugged in), so the raw hex is
printed so the fields can be mapped by watching what changes with a battery on.

Setup (Python 3.12):
    python -m venv env
    env\Scripts\pip install --only-binary=:all: hidapi
    env\Scripts\pip install --no-deps isdttool
    env\Scripts\python tools\s100_hid_probe.py [--loop SECONDS]
"""
import argparse
import sys
import time

import hid
from isdttool.charger import charger as C
from isdttool.charger.representation import parse_packet

VID, PID = 0x28E9, 0x028A


def query(ch, payload):
    ch.write_to_charger(bytearray(payload))
    return ch.read_packet()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--loop", type=float, default=0, help="poll metrics every N seconds")
    args = ap.parse_args()

    dev = hid.device()
    try:
        dev.open(VID, PID)
    except OSError as e:
        sys.exit(f"S100 not found on USB HID ({e})")
    ch = C.Charger(dev)

    ver = parse_packet(query(ch, [0xE0]))
    print(f"model={ver.get('model name')} hw={ver.get('hw version')} "
          f"bl={ver.get('bl version')} app={ver.get('app version')}")

    while True:
        for chan in (0, 1):
            raw = query(ch, [0xDE, chan])
            dec = parse_packet(raw)
            keep = {k: v for k, v in dec.items() if not k.startswith("_")}
            print(f"ch{chan} raw={bytes(raw).hex()}")
            print(f"    c4-decode={keep}")
            time.sleep(0.1)
        if not args.loop:
            break
        time.sleep(args.loop)


if __name__ == "__main__":
    main()
