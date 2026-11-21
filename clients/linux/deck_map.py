#!/usr/bin/env python3
"""
deck_map.py - the cyberdeck's map, rendered on the Pi and streamed to the
BIMO display as pictures (no screen capture): map tiles around the deck's
position, the route being navigated, the destination, the deck itself, and
instantaneous radar alert overlays.
The display shows it in its GPS view (MAP mode) as a native map panel.

Runs inside deck_agent.py (MapStream thread) or on its own:

    python3 deck_map.py --host 192.168.43.1 [--hub http://127.0.0.1:8130]

Tiles: CARTO dark (default, matches the display) or OpenStreetMap, cached
under ~/bimo/tiles so a road driven once stays available offline. Frames go
to the display's mirror port (5833) with the framed protocol, hello role
"map"; the display never lists a "map" source among its screen mirrors.
"""
import argparse
import io
import json
import math
import os
import socket
import struct
import threading
import time
import urllib.request

from PIL import Image, ImageDraw, ImageEnhance, ImageFont

TILE_STYLES = {
    # CARTO's basemaps answer with an "API KEY REQUIRED" tile since 2025 unless you have a key: osm is the default
    "osm":   ("https://tile.openstreetmap.org/{z}/{x}/{y}.png", "(c) OpenStreetMap contributors"),
    "dark":  ("https://a.basemaps.cartocdn.com/dark_all/{z}/{x}/{y}.png", "(c) OpenStreetMap, (c) CARTO"),
    "light": ("https://a.basemaps.cartocdn.com/light_all/{z}/{x}/{y}.png", "(c) OpenStreetMap, (c) CARTO"),
}
UA = "bimo-deck-map/1.0 (cyberdeck; benjaminmatthewscctv@gmail.com)"
CACHE = os.path.expanduser("~/bimo/tiles")
DEFAULT_CENTER = (34.7304, -86.5861)          # Huntsville, until the deck has a fix
MAGIC = b"BMR1"
T_JPEG, T_HELLO, T_PING, T_TOUCH, T_KEY, T_ACK, T_PONG, T_BYE = 1, 2, 3, 4, 5, 6, 7, 8


def http_json(url, timeout=3):
    with urllib.request.urlopen(url, timeout=timeout) as r:
        return json.loads(r.read().decode() or "{}")


def tile_xy(lat, lon, z):
    """fractional tile coordinates of a point at zoom z"""
    n = 2 ** z
    x = (lon + 180.0) / 360.0 * n
    la = math.radians(lat)
    y = (1.0 - math.log(math.tan(la) + 1.0 / math.cos(la)) / math.pi) / 2.0 * n
    return x, y


class Tiles:
    """tile images: memory, then ~/bimo/tiles, then the tile server (a plain dark tile when offline)"""
    def __init__(self, style="dark"):
        self.style = style if style in TILE_STYLES else "osm"
        self.url, self.credit = TILE_STYLES[self.style]
        self.mem = {}; self.order = []; self.lock = threading.Lock(); self.fails = {}
        self.blank = Image.new("RGB", (256, 256), (40, 44, 52))

    def get(self, z, x, y):
        n = 2 ** z
        if y < 0 or y >= n: return self.blank
        x %= n
        key = (self.style, z, x, y)
        with self.lock:
            im = self.mem.get(key)
        if im is not None: return im
        path = os.path.join(CACHE, self.style, str(z), str(x), "%d.png" % y)
        im = None
        if os.path.exists(path):
            try: im = Image.open(path).convert("RGB")
            except Exception: im = None
        if im is None and time.time() - self.fails.get(key, 0) > 60:
            try:
                req = urllib.request.Request(self.url.format(z=z, x=x, y=y), headers={"User-Agent": UA})
                with urllib.request.urlopen(req, timeout=6) as r: data = r.read()
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path + ".tmp", "wb") as f: f.write(data)
                os.replace(path + ".tmp", path)
                im = Image.open(io.BytesIO(data)).convert("RGB")
            except Exception:
                self.fails[key] = time.time(); im = None
        if im is None: return self.blank
        if self.style == "osm":
            im = ImageEnhance.Brightness(im).enhance(0.55)
        with self.lock:
            self.mem[key] = im; self.order.append(key)
            while len(self.order) > 400: self.mem.pop(self.order.pop(0), None)
        return im


class MapRenderer:
    def __init__(self, w=960, h=640, style="osm"):
        self.w, self.h = max(320, (w // 16) * 16), max(240, (h // 16) * 16)
        self.tiles = Tiles(style)
        self._grid_key = None
        self._grid_im = None
        try: self.font = ImageFont.load_default(size=17); self.font_sm = ImageFont.load_default(size=13)
        except TypeError: self.font = self.font_sm = ImageFont.load_default()

    def render(self, center, zoom, heading_up=False, heading=None, route=(), dest=None, pos=None, note="", credit=True, radar_alert=""):
        """center (lat, lon); zoom int; route [[lat, lon], ...]; dest (lat, lon, label); pos {lat, lon, mph, heading}"""
        w, h = self.w, self.h
        rot = (heading or 0.0) if (heading_up and heading is not None) else 0.0
        # a stitched square big enough to rotate and still cover the frame
        side = int(math.hypot(w, h)) + 2 if rot else max(w, h)
        cx, cy = tile_xy(center[0], center[1], zoom)
        px, py = cx * 256.0, cy * 256.0                      # centre in world pixels
        x0, y0 = px - side / 2.0, py - side / 2.0              # top-left of the stitched square
        tx0, ty0 = int(math.floor(x0 / 256)), int(math.floor(y0 / 256))
        tx1, ty1 = int(math.floor((x0 + side) / 256)), int(math.floor((y0 + side) / 256))
        gkey = (self.tiles.style, zoom, tx0, ty0, tx1, ty1, len(self.tiles.order))
        if self._grid_key != gkey or self._grid_im is None:
            gw, gh = (tx1 - tx0 + 1) * 256, (ty1 - ty0 + 1) * 256
            grid = Image.new("RGB", (gw, gh), (40, 44, 52))
            for ty in range(ty0, ty1 + 1):
                for tx in range(tx0, tx1 + 1):
                    grid.paste(self.tiles.get(zoom, tx, ty), ((tx - tx0) * 256, (ty - ty0) * 256))
            self._grid_im = grid
            self._grid_key = (self.tiles.style, zoom, tx0, ty0, tx1, ty1, len(self.tiles.order))
        ox, oy = int(x0 - tx0 * 256), int(y0 - ty0 * 256)
        canvas = self._grid_im.crop((ox, oy, ox + side, oy + side))
        d = ImageDraw.Draw(canvas)
        def P(lat, lon):
            x, y = tile_xy(lat, lon, zoom); return (x * 256.0 - x0, y * 256.0 - y0)
        if route and len(route) > 1:
            pts = [P(a, b) for a, b in route]
            d.line(pts, fill=(10, 12, 16), width=9); d.line(pts, fill=(242, 163, 58), width=5)
        if dest:
            x, y = P(dest[0], dest[1])
            d.ellipse((x - 9, y - 9, x + 9, y + 9), fill=(240, 78, 78), outline=(255, 255, 255), width=2)
        if rot:
            canvas = canvas.rotate(rot, resample=Image.BILINEAR, center=(side / 2.0, side / 2.0))
            d = ImageDraw.Draw(canvas)
        # crop the frame out of the (rotated) square
        fx, fy = (side - w) / 2.0, (side - h) / 2.0
        frame = canvas.crop((int(fx), int(fy), int(fx) + w, int(fy) + h))
        d = ImageDraw.Draw(frame)
        if pos and pos.get("lat") is not None:
            # the deck: an arrow at the centre pointing its heading (north-up) or straight up (heading-up)
            mx, my = w / 2.0, h / 2.0
            hd = 0.0 if rot else float(pos.get("heading") or 0.0)
            a = math.radians(hd)
            def R(dx, dy): return (mx + dx * math.cos(a) - dy * math.sin(a), my + dx * math.sin(a) + dy * math.cos(a))
            tri = [R(0, -16), R(11, 12), R(0, 6), R(-11, 12)]
            if radar_alert:
                d.ellipse((mx - 36, my - 36, mx + 36, my + 36), outline=(235, 50, 50), width=3)
            d.polygon(tri, fill=(255, 255, 255), outline=(10, 12, 16))
            d.ellipse((mx - 26, my - 26, mx + 26, my + 26), outline=(235, 50, 50) if radar_alert else (76, 194, 255), width=2)
        else:
            mx, my = w / 2.0, h / 2.0
            d.ellipse((mx - 7, my - 7, mx + 7, my + 7), outline=(120, 135, 150), width=2)
        # scale bar (bottom left): metres per pixel at this latitude
        mpp = 156543.03 * math.cos(math.radians(center[0])) / (2 ** zoom)
        for miles in (0.1, 0.25, 0.5, 1, 2, 5, 10):
            L = miles * 1609.344 / mpp
            if L >= 70: break
        d.line((16, h - 18, 16 + L, h - 18), fill=(235, 240, 245), width=3)
        d.text((16, h - 38), ("%g mi" % miles), fill=(235, 240, 245), font=self.font_sm)
        if credit: d.text((w - 170, h - 18), self.tiles.credit, fill=(120, 135, 150), font=self.font_sm)
        if radar_alert:
            d.rectangle((10, 8, w - 10, 42), fill=(195, 24, 34), outline=(255, 210, 210), width=2)
            d.text((20, 15), radar_alert[:56], fill=(255, 255, 255), font=self.font)
        elif note:
            d.text((16, 12), note, fill=(242, 163, 58), font=self.font)
        d.text((w - 54, 48 if radar_alert else 12), "z%d" % zoom, fill=(120, 135, 150), font=self.font_sm)
        if rot: d.text((w - 54, 66 if radar_alert else 30), "HDG", fill=(120, 135, 150), font=self.font_sm)
        buf = io.BytesIO(); frame.save(buf, "JPEG", quality=74, subsampling=2, optimize=False)
        return buf.getvalue()


class MapStream(threading.Thread):
    """renders the map from the cyberdeck app's state and streams it to the display's mirror port as role 'map'"""
    def __init__(self, hub_url, host_getter, w=960, h=640, style="osm", log=print):
        super().__init__(daemon=True)
        w, h = max(320, (w // 16) * 16), max(240, (h // 16) * 16)
        self.hub = hub_url.rstrip("/"); self.host_getter = host_getter; self.log = log
        self.r = MapRenderer(w, h, style); self.w, self.h = w, h
        self.zoom_auto = True; self.zoom = 15; self.heading_up = False; self.enabled = True
        self.status = "starting"; self.frames = 0; self.last_center = None; self.route = []; self.route_t = None
        self._stop = False; self._sock = None
        self._state_lock = threading.Lock()
        self._state_ev = threading.Event()
        self._state = (None, None, "", 0.0, "")

    # ---- controls (from the display, through deck_agent)
    def zoom_in(self): self.zoom_auto = False; self.zoom = min(18, self.zoom + 1); self._state_ev.set()
    def zoom_out(self): self.zoom_auto = False; self.zoom = max(8, self.zoom - 1); self._state_ev.set()
    def zoom_reset(self): self.zoom_auto = True; self._state_ev.set()
    def stop(self): self._stop = True; self._state_ev.set(); self._close()

    def _close(self):
        s, self._sock = self._sock, None
        if s:
            try: s.close()
            except OSError: pass

    def _outq(self):
        s = self._sock
        if not s: return 0
        try:
            import fcntl, termios
            return struct.unpack("i", fcntl.ioctl(s.fileno(), termios.TIOCOUTQ, bytes(4)))[0]
        except Exception:
            return 0

    def _send(self, t, payload=b""):
        s = self._sock
        if not s: return False
        try: s.sendall(MAGIC + struct.pack("<BBHI", t, 0, 0, len(payload)) + payload); return True
        except OSError: self._close(); return False

    def _connect(self):
        host = self.host_getter()
        if not host: self.status = "no display address yet"; return False
        try:
            s = socket.create_connection((host, 5833), timeout=5)
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            try:
                s.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 163840)
                s.setsockopt(socket.IPPROTO_IP, socket.IP_TOS, 0x10)
                s.setsockopt(socket.IPPROTO_TCP, 12, 1)  # TCP_QUICKACK
            except OSError:
                pass
            s.settimeout(None)
        except OSError as e:
            self.status = "connect failed: %s" % e; return False
        self._sock = s
        hello = {"name": "deck map", "role": "map", "w": self.w, "h": self.h, "touch": False}
        self._send(T_HELLO, json.dumps(hello).encode())
        threading.Thread(target=self._rx, args=(s,), daemon=True).start()
        self.status = "streaming to %s" % host; self.log("map: streaming to %s" % host)
        return True

    def _rx(self, s):
        """the display's side of the stream: pongs, ACK canvas resize, and BYE when it closes the session"""
        try:
            while self._sock is s:
                h = b""
                while len(h) < 12:
                    c = s.recv(12 - len(h))
                    if not c: return
                    h += c
                if h[:4] != MAGIC: return
                t, _, _, n = struct.unpack("<BBHI", h[4:])
                p = b""
                while len(p) < n:
                    c = s.recv(n - len(p))
                    if not c: return
                    p += c
                if t == T_BYE: self.log("map: display closed the map stream"); self.enabled = False; return
                if t == T_ACK:
                    try:
                        j = json.loads(p.decode(errors="replace") or "{}")
                        nw = (int(j.get("w") or 0) // 16) * 16
                        nh = (int(j.get("h") or 0) // 16) * 16
                        if nw >= 320 and nh >= 240 and (nw, nh) != (self.w, self.h):
                            self.w, self.h = nw, nh
                            self.r.w, self.r.h = nw, nh
                            self._state_ev.set()
                    except Exception:
                        pass
        except OSError:
            pass
        finally:
            if self._sock is s: self._close()

    def _poll_radar_alert(self):
        try:
            r = http_json(self.hub + "/radar", timeout=0.45)
            if r.get("alert"):
                b = str(r.get("band") or r.get("alert") or "RADAR").upper()
                fq = (" %.3f GHz" % float(r["freq_ghz"])) if r.get("freq_ghz") else ""
                st = int(r.get("strength") or 0)
                return "RADAR ALERT: %s%s (%d%%)" % (b, fq, st)
        except Exception:
            pass
        return ""

    def _inputs(self, poll_nav=True):
        pos = None; dest = getattr(self, "_last_dest", None); note = ""; moving_mph = 0.0
        try:
            g = http_json(self.hub + "/gps", timeout=1.2)
            p = g.get("position") or {}
            if p.get("lat") is not None: pos = p; moving_mph = float(p.get("mph") or 0)
            else:
                rs = g.get("receivers") or {}
                best = None
                for r in rs.values():
                    if r.get("lat") and abs(float(r["lat"])) > 0.01 and (best is None or (r.get("fix") or 0) > (best.get("fix") or 0)): best = r
                if best: pos = {"lat": best["lat"], "lon": best["lon"], "mph": 0, "heading": best.get("heading") or best.get("course"), "stale": True}; note = "last known position (no fix)"
                else: note = "no GPS fix"
        except Exception:
            note = "cyberdeck app offline"
        if poll_nav:
            try:
                n = http_json(self.hub + "/nav", timeout=1.5)
                dest = (float(n["dest_lat"]), float(n["dest_lon"]), n.get("dest") or "") if (n.get("active") and n.get("dest_lat") is not None) else None
                self._last_dest = dest
                rt = n.get("route_t") if n.get("active") else None
                if rt != self.route_t:
                    self.route_t = rt
                    self.route = [(float(a), float(b)) for a, b in (http_json(self.hub + "/gev/route", timeout=3).get("points") or [])] if rt else []
                if not n.get("active"): self.route = []
            except Exception:
                pass
        radar_alert = self._poll_radar_alert()
        return pos, dest, note, moving_mph, radar_alert

    def _poll_loop(self):
        last_nav_t = 0.0
        prev_sig = None
        while not self._stop:
            if not self._sock or not self.enabled:
                time.sleep(0.25)
                continue
            now = time.time()
            do_nav = (now - last_nav_t) >= 1.0
            if do_nav: last_nav_t = now
            st = self._inputs(poll_nav=do_nav)
            with self._state_lock:
                self._state = st
            pos, dest, note, mph, radar_alert = st
            sig = (round(float((pos or {}).get("lat") or 0), 5),
                   round(float((pos or {}).get("lon") or 0), 5),
                   round(float((pos or {}).get("heading") or 0), 1),
                   bool(dest), self.route_t, note, radar_alert)
            if sig != prev_sig:
                prev_sig = sig
                self._state_ev.set()
            time.sleep(0.065 if (mph >= 1.5 or radar_alert) else 0.18)

    @staticmethod
    def external():
        """another renderer owns the display's map (deckhub's deck-display-map unit writes its pid to ~/bimo/.map_external while connected)"""
        p = os.path.expanduser("~/bimo/.map_external")
        try:
            pid = int(open(p).read().strip() or 0)
        except (OSError, ValueError):
            return False
        try: os.kill(pid, 0); return True
        except OSError: return False

    def run(self):
        last_key = None; last_sent = 0; next_ping = 0
        threading.Thread(target=self._poll_loop, daemon=True).start()
        while not self._stop:
            if self.external():
                if self._sock: self.log("map: standing down, deck-display-map owns the map")
                self._close(); self.status = "external map (deck-display-map)"; time.sleep(2); continue
            if not self.enabled:
                self._close(); self.status = "off"; time.sleep(1); continue
            if not self._sock and not self._connect():
                time.sleep(3); continue
            with self._state_lock:
                pos, dest, note, mph, radar_alert = self._state
            if pos is None and not note and last_sent == 0:
                pos, dest, note, mph, radar_alert = self._inputs(poll_nav=True)
                with self._state_lock:
                    self._state = (pos, dest, note, mph, radar_alert)
            if pos: center = (float(pos["lat"]), float(pos["lon"])); self.last_center = center
            elif self.last_center: center = self.last_center
            elif dest: center = (dest[0], dest[1])
            else: center = DEFAULT_CENTER
            if self.zoom_auto: self.zoom = 16 if mph < 25 else 15 if mph < 50 else 14
            heading = (pos or {}).get("heading") if pos else None
            key = (self.w, self.h, round(center[0], 5), round(center[1], 5), self.zoom, self.heading_up, round(float(heading or 0), 1), bool(dest), self.route_t, note, len(self.route), radar_alert)
            now = time.time()
            if (key != last_key or now - last_sent > 3.0) and self._outq() <= 96 * 1024:
                try:
                    jpg = self.r.render(center, self.zoom, self.heading_up, float(heading) if heading is not None else None, self.route, dest, pos, note, radar_alert=radar_alert)
                except Exception as e:
                    self.status = "render error: %s" % e; time.sleep(1); continue
                if self._send(T_JPEG, jpg): self.frames += 1; last_sent = time.time(); last_key = key
            elif now > next_ping:
                self._send(T_PING); next_ping = now + 5
            self._state_ev.wait(timeout=0.066 if mph >= 1.5 else 0.25)
            self._state_ev.clear()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True); ap.add_argument("--hub", default="http://127.0.0.1:8130")
    ap.add_argument("--style", default="osm", choices=list(TILE_STYLES)); ap.add_argument("--heading-up", action="store_true")
    a = ap.parse_args()
    m = MapStream(a.hub, lambda: a.host, style=a.style); m.heading_up = a.heading_up; m.start()
    try:
        while True: time.sleep(5); print(m.status, "frames", m.frames)
    except KeyboardInterrupt:
        m.stop()


if __name__ == "__main__":
    main()
