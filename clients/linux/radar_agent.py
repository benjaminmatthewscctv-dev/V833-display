#!/usr/bin/env python3
"""
radar_agent.py - radar detector bridge for the cyberdeck.

Reads alerts from a detector and pushes them to the display (hub role
"radar"), which shows the red/amber banner on every view, plays the tone
pattern, logs history, and sends MUTE / MODE back here.

Input sources (--source):
  sim     : built-in simulation (demo / UI testing)
  serial  : a serial line protocol, one alert per line, e.g.
              "ALERT K 24.150 6 FRONT"   "ALERT Ka 34.700 9 REAR"   "CLEAR"
            Map your detector's protocol in parse_line(). Valentine One (ESP),
            Uniden R-series (via their data port) and the Escort/BLE adapters
            can all be mapped to these five fields.
  stdin   : same line protocol from stdin (pipe anything in).

    python3 radar_agent.py --source sim
    python3 radar_agent.py --source serial --port /dev/ttyUSB0 --baud 115200
"""
import argparse
import random
import sys
import time
from bimohub import HubClient

MODES = ["city", "highway", "auto"]


def parse_line(line):
    """Return ("alert", band, freq, strength, direction) or ("clear",) or None."""
    p = line.strip().split()
    if not p:
        return None
    if p[0].upper() == "CLEAR":
        return ("clear",)
    if p[0].upper() == "ALERT" and len(p) >= 5:
        band = p[1]
        band = {"KA": "Ka", "K": "K", "X": "X", "L": "Laser", "LASER": "Laser"}.get(band.upper(), band)
        return ("alert", band, float(p[2]), int(p[3]), p[4].lower())
    return None


def simulate():
    """Yields parsed events like a real detector would."""
    while True:
        time.sleep(random.uniform(6, 14))
        band = random.choice(["K", "K", "Ka", "X", "Laser"])
        freq = {"K": 24.150, "Ka": random.choice([33.8, 34.7, 35.5]), "X": 10.525, "Laser": 0.0}[band]
        direction = random.choice(["front", "front", "rear", "side"])
        for s in [2, 4, 6, 8, 9, 7, 4, 2]:
            yield ("alert", band, freq, s, direction)
            time.sleep(0.7)
        yield ("clear",)


def serial_lines(port, baud):
    try:
        import serial
    except ImportError:
        sys.exit("pip install pyserial")
    with serial.Serial(port, baud, timeout=1) as ser:
        while True:
            line = ser.readline().decode(errors="replace")
            if line:
                ev = parse_line(line)
                if ev:
                    yield ev


def stdin_lines():
    for line in sys.stdin:
        ev = parse_line(line)
        if ev:
            yield ev


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=None)
    ap.add_argument("--source", default="sim", choices=["sim", "serial", "stdin"])
    ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--name", default="radar")
    args = ap.parse_args()

    state = {"muted": False, "mode": "auto", "speed": 0, "limit": 0}
    hub = HubClient(args.name, role="radar", host=args.host, version="1.0")
    hub.controls([
        {"id": "mute", "label": "MUTE", "kind": "toggle", "group": "Radar", "color": "alert"},
    ])

    def on_control(cid, v):
        if cid == "mute":
            state["muted"] = bool(v)
            hub.radar(alert=False, muted=state["muted"]) if False else None
            hub.send({"t": "radar", "alert": None, "muted": state["muted"]}) if False else None
            hub.log(f"mute {'on' if v else 'off'}")
            # TODO: send mute to the detector hardware here
        elif cid == "mode":
            state["mode"] = MODES[int(v) % 3]
            hub.log(f"mode {state['mode']}")
            # TODO: send mode to the detector hardware here
    hub.on_control(on_control)
    hub.on_connect(lambda: hub.radar(alert=False, mode=state["mode"], muted=state["muted"]))
    hub.start()

    src = simulate() if args.source == "sim" else serial_lines(args.port, args.baud) if args.source == "serial" else stdin_lines()
    for ev in src:
        if ev[0] == "clear":
            hub.radar_clear()
        else:
            _, band, freq, strength, direction = ev
            hub.radar(band=band, freq=freq, strength=strength, direction=direction, alert=True,
                      muted=state["muted"], mode=state["mode"],
                      speed=state["speed"] or None, limit=state["limit"] or None,
                      text=f"{band} {freq:.3f} GHz" if freq else "LASER")


if __name__ == "__main__":
    main()
