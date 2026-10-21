#!/usr/bin/env python3
"""
bimo_uinput.py - tiny virtual touchscreen for Linux (pure stdlib, uinput via
ctypes). Lets the BIMO display tap/drag on a Wayland or X desktop that has no
xdotool/ydotool. Needs write access to /dev/uinput (root, or the 'input'
group with a udev rule), so bimo-mirror.py runs it with `sudo -n`.

Protocol on stdin, one event per line:
    W H            screen size in pixels (sent first)
    T x y s        touch at pixel x,y ; s = 1 down, 2 move, 0 up
    K name         key: back home volup voldown  (mapped to Escape, Super, XF86 volume keys)
"""
import ctypes, fcntl, os, struct, sys, time

UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT, UI_SET_PROPBIT = 0x40045564, 0x40045565, 0x40045567, 0x4004556e
UI_DEV_CREATE, UI_DEV_DESTROY = 0x5501, 0x5502
UI_DEV_SETUP, UI_ABS_SETUP = 0x405c5503, 0x401c5504
EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
SYN_REPORT = 0
BTN_TOUCH, BTN_LEFT = 0x14a, 0x110
ABS_X, ABS_Y, ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y = 0, 1, 0x2f, 0x39, 0x35, 0x36
INPUT_PROP_DIRECT = 1
KEY_ESC, KEY_LEFTMETA, KEY_VOLUMEDOWN, KEY_VOLUMEUP, KEY_BACK, KEY_HOMEPAGE = 1, 125, 114, 115, 158, 172
KEYS = {"back": KEY_ESC, "home": KEY_LEFTMETA, "volup": KEY_VOLUMEUP, "voldown": KEY_VOLUMEDOWN, "recent": KEY_LEFTMETA}


class VTouch:
    def __init__(self, w, h):
        self.fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        for ev in (EV_SYN, EV_KEY, EV_ABS):
            fcntl.ioctl(self.fd, UI_SET_EVBIT, ev)
        for k in (BTN_TOUCH, BTN_LEFT) + tuple(KEYS.values()):
            fcntl.ioctl(self.fd, UI_SET_KEYBIT, k)
        for a in (ABS_X, ABS_Y, ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y):
            fcntl.ioctl(self.fd, UI_SET_ABSBIT, a)
        fcntl.ioctl(self.fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT)
        # uinput_setup: struct input_id {u16 bustype,vendor,product,version}; char name[80]; u32 ff_effects_max
        setup = struct.pack("<HHHH80sI", 0x03, 0x1d6b, 0xb1b0, 1, b"BIMO virtual touchscreen", 0)
        fcntl.ioctl(self.fd, UI_DEV_SETUP, setup)
        # uinput_abs_setup: u16 code; struct input_absinfo {s32 value,min,max,fuzz,flat,resolution}
        for code, mx in ((ABS_X, w - 1), (ABS_Y, h - 1), (ABS_MT_POSITION_X, w - 1), (ABS_MT_POSITION_Y, h - 1),
                         (ABS_MT_SLOT, 1), (ABS_MT_TRACKING_ID, 65535)):
            fcntl.ioctl(self.fd, UI_ABS_SETUP, struct.pack("<HxxiiiiiI", code, 0, 0, mx, 0, 0, 0))
        fcntl.ioctl(self.fd, UI_DEV_CREATE)
        self.tid = 0
        time.sleep(0.3)

    def emit(self, t, c, v):
        os.write(self.fd, struct.pack("<qqHHi", 0, 0, t, c, v))

    def syn(self):
        self.emit(EV_SYN, SYN_REPORT, 0)

    def touch(self, x, y, s):
        if s == 1:
            self.tid += 1
            self.emit(EV_ABS, ABS_MT_SLOT, 0); self.emit(EV_ABS, ABS_MT_TRACKING_ID, self.tid)
            self.emit(EV_ABS, ABS_MT_POSITION_X, x); self.emit(EV_ABS, ABS_MT_POSITION_Y, y)
            self.emit(EV_ABS, ABS_X, x); self.emit(EV_ABS, ABS_Y, y)
            self.emit(EV_KEY, BTN_TOUCH, 1); self.syn()
        elif s == 2:
            self.emit(EV_ABS, ABS_MT_SLOT, 0)
            self.emit(EV_ABS, ABS_MT_POSITION_X, x); self.emit(EV_ABS, ABS_MT_POSITION_Y, y)
            self.emit(EV_ABS, ABS_X, x); self.emit(EV_ABS, ABS_Y, y); self.syn()
        else:
            self.emit(EV_ABS, ABS_MT_SLOT, 0); self.emit(EV_ABS, ABS_MT_TRACKING_ID, -1)
            self.emit(EV_KEY, BTN_TOUCH, 0); self.syn()

    def key(self, name):
        k = KEYS.get(name)
        if k is None: return
        self.emit(EV_KEY, k, 1); self.syn(); time.sleep(0.03); self.emit(EV_KEY, k, 0); self.syn()


def main():
    vt = None
    for line in sys.stdin:
        p = line.split()
        if not p: continue
        try:
            if p[0] == "W" and vt is None:
                vt = VTouch(int(p[1]), int(p[2])); print("uinput ready", flush=True)
            elif p[0] == "T" and vt:
                vt.touch(int(p[1]), int(p[2]), int(p[3]))
            elif p[0] == "K" and vt:
                vt.key(p[1])
        except Exception as e:
            print("uinput error:", e, flush=True)


if __name__ == "__main__":
    main()
