#!/usr/bin/env python3
"""
bimo_agent.py - runs on BIMO's Raspberry Pi 5. Publishes the Pi's health and
BIMO's state to the display, and exposes controls the display can press.

Wire your own robot logic into the marked spots: telemetry() values, the
controls list, and on_control(). Everything else is plumbing.

    python3 bimo_agent.py                 # auto-discovers the display
    python3 bimo_agent.py --host 192.168.43.1
"""
import argparse
import os
import subprocess
import time
from bimohub import HubClient


def read(path, default=None):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return default


def cpu_temp():
    v = read("/sys/class/thermal/thermal_zone0/temp")
    return round(int(v) / 1000, 1) if v else None


def cpu_pct(prev):
    parts = read("/proc/stat", "cpu 0 0 0 0 0").split()[1:8]
    vals = list(map(int, parts))
    idle, total = vals[3] + vals[4], sum(vals)
    if prev:
        di, dt = idle - prev[0], total - prev[1]
        pct = 100 - (di * 100 / dt) if dt else 0
    else:
        pct = 0
    return round(pct), (idle, total)


def mem_pct():
    info = {}
    for line in read("/proc/meminfo", "").splitlines():
        k, v = line.split(":")[0], line.split()[1]
        info[k] = int(v)
    tot, avail = info.get("MemTotal", 1), info.get("MemAvailable", 0)
    return round((tot - avail) * 100 / tot)


def throttled():
    try:
        out = subprocess.check_output(["vcgencmd", "get_throttled"], timeout=2).decode()
        return out.strip().split("=")[-1]
    except Exception:
        return None


class Bimo:
    """Replace with the real robot interface."""
    def __init__(self):
        self.lights = 0
        self.speed = 40
        self.mode = "IDLE"

    def wave(self):
        self.mode = "WAVE"

    def stop(self):
        self.mode = "IDLE"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=None)
    ap.add_argument("--name", default="BIMO")
    args = ap.parse_args()

    bimo = Bimo()
    hub = HubClient(args.name, role="bimo", host=args.host, version="1.0")

    hub.controls([
        {"id": "lights", "label": "LIGHTS", "kind": "toggle", "group": "Body", "v": bimo.lights},
        {"id": "wave", "label": "WAVE", "kind": "button", "group": "Body"},
        {"id": "stop", "label": "STOP", "kind": "button", "group": "Body", "color": "alert"},
        {"id": "speed", "label": "Speed", "kind": "slider", "min": 0, "max": 100, "v": bimo.speed, "group": "Motion"},
        {"id": "say_hi", "label": "SAY HI", "kind": "button", "group": "Voice"},
        {"id": "reboot", "label": "REBOOT PI", "kind": "button", "group": "System", "color": "warn"},
    ])

    def on_control(cid, v):
        if cid == "lights": bimo.lights = v; hub.log(f"lights {'on' if v else 'off'}")
        elif cid == "wave": bimo.wave(); hub.log("waving")
        elif cid == "stop": bimo.stop(); hub.event("BIMO", "stopped", "warn")
        elif cid == "speed": bimo.speed = v; hub.log(f"speed {v}")
        elif cid == "say_hi": hub.log("hi benjamin"); hub.tone("ok")
        elif cid == "reboot": hub.event("BIMO", "rebooting pi", "warn"); os.system("sudo reboot")
    hub.on_control(on_control)
    hub.on_connect(lambda: hub.event("BIMO", "agent online", "info"))
    hub.start()

    prev = None
    while True:
        pct, prev = cpu_pct(prev)
        items = [
            {"k": "state", "label": "State", "v": bimo.mode},
            {"k": "cpu", "label": "Pi CPU", "v": pct, "u": "%", "min": 0, "max": 100},
            {"k": "mem", "label": "Pi RAM", "v": mem_pct(), "u": "%", "min": 0, "max": 100},
            {"k": "speed", "label": "Speed", "v": bimo.speed, "u": "%", "min": 0, "max": 100},
        ]
        t = cpu_temp()
        if t is not None:
            items.append({"k": "temp", "label": "Pi temp", "v": t, "u": "C", "min": 20, "max": 90})
        th = throttled()
        if th is not None:
            items.append({"k": "thr", "label": "Throttle", "v": "ok" if th == "0x0" else th})
        # --- add BIMO sensors here (battery from the S100 charger, IMU, ...) ---
        hub.telemetry_batch(items)
        time.sleep(2)


if __name__ == "__main__":
    main()
