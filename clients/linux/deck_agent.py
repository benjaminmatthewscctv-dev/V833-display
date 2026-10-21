#!/usr/bin/env python3
"""
deck_agent.py - runs on the cyberdeck (deckhub). The deck's side of the BIMO
display's hub: host health and the deck window's state as telemetry, the
deck's GPS receivers as position sources (the display's GPS view), and
controls: mirror the deck's screen (one output or every output together),
switch the deck window's tab or stats page from the display, switch the
display's own view, run shell shortcuts.

    python3 deck_agent.py --host 192.168.43.1           (or no --host: finds the display by beacon)
    python3 deck_agent.py --hub http://127.0.0.1:8130   (the cyberdeck app on this Pi; default)

The deck window's tabs are driven through the cyberdeck app's POST /ui/tab
(the window polls /state and follows); GPS comes from its GET /gps.
Add your own shortcuts in SHORTCUTS below.
"""
import argparse
import json
import os
import subprocess
import threading
import sys
import time
import urllib.request
from bimohub import HubClient
try:
    from deck_map import MapStream          # the map rendered here and streamed to the display (needs Pillow)
except Exception as _e:  # noqa
    MapStream = None; _map_err = str(_e)

# id -> (label, shell command).  Buttons appear in the "Shortcuts" group.
SHORTCUTS = {
    "update": ("UPDATE", "sudo apt update"),
    "wifi_scan": ("WIFI SCAN", "nmcli dev wifi list | head -20"),
    "lock": ("LOCK", "loginctl lock-session"),
}

# the deck window's tabs (pi/cyberdeck/front.html), in its order
TABS = [("stats", "STATS"), ("radar", "RADAR"), ("rad", "RAD"), ("map", "MAP"), ("mapset", "MAP SET"), ("cam", "CAM"),
        ("sniff", "SNIFF"), ("hmmd", "HMMD"), ("bimo", "BIMO"), ("studio", "STUDIO")]

HERE = os.path.dirname(os.path.abspath(__file__))


def read(path, default=""):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return default


def http_json(url, body=None, timeout=3):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(url, data=data, headers={"Content-Type": "application/json"} if data else {})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read().decode() or "{}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=None, help="the display (default: UDP beacon discovery)")
    ap.add_argument("--hub", default="http://127.0.0.1:8130", help="the cyberdeck app on this Pi (GPS, window tabs)")
    ap.add_argument("--name", default=os.uname().nodename if hasattr(os, "uname") else "deck")
    args = ap.parse_args()

    hub = HubClient(args.name, role="deck", host=args.host, version="1.1")
    mirror = {"proc": None, "mode": ""}

    controls = [
        {"id": "mirror", "label": "MIRROR SCREEN", "kind": "toggle", "group": "Display", "color": "accent"},
        {"id": "mirror_all", "label": "MIRROR ALL", "kind": "toggle", "group": "Display", "color": "accent"},
        {"id": "view_gps", "label": "GPS VIEW", "kind": "button", "group": "Display"},
        {"id": "view_radar", "label": "RADAR VIEW", "kind": "button", "group": "Display"},
        {"id": "view_deck", "label": "DECK VIEW", "kind": "button", "group": "Display"},
        {"id": "nav_stop", "label": "STOP NAV", "kind": "button", "group": "Navigation", "color": "alert"},
        {"id": "map", "label": "MAP STREAM", "kind": "toggle", "group": "Map", "color": "accent", "v": 1},
        {"id": "map_zoom_in", "label": "ZOOM +", "kind": "button", "group": "Map"},
        {"id": "map_zoom_out", "label": "ZOOM -", "kind": "button", "group": "Map"},
        {"id": "map_zoom_auto", "label": "ZOOM AUTO", "kind": "button", "group": "Map"},
        {"id": "map_heading", "label": "HEADING UP", "kind": "toggle", "group": "Map"},
    ]
    for tid, label in TABS:
        controls.append({"id": "tab_" + tid, "label": label, "kind": "button", "group": "Deck window", "color": "info"})
    controls.append({"id": "page_next", "label": "NEXT PAGE", "kind": "button", "group": "Deck window"})
    for cid, (label, _) in SHORTCUTS.items():
        controls.append({"id": cid, "label": label, "kind": "button", "group": "Shortcuts"})
    hub.controls(controls)

    # the map: rendered on this Pi from the cyberdeck app's position/route, streamed to the display's GPS view (role "map")
    gmap = {"m": None}
    def map_host():
        return args.host or (hub.display or {}).get("ip")
    if MapStream:
        gmap["m"] = MapStream(args.hub, map_host, log=lambda t: hub.log(t)); gmap["m"].start()
    else:
        hub.log("map stream unavailable: %s" % _map_err, "warn")

    def start_mirror(output):
        cmd = [sys.executable, os.path.join(HERE, "bimo-mirror.py")]
        if args.host: cmd += ["--host", args.host]
        if output: cmd += ["--output", output]
        # the agent usually runs headless (ssh/cron): hand the mirror the desktop session
        env = dict(os.environ)
        env.setdefault("XDG_RUNTIME_DIR", "/run/user/%d" % os.getuid())
        if os.path.exists(os.path.join(env["XDG_RUNTIME_DIR"], "wayland-0")): env.setdefault("WAYLAND_DISPLAY", "wayland-0")
        env.setdefault("DISPLAY", ":0")
        mirror["proc"] = subprocess.Popen(cmd, env=env); mirror["mode"] = output or "screen"
        hub.log("mirror started (%s)" % (output or "screen"))

    def stop_mirror():
        if mirror["proc"]:
            mirror["proc"].terminate(); mirror["proc"] = None
            hub.log("mirror stopped")
        mirror["mode"] = ""
        hub.state("mirror", 0); hub.state("mirror_all", 0)

    def on_control(cid, v):
        if cid in ("mirror", "mirror_all"):
            want = "all" if cid == "mirror_all" else ""
            if v:
                if mirror["proc"]: stop_mirror()
                start_mirror(want); hub.state("mirror" if want else "mirror_all", 0)
            elif mirror["proc"]: stop_mirror()
        elif cid == "view_radar": hub.view("radar")
        elif cid == "view_deck": hub.view("deck")
        elif cid == "view_gps": hub.view("gps")
        elif cid.startswith("map") and gmap["m"]:
            m = gmap["m"]
            if cid == "map": m.enabled = bool(v); hub.log("map stream %s" % ("on" if v else "off"))
            elif cid == "map_zoom_in": m.zoom_in()
            elif cid == "map_zoom_out": m.zoom_out()
            elif cid == "map_zoom_auto": m.zoom_reset()
            elif cid == "map_heading": m.heading_up = bool(v)
        elif cid == "nav_go":                                   # {"t":"cmd","id":"nav_go","text":"place or address"} from the GPS view
            try:
                r = http_json(args.hub + "/nav/go", {"to": str(v)}, timeout=20); hub.log("nav: %s" % (r.get("message") or r.get("error") or "ok"))
                hub.event("NAVIGATE", str(r.get("message") or r.get("error") or v)[:90], "info" if r.get("ok") else "warn")
            except Exception as e:  # noqa
                hub.log("nav: %s" % e, "warn")
        elif cid == "bimo_chat":                                # the display's BIMO view: the owner talking to him; the deck answers and trains him
            def converse(text=str(v)):
                try:
                    r = http_json(args.hub + "/bimo/converse", {"text": text, "speak": True, "surface": "display"}, timeout=150)
                    hub.send({"t": "chat", "who": "bimo", "text": str(r.get("text") or r.get("error") or "...")[:230]})
                    hub.log("bimo: %s" % (r.get("via") or "answered"))
                except Exception as e:  # noqa
                    hub.send({"t": "chat", "who": "bimo", "text": "(the deck could not reach me: %s)" % str(e)[:80]}); hub.log("bimo: %s" % e, "warn")
            threading.Thread(target=converse, daemon=True).start()
        elif cid == "nav_stop":
            try: r = http_json(args.hub + "/nav/stop", {}, timeout=10); hub.log("nav: %s" % (r.get("message") or "stopped"))
            except Exception as e: hub.log("nav: %s" % e, "warn")  # noqa
        elif cid.startswith("tab_") or cid == "page_next":
            body = {"page": "next"} if cid == "page_next" else {"tab": cid[4:]}
            try:
                http_json(args.hub + "/ui/tab", body); hub.log("deck window: %s" % (body.get("tab") or "next stats page"))
            except Exception as e:  # noqa
                hub.log("deck window: %s" % e, "warn")
        elif cid in SHORTCUTS:
            label, sh = SHORTCUTS[cid]
            hub.log(f"run: {sh}")
            try:
                out = subprocess.run(sh, shell=True, capture_output=True, text=True, timeout=60)
                for line in (out.stdout or out.stderr).splitlines()[:6]:
                    hub.log(line, "info" if out.returncode == 0 else "warn")
            except Exception as e:  # noqa
                hub.log(f"error: {e}", "err")
    hub.on_control(on_control)
    hub.start()

    # ---- the display's microphone (voice.c): TCP 5837, "BMV1 rate=16000 ch=1 name=..<newline>" + raw S16LE PCM to EOF.
    # The take goes to the cyberdeck app's /bimo/listen (faster-whisper -> BIMO -> spoken reply on the display); both lines
    # come back to the display's BIMO view as chat messages.
    def voice_take(c, peer):
        try:
            c.settimeout(20)
            f = c.makefile("rb"); hdr = f.readline().decode("utf-8", "replace").strip()
            if not hdr.startswith("BMV1"): c.close(); return
            pcm = bytearray()
            while True:
                d = c.recv(8192)
                if not d: break
                pcm += d
                if len(pcm) > 16000 * 2 * 20: break
            try: c.sendall(b"ok" + bytes([10]))
            except OSError: pass
            hub.log("voice: %.1f s from %s" % (len(pcm) / 32000.0, peer))
            if len(pcm) < 16000: hub.send({"t": "chat", "who": "bimo", "text": "(I heard nothing)"}); return
            req = urllib.request.Request(args.hub + "/bimo/listen?surface=display", data=bytes(pcm), headers={"Content-Type": "audio/pcm"}, method="POST")
            with urllib.request.urlopen(req, timeout=200) as r: res = json.loads(r.read().decode() or "{}")
            heard = str(res.get("heard") or "").strip()
            if heard: hub.send({"t": "chat", "who": "owner", "text": heard[:230]})
            hub.send({"t": "chat", "who": "bimo", "text": str(res.get("text") or res.get("error") or "(no answer)")[:230]})
            hub.log("voice: %s" % (res.get("via") or res.get("error") or "answered"))
        except Exception as e:  # noqa
            hub.send({"t": "chat", "who": "bimo", "text": "(voice failed: %s)" % str(e)[:80]}); hub.log("voice: %s" % e, "warn")
        finally:
            try: c.close()
            except OSError: pass

    def voice_listen():
        import socket
        ls = socket.socket(socket.AF_INET, socket.SOCK_STREAM); ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try: ls.bind(("", 5837)); ls.listen(2)
        except OSError as e: hub.log("voice port 5837: %s" % e, "warn"); return
        while True:
            c, peer = ls.accept()
            threading.Thread(target=voice_take, args=(c, peer[0]), daemon=True).start()
    threading.Thread(target=voice_listen, daemon=True).start()

    def gps_messages(rep):
        """the cyberdeck app's /gps -> one hub 'gps' message per receiver (src deck, recv uno-q|giga|phone)"""
        out = []
        for key, r in (rep.get("receivers") or {}).items():
            if not isinstance(r, dict): continue
            fix = int(r.get("fix") or 0)
            if (r.get("age_s") or 0) > 120 and not fix: continue              # a receiver that went quiet long ago
            m = {"t": "gps", "src": "deck", "recv": r.get("recv") or key, "fix": fix, "sats": int(r.get("sats") or 0), "vis": int(r.get("visible") or 0)}
            for k, kk in (("lat", "lat"), ("lon", "lon"), ("alt", "alt"), ("mph", "mph"), ("course", "course"), ("heading", "hdg"), ("hdop", "hdop"), ("acc_m", "acc")):
                v = r.get(k)
                if v is not None:
                    try: m[kk] = round(float(v), 6 if kk in ("lat", "lon") else 2)
                    except (TypeError, ValueError): pass
            if r.get("utc"):
                u = str(r["utc"]); m["utc"] = ("%s:%s:%s" % (u[0:2], u[2:4], u[4:6])) if len(u) >= 6 and u[:6].isdigit() else u[:11]
            out.append(m)
        return out

    def nav_message(n):
        """the cyberdeck app's /nav -> the hub 'nav' message (driving directions on the display)"""
        w = n.get("where") or {}
        return {"t": "nav", "active": bool(n.get("active")), "status": str(n.get("status") or "")[:15], "dest": str(n.get("dest") or "")[:47],
                "step": str(n.get("step_text") or "")[:71], "dist": str(n.get("step_dist") or "")[:15], "remaining": str(n.get("remaining") or "")[:15],
                "eta": str(n.get("eta") or "")[:15], "where": str(w.get("text") or "")[:63] if isinstance(w, dict) else ""}

    prev = None; last_gps = {}; last_gps_t = {}; last_slow = 0; last_nav = None; last_nav_t = 0; road_t = [0.0]; road_err = [0.0]
    while True:
        now = time.time()
        # ---- GPS at 2 Hz: every receiver, only when it changed
        try:
            rep = http_json(args.hub + "/gps", timeout=2)
            for m in gps_messages(rep):
                key = m["recv"]; sig = (m.get("utc"), m.get("lat"), m.get("lon"), m.get("mph"), m.get("fix"), m.get("sats"))
                if last_gps.get(key) != sig or now - last_gps_t.get(key, 0) > 5:      # changed, or a 5 s refresh so a restarted display catches up
                    last_gps[key] = sig; last_gps_t[key] = now; hub.send(m)
            window = rep.get("window"); pos = rep.get("position") or {}
        except Exception:
            rep = None; window = None; pos = {}

        # ---- driving directions, when they change (and every 10 s)
        try:
            n = http_json(args.hub + "/nav", timeout=2); m = nav_message(n)
            if m != last_nav or now - last_nav_t > 10: last_nav = m; last_nav_t = now; hub.send(m)
            if now - road_t[0] > 5:                                   # the road ahead for the display's map column: limit, speed, cameras / readers / reports
                road_t[0] = now
                try:
                    a = http_json(args.hub + "/gev/alerts", timeout=6)
                    rd = a.get("road") or {}
                    items = sorted([i for i in (a.get("items") or []) if isinstance(i, dict) and i.get("m") is not None], key=lambda i: i.get("m") or 0)[:8]
                    hub.send({"t": "road", "name": str(rd.get("name") or "")[:46], "limit": int(rd.get("limit_mph") or 0), "mph": int(a.get("mph") if a.get("mph") is not None else -1),
                              "over": bool(a.get("over")), "items": [{"k": str(i.get("kind") or "")[:11], "m": int(i.get("m") or 0), "t": str(i.get("title") or i.get("text") or "")[:54]} for i in items]})
                except Exception as e:  # noqa
                    if now - road_err[0] > 120: road_err[0] = now; hub.log("road: %s" % str(e)[:80], "warn")
        except Exception:
            pass

        # ---- host health + the deck window, every 2 s
        if now - last_slow >= 2:
            last_slow = now
            parts = read("/proc/stat", "cpu 0 0 0 0 0").split()[1:8]
            vals = list(map(int, parts)); idle, total = vals[3] + vals[4], sum(vals)
            pct = 0
            if prev and total != prev[1]:
                pct = round(100 - (idle - prev[0]) * 100 / (total - prev[1]))
            prev = (idle, total)
            info = {}
            for line in read("/proc/meminfo").splitlines():
                k, v = line.split(":")[0], line.split()[1]; info[k] = int(v)
            memp = round((info.get("MemTotal", 1) - info.get("MemAvailable", 0)) * 100 / info.get("MemTotal", 1))
            load = read("/proc/loadavg", "0 0 0").split()[0]
            temp = read("/sys/class/thermal/thermal_zone0/temp")
            batt = read("/sys/class/power_supply/BAT0/capacity") or read("/sys/class/power_supply/BAT1/capacity")
            items = [
                {"k": "cpu", "label": "CPU", "v": pct, "u": "%", "min": 0, "max": 100},
                {"k": "mem", "label": "RAM", "v": memp, "u": "%", "min": 0, "max": 100},
                {"k": "load", "label": "Load", "v": load},
                {"k": "mirror", "label": "Mirror", "v": mirror["mode"] if mirror["proc"] else "off"},
                {"k": "window", "label": "Deck window", "v": (window or "?").upper() if rep else "app offline"},
                {"k": "gps", "label": "GPS", "v": ("%s %d mph" % (pos.get("source") or "fix", round(float(pos.get("mph") or 0)))) if pos else ("no fix" if rep else "-")},
                {"k": "map", "label": "Map stream", "v": (("z%d " % gmap["m"].zoom) + ("hdg-up " if gmap["m"].heading_up else "") + gmap["m"].status[:28]) if gmap["m"] else "unavailable"},
            ]
            if temp: items.append({"k": "temp", "label": "Temp", "v": round(int(temp) / 1000), "u": "C", "min": 20, "max": 95})
            if batt: items.append({"k": "batt", "label": "Battery", "v": int(batt), "u": "%", "min": 0, "max": 100})
            hub.telemetry_batch(items)
            if mirror["proc"] and mirror["proc"].poll() is not None:
                mirror["proc"] = None; mirror["mode"] = ""; hub.state("mirror", 0); hub.state("mirror_all", 0)
        time.sleep(0.5)


if __name__ == "__main__":
    main()
