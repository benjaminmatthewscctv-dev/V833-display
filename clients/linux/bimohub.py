#!/usr/bin/env python3
"""
bimohub.py - client library for the BIMO display control bus (hub, TCP 5834).

Pure standard library. Works on the Pi 5, the cyberdeck, or any Linux/Windows
box. One JSON object per line in both directions.

    from bimohub import HubClient
    hub = HubClient("BIMO", role="bimo", host="192.168.43.1")   # host=None -> auto-discover
    hub.on_control(lambda cid, v: print("display pressed", cid, v))
    hub.controls([
        {"id": "lights", "label": "LIGHTS", "kind": "toggle", "group": "Body"},
        {"id": "wave",   "label": "WAVE",   "kind": "button", "group": "Body"},
        {"id": "speed",  "label": "Speed",  "kind": "slider", "min": 0, "max": 100, "v": 40},
    ])
    hub.start()
    while True:
        hub.telemetry("batt", 87, label="Battery", unit="%", min=0, max=100)
        hub.telemetry("state", "IDLE", label="State")
        time.sleep(2)

Messages (node -> display): hello, telemetry, controls, state, log, event,
radar, view, tone, ping.  (display -> node): hello, ctrl, pong.
"""
import json
import socket
import threading
import time
import sys

BEACON_PORT = 5832
HUB_PORT = 5834
MIRROR_PORT = 5833


def _port_open(ip, port, timeout=0.6):
    try:
        with socket.create_connection((ip, port), timeout=timeout): return True
    except OSError:
        return False


def _local_subnets():
    """the /24s of this host's non-loopback IPv4 addresses (phone hotspots, house LAN) - from /proc/net/route + a UDP trick"""
    nets = []
    try:
        import subprocess, re
        out = subprocess.run(["ip", "-4", "-o", "addr"], capture_output=True, text=True, timeout=5).stdout
        for m in re.finditer(r"inet (\d+\.\d+\.\d+)\.\d+/(\d+)", out):
            if m.group(1).startswith("127.") or m.group(1).startswith("100."): continue      # loopback, Tailscale
            if m.group(1) not in nets: nets.append(m.group(1))
    except Exception:
        pass
    return nets


def scan_for_display(port=HUB_PORT, hint_file=None):
    """No beacon (phone hotspots do not relay broadcasts between clients): try the address another helper found
    (~/bimo/.display_host), then sweep this host's /24s for an open hub port. Returns an ip or None."""
    import os
    hint = hint_file or os.path.expanduser("~/bimo/.display_host")
    try:
        ip = open(hint).read().strip().split()[0]
        if ip and not ip.startswith("127.") and _port_open(ip, port, 1.5): return ip
    except (OSError, IndexError):
        pass
    own = set()
    try:                                       # never this host itself: the deck's relay (display_audio.py) listens on the display's ports
        import subprocess, re
        for m in re.finditer(r"inet (\d+\.\d+\.\d+\.\d+)/", subprocess.run(["ip", "-4", "-o", "addr"], capture_output=True, text=True, timeout=5).stdout): own.add(m.group(1))
    except Exception:
        pass
    found = []
    for net in _local_subnets():
        lock = threading.Lock(); ths = []
        def probe(i):
            ip = "%s.%d" % (net, i)
            if ip not in own and _port_open(ip, port): 
                with lock: found.append(ip)
        for i in range(1, 255):
            t = threading.Thread(target=probe, args=(i,), daemon=True); t.start(); ths.append(t)
        for t in ths: t.join(3)
        if found: return sorted(found)[0]
    return None


def discover(timeout=6.0):
    """Listen for the display's UDP beacon. Returns dict or None."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    except (AttributeError, OSError):
        pass
    s.bind(("", BEACON_PORT))
    s.settimeout(timeout)
    try:
        data, addr = s.recvfrom(1024)
        info = json.loads(data.decode("utf-8", "replace"))
        info.setdefault("ip", addr[0])
        return info
    except (socket.timeout, ValueError):
        return None
    finally:
        s.close()


class HubClient:
    def __init__(self, name, role="other", host=None, port=HUB_PORT, version="1.0", verbose=True):
        self.name, self.role, self.host, self.port, self.version = name, role, host, port, version
        self.verbose = verbose
        self._sock = None
        self._lock = threading.Lock()
        self._controls = []
        self._on_control = None
        self._on_connect = None
        self._run = False
        self._thread = None
        self.connected = False
        self.display = {}

    # ---- callbacks ----
    def on_control(self, fn):
        """fn(control_id: str, value: int) called when the display changes a control."""
        self._on_control = fn

    def on_connect(self, fn):
        """fn() called after hello completes (re-register state here if needed)."""
        self._on_connect = fn

    # ---- lifecycle ----
    def start(self):
        self._run = True
        self._thread = threading.Thread(target=self._loop, daemon=True)
        self._thread.start()
        return self

    def stop(self):
        self._run = False
        self._close()

    def _log(self, *a):
        if self.verbose:
            print("[bimohub]", *a, file=sys.stderr)

    def _close(self):
        with self._lock:
            if self._sock:
                try:
                    self._sock.close()
                except OSError:
                    pass
            self._sock = None
            self.connected = False

    def _loop(self):
        while self._run:
            host = self.host
            if not host:
                self._log("discovering display ...")
                info = discover()
                if not info:
                    ip = scan_for_display(self.port)              # hotspots swallow the beacon: a hint file or a subnet sweep
                    if ip: info = {"ip": ip, "name": "BIMO-DISPLAY (scan)"}
                if not info:
                    time.sleep(2)
                    continue
                host = info["ip"]
                self.display = info
                self._log("found", info.get("name"), "at", host)
            try:
                s = socket.create_connection((host, self.port), timeout=5)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                try: s.setsockopt(socket.IPPROTO_TCP, getattr(socket, "TCP_USER_TIMEOUT", 18), 20000)   # unacked data > 20 s: the link is dead
                except OSError: pass
                s.settimeout(None)
            except OSError as e:
                self._log("connect failed:", e)
                time.sleep(3)
                continue
            with self._lock:
                self._sock = s
                self.connected = True
            self._log("connected to", host)
            self.send({"t": "hello", "name": self.name, "role": self.role, "ver": self.version})
            if self._controls:
                self.send({"t": "controls", "items": self._controls})
            if self._on_connect:
                try:
                    self._on_connect()
                except Exception as e:  # noqa
                    self._log("on_connect error:", e)
            buf = b""
            last_ping = last_rx = time.time()
            try:
                s.settimeout(1.0)
                while self._run:
                    try:
                        chunk = s.recv(4096)
                        if not chunk:
                            break
                        last_rx = time.time()
                        buf += chunk
                        while b"\n" in buf:
                            line, buf = buf.split(b"\n", 1)
                            self._handle(line)
                    except socket.timeout:
                        pass
                    if time.time() - last_ping > 10:
                        last_ping = time.time()
                        self.send({"t": "ping"})
                    if time.time() - last_rx > 35:            # the display answers every ping: silence means it moved or died
                        self._log("no reply from %s in 35 s: reconnecting" % host)
                        break
            except OSError as e:
                if self._run: self._log("link lost:", e)
            self._close()
            time.sleep(2)

    def _handle(self, line):
        try:
            m = json.loads(line.decode("utf-8", "replace"))
        except ValueError:
            return
        t = m.get("t")
        if t == "ctrl":
            cid, v = m.get("id"), m.get("v", 0)
            self._log("ctrl", cid, "=", v)
            if self._on_control:
                try:
                    self._on_control(cid, v)
                except Exception as e:  # noqa
                    self._log("on_control error:", e)
        elif t == "cmd":                      # a control with text: {"t":"cmd","id":"nav_go","text":"..."} -> on_control(id, text)
            cid, text = m.get("id"), str(m.get("text", ""))
            self._log("cmd", cid, "=", text[:60])
            if self._on_control:
                try:
                    self._on_control(cid, text)
                except Exception as e:  # noqa
                    self._log("on_control error:", e)
        elif t == "hello":
            self.display.update(m)

    # ---- sending ----
    def send(self, obj):
        data = (json.dumps(obj, separators=(",", ":")) + "\n").encode("utf-8")
        with self._lock:
            if not self._sock:
                return False
            try:
                self._sock.sendall(data)
                return True
            except OSError:
                return False

    def telemetry(self, key, value, label=None, unit=None, min=None, max=None):
        item = {"k": key, "v": value}
        if label is not None: item["label"] = label
        if unit is not None: item["u"] = unit
        if min is not None: item["min"] = min
        if max is not None: item["max"] = max
        return self.send({"t": "telemetry", **item})

    def telemetry_batch(self, items):
        return self.send({"t": "telemetry", "items": items})

    def controls(self, items):
        """Register the controls the display should render. kind: button|toggle|slider."""
        self._controls = items
        return self.send({"t": "controls", "items": items})

    def state(self, control_id, value):
        """Report a control's value changed on the node side (keeps the display in sync)."""
        for c in self._controls:
            if c.get("id") == control_id:
                c["v"] = value
        return self.send({"t": "state", "id": control_id, "v": value})

    def log(self, msg, lvl="info"):
        return self.send({"t": "log", "lvl": lvl, "msg": str(msg)[:90]})

    def event(self, title, msg="", lvl="info"):
        """Toast on the display + event feed. lvl: info|warn|alert"""
        return self.send({"t": "event", "title": title, "msg": msg, "lvl": lvl})

    def radar(self, band=None, freq=None, strength=None, direction="front", alert=True,
              muted=None, speed=None, limit=None, mode=None, text=None):
        m = {"t": "radar", "alert": bool(alert)}
        if band is not None: m["band"] = band
        if freq is not None: m["freq"] = freq
        if strength is not None: m["str"] = int(strength)
        if direction: m["dir"] = direction
        if muted is not None: m["muted"] = bool(muted)
        if speed is not None: m["speed"] = int(speed)
        if limit is not None: m["limit"] = int(limit)
        if mode is not None: m["mode"] = mode
        if text is not None: m["text"] = text
        return self.send(m)

    def radar_clear(self):
        return self.send({"t": "radar", "alert": False})

    def view(self, name):
        """Switch the display to a view: deck|mirror|cams|radar|bimo|cyberdeck|studio|system"""
        return self.send({"t": "view", "name": name})

    def tone(self, name="notify"):
        return self.send({"t": "tone", "name": name})


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(description="BIMO hub smoke test")
    ap.add_argument("--host", default=None, help="display address (default: auto-discover)")
    ap.add_argument("--port", type=int, default=HUB_PORT)
    ap.add_argument("--name", default="hub-test")
    ap.add_argument("--role", default="deck")
    ap.add_argument("--view", default=None, help="switch the display to this view on connect")
    ap.add_argument("--wifi", nargs="+", metavar=("SSID", "PASSWORD"), default=None,
                    help="make the display JOIN this wifi network (STA mode) and exit")
    ap.add_argument("--ap", nargs="+", metavar=("SSID", "PASSWORD"), default=None,
                    help="make the display run its own access point with this name/password and exit")
    ap.add_argument("--bssid", default="", help="with --wifi: lock to this access point MAC (for SSIDs served by several routers)")
    ap.add_argument("--avoid", default="", help="with --wifi: space-separated access point MACs never to join (a rogue AP using your SSID)")
    ap.add_argument("--status", action="store_true", help="just connect, print the display's hello, and exit")
    args = ap.parse_args()
    if args.wifi or args.ap or args.status:
        hub = HubClient(args.name, role="other", host=args.host, port=args.port).start()
        for _ in range(100):
            if hub.connected: break
            time.sleep(0.1)
        if not hub.connected: sys.exit("could not reach the display")
        if args.wifi:
            hub.send({"t": "wifi", "mode": "sta", "ssid": args.wifi[0], "pass": args.wifi[1] if len(args.wifi) > 1 else "", "bssid": args.bssid, "avoid": args.avoid})
            print("display told to join", args.wifi[0], "- it drops its own AP; find it via the beacon or the SYSTEM page")
        elif args.ap:
            hub.send({"t": "wifi", "mode": "ap", "ssid": args.ap[0], "pass": args.ap[1] if len(args.ap) > 1 else ""})
            print("display told to run AP", args.ap[0])
        time.sleep(1.0); print("display:", hub.display); hub.stop(); sys.exit(0)
    hub = HubClient(args.name, role=args.role, host=args.host, port=args.port)
    hub.on_control(lambda cid, v: (print("display ->", cid, v), hub.log(f"ctrl {cid}={v}")))
    hub.controls([
        {"id": "rec", "label": "RECORD", "kind": "toggle", "group": "Stream", "color": "alert"},
        {"id": "live", "label": "GO LIVE", "kind": "toggle", "group": "Stream", "color": "alert"},
        {"id": "scene_cam", "label": "Scene: Cam", "kind": "button", "group": "Scenes"},
        {"id": "scene_desk", "label": "Scene: Desk", "kind": "button", "group": "Scenes"},
        {"id": "mic", "label": "Mic gain", "kind": "slider", "min": 0, "max": 100, "v": 60, "group": "Audio"},
    ])
    hub.start()
    if args.view:                      # just switch the view and leave (the smoke test below would keep sending test events)
        for _ in range(100):
            if hub.connected: break
            time.sleep(0.1)
        if not hub.connected: sys.exit("could not reach the display")
        hub.view(args.view); time.sleep(0.8); hub.stop(); print("display switched to", args.view); sys.exit(0)
    i = 0
    while True:
        hub.telemetry_batch([
            {"k": "cpu", "label": "CPU", "v": 20 + (i * 7) % 60, "u": "%", "min": 0, "max": 100},
            {"k": "temp", "label": "Temp", "v": 45 + (i % 9), "u": "C", "min": 20, "max": 90},
            {"k": "batt", "label": "Battery", "v": 100 - (i % 100), "u": "%", "min": 0, "max": 100},
            {"k": "state", "label": "State", "v": ["IDLE", "ACTIVE", "SLEEP"][i % 3]},
        ])
        if i % 15 == 5:
            hub.event("Test event", f"tick {i}", "info")
        i += 1
        time.sleep(2)
