#!/usr/bin/env python3
"""
test-wifi.py - after the display has joined your wifi, find it from this PC
via its UDP beacon and exercise the hub and the mirror stream over wifi.

    python deploy\test-wifi.py                 # discover, hub hello, 20 s desktop mirror
    python deploy\test-wifi.py --ip 10.0.0.42  # skip discovery
"""
import argparse, json, os, socket, subprocess, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "clients", "linux"))
from bimohub import discover, HubClient

ap = argparse.ArgumentParser()
ap.add_argument("--ip", default=None)
ap.add_argument("--seconds", type=int, default=20)
args = ap.parse_args()

ip = args.ip
if not ip:
    print("listening for the display's beacon on UDP 5832 (up to 20 s) ...")
    info = discover(20)
    if not info:
        sys.exit("no beacon heard: is this PC on the same wifi as the display?")
    ip = info["ip"]; print("beacon:", info)

t0 = time.time()
try:
    s = socket.create_connection((ip, 5834), timeout=5)
    s.sendall((json.dumps({"t": "hello", "name": "pc-wifi-test", "role": "other"}) + "\n").encode())
    s.settimeout(3); line = s.recv(512).decode(errors="replace").strip(); s.close()
    print("hub over wifi: %s (%.0f ms)" % (line, (time.time() - t0) * 1000))
except OSError as e:
    sys.exit("hub connect failed: %s" % e)

hub = HubClient("pc-wifi-test", role="deck", host=ip).start()
time.sleep(1)
hub.view("mirror")
print("streaming the desktop to %s for %d s ..." % (ip, args.seconds))
cmd = ["ffmpeg", "-v", "error", "-f", "gdigrab", "-framerate", "12", "-i", "desktop", "-vf", "scale=1280:-2",
       "-pix_fmt", "yuvj420p", "-q:v", "7", "-t", str(args.seconds), "-f", "mjpeg", "tcp://%s:5833" % ip]
rc = subprocess.call(cmd)
print("ffmpeg exit", rc)
hub.view("deck"); time.sleep(0.5); hub.stop()
print("done - the display's MIRROR view should have shown this desktop; check SYSTEM > ABOUT & LOG for 'mirror:' lines")
