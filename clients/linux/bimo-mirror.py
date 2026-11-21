#!/usr/bin/env python3
"""
bimo-mirror.py - mirror this machine's screen to the BIMO display (TCP 5833)
using the framed protocol (identity + touch back-channel).

Capture backends (auto-selected, or --source):
  wf      : Wayland wlroots compositor via persistent wf-recorder MJPEG stream (lowest latency, GPU-assisted)
  grim    : Wayland wlroots fallback (grim PPM -> persistent ffmpeg MJPEG)
  mss     : X11 / Windows / macOS via the 'mss' package (pip install mss pillow)
  ffmpeg  : spawns ffmpeg (x11grab on X11, gdigrab on Windows, avfoundation on macOS)

Touch events from the display are injected with uinput, ydotool (Wayland), or
xdotool (X11) when available; otherwise they are printed.
"""
import argparse
import hashlib
import io
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
try:
    from bimohub import discover
except ImportError:
    discover = None

MAGIC = b"BMR1"
T_JPEG, T_HELLO, T_PING, T_TOUCH, T_KEY, T_ACK, T_PONG, T_BYE = 1, 2, 3, 4, 5, 6, 7, 8


def frame(t, payload):
    return MAGIC + struct.pack("<BBHI", t, 0, 0, len(payload)) + payload


def sock_outq(s):
    try:
        import fcntl, termios
        return struct.unpack("i", fcntl.ioctl(s.fileno(), termios.TIOCOUTQ, bytes(4)))[0]
    except Exception:
        return 0


class Injector:
    """Turns normalized touch events into local pointer/touch actions.
    Order of preference: ydotool (Wayland/X), xdotool (X11), or the bundled
    bimo_uinput.py virtual touchscreen (any compositor; needs sudo -n)."""
    def __init__(self, screen_w, screen_h, offset=(0, 0)):
        self.w, self.h, self.ox, self.oy = screen_w, screen_h, offset[0], offset[1]
        self.tool = None
        self.down = False
        self.helper = None
        if os.environ.get("WAYLAND_DISPLAY") and shutil.which("ydotool"):
            self.tool = "ydotool"
        elif shutil.which("xdotool") and not os.environ.get("WAYLAND_DISPLAY"):
            self.tool = "xdotool"
        else:
            helper = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bimo_uinput.py")
            if os.path.exists(helper) and os.path.exists("/dev/uinput"):
                cmd = [sys.executable, helper]
                if not os.access("/dev/uinput", os.W_OK) and shutil.which("sudo"):
                    cmd = ["sudo", "-n"] + cmd
                try:
                    self.helper = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
                    self.helper.stdin.write("W %d %d\n" % (self.w, self.h)); self.helper.stdin.flush()
                    line = self.helper.stdout.readline().strip()
                    if "ready" in line:
                        self.tool = "uinput"
                    else:
                        print("uinput helper:", line or "no answer")
                except Exception as e:
                    print("uinput helper failed:", e)
        print("touch injection:", self.tool or "none (events will be printed)")

    def _run(self, *args):
        try:
            subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError:
            pass

    def touch(self, nx, ny, s):
        x, y = int(self.ox + nx * self.w), int(self.oy + ny * self.h)
        if self.tool == "uinput":
            try:
                self.helper.stdin.write("T %d %d %d\n" % (x, y, s)); self.helper.stdin.flush()
            except Exception as e:
                print("uinput write failed:", e)
            return
        if not self.tool:
            print(f"touch {s} at {x},{y}")
            return
        if self.tool == "xdotool":
            self._run("xdotool", "mousemove", str(x), str(y))
            if s == 1 and not self.down: self._run("xdotool", "mousedown", "1"); self.down = True
            elif s == 0 and self.down: self._run("xdotool", "mouseup", "1"); self.down = False
        else:
            self._run("ydotool", "mousemove", "--absolute", "-x", str(x), "-y", str(y))
            if s == 1 and not self.down: self._run("ydotool", "click", "0x40"); self.down = True
            elif s == 0 and self.down: self._run("ydotool", "click", "0x80"); self.down = False

    def key(self, k):
        if self.tool == "uinput":
            try:
                self.helper.stdin.write("K %s\n" % k); self.helper.stdin.flush()
            except Exception as e:
                print("uinput write failed:", e)
            return
        m = {"back": "alt+Left", "home": "super", "recent": "alt+Tab", "volup": "XF86AudioRaiseVolume",
             "voldown": "XF86AudioLowerVolume", "power": "XF86PowerOff"}
        if self.tool == "xdotool" and k in m:
            self._run("xdotool", "key", m[k])
        else:
            print("key", k)


class Capture:
    def __init__(self, args):
        self.args = args
        if args.width:
            args.width = max(320, (int(args.width) // 16) * 16)
        self.mode = args.source
        self.screen_w = self.screen_h = 0
        self.proc = None
        has_wayland = bool(os.environ.get("WAYLAND_DISPLAY") or os.path.exists(os.path.join(os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}" if hasattr(os, "getuid") else ""), "wayland-0")))
        if self.mode == "auto":
            if has_wayland and shutil.which("wf-recorder") and args.output != "all":
                self.mode = "wf"
            elif has_wayland and shutil.which("grim"):
                self.mode = "grim"          # wlroots compositor (labwc / wayfire / sway)
            else:
                try:
                    import mss  # noqa
                    import PIL  # noqa
                    self.mode = "mss"
                except ImportError:
                    self.mode = "ffmpeg"
        if self.mode in ("wf", "grim"):
            os.environ.setdefault("WAYLAND_DISPLAY", "wayland-0")
            self.offset = (0, 0)
            self.output = args.output
            try:
                out = subprocess.check_output(["wlr-randr"], timeout=5).decode()
                import re
                blocks = re.split(r"\n(?=\S)", out)
                for b in blocks:
                    name = b.split(" ", 1)[0].strip()
                    if not name: continue
                    if self.output == "all":
                        m = re.search(r"(\d+)x(\d+) px.*?current", b, re.S); pm = re.search(r"Position: (-?\d+),(-?\d+)", b)
                        if m and pm:
                            self.screen_w = max(self.screen_w, int(pm.group(1)) + int(m.group(1))); self.screen_h = max(self.screen_h, int(pm.group(2)) + int(m.group(2)))
                        continue
                    if self.output and name != self.output: continue
                    if not self.output and ("Headless" in b or "HEADLESS" in name): continue
                    m = re.search(r"(\d+)x(\d+) px.*?current", b, re.S)
                    if m:
                        self.screen_w, self.screen_h = int(m.group(1)), int(m.group(2))
                        self.output = name
                        break
            except Exception:
                pass
            if not self.screen_w:
                self.screen_w, self.screen_h = 1280, 720
            if self.mode == "wf" and (not shutil.which("wf-recorder") or self.output == "all"):
                self.mode = "grim"
        elif self.mode == "mss":
            import mss
            from PIL import Image
            self.mss, self.Image = mss.mss(), Image
            mon = self.mss.monitors[args.monitor]
            self.mon = mon
            self.screen_w, self.screen_h = mon["width"], mon["height"]
            self.offset = (mon["left"], mon["top"])
        else:
            self.offset = (0, 0)
            if sys.platform.startswith("linux"):
                try:
                    out = subprocess.check_output(["xdpyinfo"], env=dict(os.environ, DISPLAY=args.display)).decode()
                    for line in out.splitlines():
                        if "dimensions:" in line:
                            self.screen_w, self.screen_h = map(int, line.split()[1].split("x"))
                except Exception:
                    self.screen_w, self.screen_h = 1920, 1080
            else:
                self.screen_w, self.screen_h = 1920, 1080
        print(f"capture: {self.mode} {self.screen_w}x{self.screen_h} -> width {args.width} @ {args.fps} fps q{args.quality}")

    def _read_mjpeg_pipe(self, proc):
        fd = proc.stdout.fileno()
        buf = bytearray()
        while True:
            try:
                chunk = os.read(fd, 65536)
            except OSError:
                return
            if not chunk:
                return
            buf += chunk
            newest = None
            while True:
                s0 = buf.find(b"\xff\xd8")
                if s0 < 0:
                    del buf[:-2]
                    break
                e = buf.find(b"\xff\xd9", s0 + 2)
                if e < 0:
                    if s0 > 0:
                        del buf[:s0]
                    break
                newest = bytes(buf[s0:e + 2])
                del buf[:e + 2]
            if newest is not None:
                yield newest

    def frames(self):
        a = self.args
        q = max(2, min(20, int(2 + (100 - a.quality) * 0.18)))   # ffmpeg q:v: 2 best .. 31 worst
        if self.mode == "wf":
            cmd = ["wf-recorder"] + (["-o", self.output] if self.output and self.output != "all" else []) + [
                "-c", "mjpeg", "-x", "yuvj420p", "-r", str(a.fps), "-p", f"qscale={q}",
                "-m", "mjpeg", "-y", "-f", "/dev/stdout"
            ]
            if a.width and a.width < self.screen_w:
                th = max(240, (int(self.screen_h * a.width / self.screen_w) // 16) * 16)
                cmd += ["-F", f"scale={a.width}:{th}"]
            t0 = time.time()
            got = 0
            try:
                self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
                for jpg in self._read_mjpeg_pipe(self.proc):
                    got += 1
                    yield jpg
            except OSError as e:
                print("wf-recorder failed:", e)
            finally:
                if self.proc:
                    try: self.proc.terminate()
                    except Exception: pass
            if got == 0 and time.time() - t0 < 4.0 and shutil.which("grim"):
                print("wf-recorder produced 0 frames; falling back to grim")
                self.mode = "grim"

        if self.mode == "grim":
            scale = min(1.0, a.width / float(self.screen_w)) if a.width else 1.0
            conv = subprocess.Popen(
                ["ffmpeg", "-v", "error", "-fflags", "nobuffer", "-flags", "low_delay",
                 "-f", "image2pipe", "-vcodec", "ppm", "-i", "pipe:0",
                 "-pix_fmt", "yuvj420p", "-q:v", str(q), "-f", "mjpeg", "pipe:1"],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0
            )
            self.proc = conv
            period = 1.0 / a.fps
            def pump():
                cmd = ["grim", "-t", "ppm", "-s", "%.3f" % scale] + (["-o", self.output] if self.output and self.output != "all" else []) + ["-"]
                while conv.poll() is None:
                    t0 = time.time()
                    try:
                        ppm = subprocess.check_output(cmd, stderr=subprocess.DEVNULL, timeout=5)
                        conv.stdin.write(ppm); conv.stdin.flush()
                    except Exception as e:
                        print("grim failed:", e); time.sleep(0.5); continue
                    dt = time.time() - t0
                    if dt < period: time.sleep(period - dt)
            threading.Thread(target=pump, daemon=True).start()
            yield from self._read_mjpeg_pipe(conv)
        elif self.mode == "mss":
            period = 1.0 / a.fps
            while True:
                t0 = time.time()
                shot = self.mss.grab(self.mon)
                img = self.Image.frombytes("RGB", shot.size, shot.bgra, "raw", "BGRX")
                if a.width and img.width > a.width:
                    th = max(240, (int(img.height * a.width / img.width) // 16) * 16)
                    img = img.resize((a.width, th), self.Image.BILINEAR)
                else:
                    tw, th = (img.width // 16) * 16, (img.height // 16) * 16
                    if (tw, th) != img.size and tw >= 320 and th >= 240:
                        img = img.crop((0, 0, tw, th))
                bio = io.BytesIO()
                img.save(bio, "JPEG", quality=a.quality, optimize=False, subsampling=2)  # 4:2:0 for the display decoder
                yield bio.getvalue()
                dt = time.time() - t0
                if dt < period:
                    time.sleep(period - dt)
        elif self.mode == "ffmpeg":
            if sys.platform.startswith("linux"):
                src = ["-f", "x11grab", "-framerate", str(a.fps), "-i", a.display]
            elif sys.platform == "win32":
                src = ["-f", "gdigrab", "-framerate", str(a.fps), "-i", "desktop"]
            else:
                src = ["-f", "avfoundation", "-framerate", str(a.fps), "-i", "1"]
            cmd = (["ffmpeg", "-v", "error", "-fflags", "nobuffer", "-flags", "low_delay"] + src +
                   ["-vf", f"scale={a.width}:trunc(ow/a/16)*16", "-pix_fmt", "yuvj420p", "-q:v", str(q), "-f", "mjpeg", "-"])
            self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
            yield from self._read_mjpeg_pipe(self.proc)


def main():
    ap = argparse.ArgumentParser(description="Mirror this screen to the BIMO display")
    ap.add_argument("--host", default=None, help="display address (default: auto-discover via UDP beacon)")
    ap.add_argument("--port", type=int, default=5833)
    ap.add_argument("--name", default=socket.gethostname())
    ap.add_argument("--role", default="deck", help="phone|deck|bimo|other (label on the display)")
    ap.add_argument("--source", default="auto", choices=["auto", "wf", "mss", "ffmpeg", "grim"])
    ap.add_argument("--display", default=os.environ.get("DISPLAY", ":0"))
    ap.add_argument("--monitor", type=int, default=1, help="mss monitor index (0 = all)")
    ap.add_argument("--output", default="", help="Wayland output name to capture (default: the first physical output, e.g. DSI-2; 'all' = every output together)")
    ap.add_argument("--width", type=int, default=1280, help="scale frames to this width (0 = native)")
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--quality", type=int, default=68)
    ap.add_argument("--no-touch", action="store_true")
    args = ap.parse_args()

    host = args.host
    if not host:
        if discover is None:
            sys.exit("bimohub.py not found next to this script; pass --host")
        print("discovering display ...")
        info = discover(10)
        if not info:
            sys.exit("no display beacon heard; pass --host")
        host = info["ip"]
        print("found", info.get("name"), "at", host)

    cap = Capture(args)
    inj = Injector(cap.screen_w, cap.screen_h, cap.offset)

    # Decouple capture from network send using a 1-slot latest-frame buffer so slow Wi-Fi never builds latency
    latest_lock = threading.Lock()
    latest_jpg = [None]
    latest_ev = threading.Event()

    def cap_worker():
        last_h = None
        last_t = 0.0
        while True:
            try:
                for jpg in cap.frames():
                    now = time.time()
                    h = hashlib.md5(jpg).digest()
                    if h == last_h and now - last_t < 2.0:
                        continue
                    last_h = h
                    last_t = now
                    with latest_lock:
                        latest_jpg[0] = jpg
                        latest_ev.set()
            except Exception as e:
                print("capture loop error:", e)
            time.sleep(0.5)

    threading.Thread(target=cap_worker, daemon=True).start()

    while True:
        try:
            s = socket.create_connection((host, args.port), timeout=5)
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            try:
                s.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 196608)
                s.setsockopt(socket.IPPROTO_IP, socket.IP_TOS, 0x10)
                s.setsockopt(socket.IPPROTO_TCP, 12, 1)  # TCP_QUICKACK
            except OSError:
                pass
            s.settimeout(None)
        except OSError as e:
            print("connect failed:", e, "- retrying")
            time.sleep(3)
            continue
        hello = {"name": args.name, "role": args.role, "w": cap.screen_w, "h": cap.screen_h, "touch": not args.no_touch}
        s.sendall(frame(T_HELLO, json.dumps(hello).encode()))
        print("connected; streaming (ctrl-c to stop)")

        def reader():
            buf = b""
            try:
                while True:
                    d = s.recv(4096)
                    if not d:
                        break
                    buf += d
                    while len(buf) >= 12 and buf[:4] == MAGIC:
                        t, fl, res, ln = struct.unpack("<BBHI", buf[4:12])
                        if len(buf) < 12 + ln:
                            break
                        payload, buf = buf[12:12 + ln], buf[12 + ln:]
                        if t == T_ACK:
                            print("display:", payload.decode(errors="replace"))
                        elif t == T_TOUCH and not args.no_touch:
                            m = json.loads(payload)
                            inj.touch(m["x"], m["y"], m["s"])
                        elif t == T_KEY:
                            inj.key(json.loads(payload)["k"])
                        elif t == T_BYE:
                            print("display ended the session:", payload.decode(errors="replace"))
                            bye["flag"] = True
                            try: s.shutdown(socket.SHUT_RDWR)
                            except OSError: pass
            except (OSError, ValueError):
                pass

        bye = {"flag": False}
        threading.Thread(target=reader, daemon=True).start()
        n, t0 = 0, time.time()
        last_ping = time.time()
        try:
            while not bye["flag"]:
                latest_ev.wait(timeout=0.05)
                if sock_outq(s) > 128 * 1024:
                    time.sleep(0.006)
                    continue
                with latest_lock:
                    jpg = latest_jpg[0]
                    latest_jpg[0] = None
                    latest_ev.clear()
                if jpg is not None:
                    s.sendall(frame(T_JPEG, jpg))
                    n += 1
                    last_ping = time.time()
                    if n % 60 == 0:
                        dt = max(0.001, time.time() - t0)
                        print(f"{n} frames, {n / dt:.1f} fps, last {len(jpg) // 1024} KB")
                elif time.time() - last_ping > 4.0:
                    s.sendall(frame(T_PING, b""))
                    last_ping = time.time()
        except (OSError, BrokenPipeError) as e:
            print("stream ended:", e)
        except KeyboardInterrupt:
            s.close()
            return
        s.close()
        if bye["flag"]:
            return                      # closed from the display: do not reconnect
        time.sleep(2)


if __name__ == "__main__":
    main()
