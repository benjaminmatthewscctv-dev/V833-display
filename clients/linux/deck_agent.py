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
import urllib.error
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
    radar_hub = HubClient("Rad", role="radar", host=args.host, version="1.2")
    mirror = {"proc": None, "mode": ""}

    radar_controls = [
        {"id": "mute", "label": "MUTE", "kind": "toggle", "group": "Radar", "color": "alert"},
        {"id": "test", "label": "TEST TONE", "kind": "button", "group": "Radar", "color": "info"},
        {"id": "false", "label": "MARK FALSE", "kind": "button", "group": "Radar"},
        {"id": "clear", "label": "CLEAR HIST", "kind": "button", "group": "Radar"},
        {"id": "voldn", "label": "VOL -", "kind": "button", "group": "Radar"},
        {"id": "volup", "label": "VOL +", "kind": "button", "group": "Radar"},
    ]
    radar_hub.controls(radar_controls)

    def on_radar_control(cid, v):
        try:
            if cid == "mute":
                want = bool(v)
                try:
                    http_json("http://127.0.0.1:8097/mute", {"muted": want}, timeout=2)
                except Exception:
                    http_json(args.hub + "/action", {"verb": "MUTE"}, timeout=2)
                radar_hub.state("mute", 1 if want else 0)
                radar_hub.log("radar %s" % ("muted" if want else "unmuted"))
            elif cid in ("test", "false", "clear", "voldn", "volup"):
                r = http_json(args.hub + "/action", {"verb": cid.upper()}, timeout=3)
                radar_hub.log("radar %s: %s" % (cid, r.get("message") or "ok"))
        except Exception as e:
            radar_hub.log("radar ctl %s: %s" % (cid, e), "warn")

    radar_hub.on_control(on_radar_control)
    radar_hub.start()

    controls = [
        {"id": "mirror", "label": "MIRROR SCREEN", "kind": "toggle", "group": "Display", "color": "accent"},
        {"id": "mirror_all", "label": "MIRROR ALL", "kind": "toggle", "group": "Display", "color": "accent"},
        {"id": "brightness", "label": "BRIGHTNESS", "kind": "slider", "group": "Display", "min": 5, "max": 100, "v": 75},
        {"id": "volume", "label": "VOLUME", "kind": "slider", "group": "Display", "min": 0, "max": 100, "v": 70},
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
        elif cid == "brightness":
            try: http_json(args.hub + "/screen", {"brightness": int(v)}); hub.log("brightness %d%%" % int(v))
            except Exception as e: hub.log("brightness: %s" % e, "warn")
        elif cid == "volume":
            try: http_json(args.hub + "/screen", {"volume": int(v), "muted": False}); hub.log("volume %d%%" % int(v))
            except Exception as e: hub.log("volume: %s" % e, "warn")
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
        """the cyberdeck app's /gps -> hub 'gps' messages.
        IMPORTANT: V833 hub.c keys gps[] slots by (node, src), NOT recv!
        So 'src': 'deck' MUST only carry the best/fused receiver (never overwritten by an idle fix=0 receiver),
        and individual receivers use distinct src names ('giga', 'pi-hat', 'tracker')."""
        out = []
        recs = rep.get("receivers") or {}
        pos = rep.get("position") or {}

        def build_msg(r, src_name, recv_name):
            fix = int(r.get("fix") or 0)
            m = {"t": "gps", "src": src_name[:15], "recv": recv_name[:15], "fix": fix,
                 "sats": int(r.get("sats") or 0), "vis": int(r.get("visible") or 0)}
            for k, kk in (("lat", "lat"), ("lon", "lon"), ("alt", "alt"), ("mph", "mph"), ("course", "course"), ("heading", "hdg"), ("hdop", "hdop"), ("acc_m", "acc")):
                v = r.get(k)
                if v is not None:
                    try: m[kk] = round(float(v), 6 if kk in ("lat", "lon") else 2)
                    except (TypeError, ValueError): pass
            if r.get("utc"):
                u = str(r["utc"]); m["utc"] = ("%s:%s:%s" % (u[0:2], u[2:4], u[4:6])) if len(u) >= 6 and u[:6].isdigit() else u[:11]
            return m

        # 1. Send individual hardware receivers FIRST under distinct 'src' names with fix capped at 1 so they appear in the
        #    V833 SOURCES strip without competing against the fused 'deck' slot in hub_gps_best().
        for key, src_name in (("giga", "giga"), ("pi_hat", "pi-hat"), ("tracker", "tracker")):
            r = recs.get(key)
            if not isinstance(r, dict): continue
            fix = 1 if int(r.get("fix") or 0) > 0 else 0
            if (r.get("age_s") or 0) > 120 and not fix: continue
            r_sub = dict(r, fix=fix)
            out.append(build_msg(r_sub, src_name, str(r.get("recv") or src_name)))

        # 2. Determine the sticky, smoothed fused receiver for 'src': 'deck' and send it LAST with fix=3 (3D DGPS priority)
        #    so hub_gps_best() on the V833 display always locks onto the authoritative smoothed Cyberdeck speed/position
        #    and never oscillates between phone GPS and individual receivers.
        best_r = None
        for cand_key in ("main", "giga", "pi_hat", "tracker", "hub", "phone"):
            c = recs.get(cand_key)
            if isinstance(c, dict) and int(c.get("fix") or 0) > 0 and c.get("lat") is not None and c.get("lon") is not None:
                best_r = dict(c)
                break
        if best_r is not None and isinstance(pos, dict) and pos.get("lat") is not None and pos.get("lon") is not None:
            best_r["lat"] = pos["lat"]
            best_r["lon"] = pos["lon"]
            if pos.get("mph") is not None:
                best_r["mph"] = pos["mph"]
            if pos.get("heading") is not None:
                best_r["heading"] = pos["heading"]
            best_r["fix"] = 3
        elif best_r is None and isinstance(pos, dict) and pos.get("lat") is not None and pos.get("lon") is not None:
            best_r = {"fix": 3, "lat": pos["lat"], "lon": pos["lon"], "mph": pos.get("mph"), "heading": pos.get("heading"),
                      "sats": 4, "visible": 4, "recv": pos.get("source") or "deck"}
        if best_r is None:
            # No receiver has a fix yet: pick the one with the most satellites/visibility for 'deck'
            cands = [c for c in recs.values() if isinstance(c, dict)]
            if cands:
                cands.sort(key=lambda c: (int(c.get("sats") or 0), int(c.get("visible") or 0)), reverse=True)
                best_r = dict(cands[0], fix=0)
        if best_r is not None:
            out.append(build_msg(best_r, "deck", str(best_r.get("recv") or "deck")))
        return out

    def nav_message(n):
        """the cyberdeck app's /nav -> the hub 'nav' message (driving directions on the display)"""
        w = n.get("where") or {}
        return {"t": "nav", "active": bool(n.get("active")), "status": str(n.get("status") or "")[:15], "dest": str(n.get("dest") or "")[:47],
                "step": str(n.get("step_text") or "")[:71], "dist": str(n.get("step_dist") or "")[:15], "remaining": str(n.get("remaining") or "")[:15],
                "eta": str(n.get("eta") or "")[:15], "where": str(w.get("text") or "")[:63] if isinstance(w, dict) else ""}

    prev = None; last_gps = {}; last_gps_t = {}; last_slow = 0; last_nav = None; last_nav_t = 0; road_t = [0.0]; road_err = [0.0]
    last_radar_sig = [None]; last_radar_t = [0.0]; last_radar_mute = [None]; last_limit = [0]; radar_summary = ["scanning"]
    last_road_payload = [{"t": "road", "name": "", "limit": 0, "mph": -1, "over": False, "items": []}]
    pos_shared = [{}]

    def http_json_any(url, timeout=1.2):
        try:
            return http_json(url, timeout=timeout)
        except urllib.error.HTTPError as e:
            try:
                return json.loads(e.read().decode() or "{}")
            except Exception:
                return {}
        except Exception:
            return {}

    def radar_fast_loop():
        """Dedicated 10 Hz (100 ms) radar loop so alerts show up INSTANTANEOUSLY on both the V833 RADAR view
        and the V833 GPS Map view ('t': 'road' AHEAD column + event banner)."""
        was_alert = False
        last_br = {}
        last_br_t = 0.0
        while True:
            t0 = time.time()
            try:
                disp_ip = (hub.display or {}).get("ip")
                if disp_ip and not radar_hub.host:
                    radar_hub.host = disp_ip
                rv = http_json_any(args.hub + "/radar", timeout=0.8)
                if t0 - last_br_t >= 0.4 or not last_br:
                    last_br_t = t0
                    br_new = http_json_any("http://127.0.0.1:8097/status", timeout=0.8)
                    if isinstance(br_new, dict) and br_new:
                        last_br = br_new
                br = last_br
                alert_str = str(rv.get("alert") or br.get("alert") or "").strip()
                is_alert = bool(alert_str)
                band = str(rv.get("band") or br.get("band") or "Ka")
                freq = rv.get("freq_ghz") if rv.get("freq_ghz") is not None else br.get("freq")
                try:
                    freq = round(float(freq), 3) if freq is not None else None
                except Exception:
                    freq = None
                try:
                    pct = float(rv.get("strength") if rv.get("strength") is not None else (br.get("strength") or 0))
                except Exception:
                    pct = 0.0
                bars = 0 if pct <= 0 else max(1, min(9, int(round(pct * 9.0 / 100.0))))
                if is_alert and bars < 1:
                    bars = 1
                direction = str(rv.get("direction") or br.get("direction") or "front").lower() or "front"
                muted = bool(rv.get("muted") if "muted" in rv else br.get("muted"))
                verdict = str(br.get("verdict") or rv.get("mode") or "scanning")
                link = str(br.get("link") or rv.get("source") or "live")
                synth = br.get("synth_mhz")
                rssi_v = br.get("rssi_max_v") if br.get("rssi_max_v") is not None else br.get("rssi_v")
                mode_str = ("%s/%s" % (verdict, link))[:15]
                pos = pos_shared[0] or {}
                spd = round(float(pos.get("mph") or 0)) if pos and pos.get("mph") is not None else None
                lim = last_limit[0] if last_limit[0] > 0 else None
                if is_alert:
                    r_text = "%s | %s %.0f%%" % (alert_str, ("%.3f GHz" % freq) if freq else band, pct)
                    radar_summary[0] = "ALERT: %s (%.0f%%)" % (alert_str, pct)
                else:
                    r_text = "%s %s | LO %sMHz | %sV (%s)" % (
                        band or "--",
                        ("%.2fG" % freq) if freq else "",
                        ("%.0f" % float(synth)) if synth else "?",
                        ("%.3f" % float(rssi_v)) if rssi_v is not None else "?",
                        verdict,
                    )
                    radar_summary[0] = "%s %s (%s)" % (band or "--", ("%.2f GHz" % freq) if freq else "", verdict)
                rsig = (is_alert, band, freq, bars, direction, muted, mode_str, spd, lim, r_text[:63])
                if rsig != last_radar_sig[0] or t0 - last_radar_t[0] >= 1.5:
                    last_radar_sig[0] = rsig
                    last_radar_t[0] = t0
                    radar_hub.radar(
                        band=band,
                        freq=freq,
                        strength=bars,
                        direction=direction,
                        alert=is_alert,
                        muted=muted,
                        mode=mode_str,
                        speed=spd,
                        limit=lim,
                        text=r_text[:63],
                    )
                    # Immediately push to V833 GPS Map ('t': 'road') when alert starts, changes, or clears!
                    if is_alert or was_alert:
                        base_road = dict(last_road_payload[0])
                        base_items = [it for it in (base_road.get("items") or []) if it.get("k") != "detection" or it.get("m", 0) > 0]
                        if is_alert:
                            alert_item = {
                                "k": "detection",
                                "m": 0,
                                "t": ("LASER %s (%s)" % (direction.upper(), alert_str))[:54] if band.lower() == "laser" else ("RADAR %s %s (%.0f%%)" % (band.upper(), ("%.3fGHz" % freq) if freq else alert_str, pct))[:54],
                            }
                            base_items.insert(0, alert_item)
                        base_road["items"] = base_items[:8]
                        if spd is not None:
                            base_road["mph"] = int(spd)
                        last_road_payload[0] = base_road
                        hub.send(base_road)
                was_alert = is_alert
                if muted != last_radar_mute[0]:
                    last_radar_mute[0] = muted
                    radar_hub.state("mute", 1 if muted else 0)
            except Exception:
                pass
            elapsed = time.time() - t0
            if elapsed < 0.10:
                time.sleep(0.10 - elapsed)

    threading.Thread(target=radar_fast_loop, daemon=True).start()

    while True:
        now = time.time()
        disp_ip = (hub.display or {}).get("ip")
        if disp_ip and not radar_hub.host:
            radar_hub.host = disp_ip

        # ---- GPS at 2 Hz: every receiver, only when it changed
        try:
            rep = http_json(args.hub + "/gps", timeout=2)
            for m in gps_messages(rep):
                key = m["src"] + ":" + m["recv"]
                sig = (m.get("utc"), m.get("lat"), m.get("lon"), m.get("mph"), m.get("fix"), m.get("sats"))
                if last_gps.get(key) != sig or now - last_gps_t.get(key, 0) > 5:      # changed, or a 5 s refresh so a restarted display catches up
                    last_gps[key] = sig; last_gps_t[key] = now; hub.send(m)
            window = rep.get("window"); pos = rep.get("position") or {}
            pos_shared[0] = pos
        except Exception:
            rep = None; window = None; pos = {}

        # ---- driving directions, when they change (and every 10 s), and road ahead every 2 s
        try:
            n = http_json(args.hub + "/nav", timeout=2); m = nav_message(n)
            if m != last_nav or now - last_nav_t > 10: last_nav = m; last_nav_t = now; hub.send(m)
            if now - road_t[0] > 2.0:                                 # the road ahead for the display's map column: limit, speed, cameras / readers / reports / radar
                road_t[0] = now
                try:
                    a = http_json(args.hub + "/gev/alerts", timeout=4)
                    rd = a.get("road") or {}
                    last_limit[0] = int(rd.get("limit_mph") or 0)
                    items = sorted([i for i in (a.get("items") or []) if isinstance(i, dict) and i.get("m") is not None], key=lambda i: i.get("m") or 0)[:8]
                    road_items = [{"k": str(i.get("kind") or "")[:11], "m": int(i.get("m") or 0), "t": str(i.get("title") or i.get("text") or "")[:54]} for i in items]
                    # Preserve any active radar/laser detection item at the top of road_items
                    prev_det = [it for it in (last_road_payload[0].get("items") or []) if it.get("k") == "detection" and it.get("m", 0) == 0]
                    if prev_det and last_radar_sig[0] and last_radar_sig[0][0]:
                        road_items = prev_det + [it for it in road_items if it.get("k") != "detection" or it.get("m", 0) > 0]
                    road_msg = {"t": "road", "name": str(rd.get("name") or "")[:46], "limit": int(rd.get("limit_mph") or 0), "mph": int(a.get("mph") if a.get("mph") is not None else -1),
                                "over": bool(a.get("over")), "items": road_items[:8]}
                    last_road_payload[0] = road_msg
                    hub.send(road_msg)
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
                {"k": "radar", "label": "Radar", "v": radar_summary[0][:36]},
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
