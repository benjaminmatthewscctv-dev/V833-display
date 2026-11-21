#!/usr/bin/env python3
"""bimo-update.py - push a BIMO firmware build to the V833 display over the network (no USB, no adb).

    python tools/bimo-update.py                      # firmware/bimo -> display, run it now (dev test; a reboot goes back to NOR)
    python tools/bimo-update.py --install            # also write it to NOR (extend tail) so it survives reboots, then restart into it
    python tools/bimo-update.py --install --reboot   # flash, then reboot the display
    python tools/bimo-update.py --ping               # is the display there, which version runs
    python tools/bimo-update.py --restart            # restart the running /tmp/bimo
    python tools/bimo-update.py --host 192.168.1.78 path/to/bimo

The display listens on TCP 5836 (update.c). It is found through --host, the BIMO_DISPLAY environment
variable, ~/bimo/.display_host (the cyberdeck's note of the last address), or the UDP beacon on 5832.
The shared key comes from --key, BIMO_UPDATE_KEY, or the first line of ~/.bimo-update.key
(same value as update_key= in the display's /etc/bimo.conf). Only python3 is needed.
"""
import argparse, hashlib, json, os, socket, sys, time

PORT_UPDATE, PORT_BEACON = 5836, 5832
HOME = os.path.expanduser("~")
KEY_FILE = os.path.join(HOME, ".bimo-update.key")
HOST_FILE = os.path.join(HOME, "bimo", ".display_host")


def read_key(arg):
    if arg: return arg.strip()
    if os.environ.get("BIMO_UPDATE_KEY"): return os.environ["BIMO_UPDATE_KEY"].strip()
    try: return open(KEY_FILE).readline().strip()
    except OSError: sys.exit("no update key: pass --key, set BIMO_UPDATE_KEY or write it to %s" % KEY_FILE)


def port_open(ip, port, timeout=1.5):
    try:
        s = socket.create_connection((ip, port), timeout=timeout); s.close(); return True
    except OSError: return False


def discover(timeout=5.0):
    """the display's beacon: {"bimo":"display","name":..,"ip":..} broadcast on UDP 5832 every 2 s"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try: s.bind(("", PORT_BEACON))
    except OSError: return None
    s.settimeout(timeout)
    try:
        while True:
            data, addr = s.recvfrom(512)
            try: j = json.loads(data.decode("utf-8", "replace"))
            except ValueError: continue
            if j.get("bimo") == "display": return j.get("ip") or addr[0]
    except socket.timeout: return None
    finally: s.close()


def find_host(arg):
    if arg: return arg
    if os.environ.get("BIMO_DISPLAY"): return os.environ["BIMO_DISPLAY"]
    try:
        ip = open(HOST_FILE).read().split()[0]
        if port_open(ip, PORT_UPDATE): return ip
    except (OSError, IndexError): pass
    for cand in ("192.168.7.1", "192.168.43.1"):             # USB tether, the display's own AP
        if port_open(cand, PORT_UPDATE, 0.7): return cand
    print("looking for the display's beacon (5 s)...", flush=True)
    ip = discover()
    if not ip: sys.exit("display not found: pass --host <address>")
    return ip


def talk(host, header, body=b"", timeout=60):
    s = socket.create_connection((host, PORT_UPDATE), timeout=10)
    s.settimeout(timeout)
    s.sendall(header.encode() + b"\n")
    if body:
        n = 0
        while n < len(body):
            sent = s.send(body[n:n + 65536]); n += sent
            if sent and n % (1 << 20) < 65536: print("  sent %d KB" % (n // 1024), flush=True)
    f = s.makefile("r", encoding="utf-8", errors="replace")
    last = None
    for line in f:
        line = line.rstrip(); print("  display: " + line, flush=True); last = line
        if line.startswith(("DONE", "ERR", "PONG")): break
    s.close()
    return last or ""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("binary", nargs="?", default=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "firmware", "bimo"))
    ap.add_argument("--host"); ap.add_argument("--key")
    ap.add_argument("--install", action="store_true", help="write to NOR as well (persistent)")
    ap.add_argument("--stage", action="store_true", help="only upload + verify to /tmp/bimo_new")
    ap.add_argument("--reboot", action="store_true", help="with --install: reboot instead of a live restart")
    ap.add_argument("--ping", action="store_true"); ap.add_argument("--restart", action="store_true")
    ap.add_argument("--ev", metavar="DEV", help="watch an input device (/dev/input/eventN) for --ms milliseconds")
    ap.add_argument("--ms", type=int, default=3000)
    ap.add_argument("--gpio", action="store_true", help="dump the board's GPIO state (debugfs)")
    ap.add_argument("--cat", metavar="PATH", help="print a file on the display (read-only)")
    ap.add_argument("--ls", metavar="PATH", help="list a directory on the display")
    ap.add_argument("--put", metavar="LOCAL:REMOTE", help="copy a file to the display (/mnt/sd/... or /tmp/...)")
    ap.add_argument("--get", metavar="REMOTE:LOCAL", help="fetch a file from the display (/mnt/sd/... or /tmp/...)")
    ap.add_argument("--g2d-test", metavar="ARGS", help="synthetic NV12 through G2D on the display, e.g. \"sw=1136 sh=720 dw=1136 dh=720\" -> /tmp/g2dtest.argb")
    ap.add_argument("--vdec-dump", action="store_true", help="dump the next hardware frame on the display (src.nv12 + dst.argb in /tmp)")
    ap.add_argument("--map-dump", action="store_true", help="write the mirror's current output buffer to /tmp/map.argb on the display")
    ap.add_argument("--vdec-stat", action="store_true", help="hardware decode path status")
    ap.add_argument("--vdec-test", metavar="IMG", help="run the hardware decoder self-test on a JPEG on the display's card")
    ap.add_argument("--count", type=int, default=1)
    ap.add_argument("--ve", action="store_true", help="probe the video engine (cedar): env info, IC and VE versions")
    ap.add_argument("--sd-format", action="store_true", help="ERASE the display's SD card: one FAT32 volume over the whole card")
    ap.add_argument("--set", metavar="NAME=VALUE", help="change a display setting (hostname, audio_out, gps_full, brightness, radar_tone)")
    ap.add_argument("--dmesg", action="store_true", help="the display's kernel log")
    ap.add_argument("--write", metavar="PATH=TEXT", help="write a sysfs attribute on the display")
    ap.add_argument("--map", action="store_true", help="map / mirror sources: received fps, bitrate, decode time")
    ap.add_argument("--audio", action="store_true", help="audio routing status: 3.5 mm jack, route, codec controls")
    ap.add_argument("--cam", action="store_true", help="camera status (auto-exposure, luma, white balance)")
    ap.add_argument("--log", type=int, nargs="?", const=40, metavar="N", help="print the display's last N log lines")
    ap.add_argument("--shot", metavar="FILE.png", help="save what the display shows right now as a PNG (800x360; firmware 1.4.0+)")
    a = ap.parse_args()
    key = read_key(a.key); host = find_host(a.host)
    print("display at %s" % host)
    if a.ev: r = talk(host, "BIMOUPD1 key=%s cmd=ev path=%s ms=%d" % (key, a.ev, a.ms), timeout=a.ms / 1000 + 10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.gpio: r = talk(host, "BIMOUPD1 key=%s cmd=gpio" % key, timeout=15); sys.exit(0 if r.startswith("DONE") else 1)
    if a.cat: r = talk(host, "BIMOUPD1 key=%s cmd=cat path=%s" % (key, a.cat), timeout=15); sys.exit(0 if r.startswith("DONE") else 1)
    if a.ls: r = talk(host, "BIMOUPD1 key=%s cmd=ls path=%s" % (key, a.ls), timeout=15); sys.exit(0 if r.startswith("DONE") else 1)
    if a.shot:
        import struct, zlib
        r = talk(host, "BIMOUPD1 key=%s cmd=shot" % key, timeout=15)
        if not r.startswith("DONE"): sys.exit(1)
        s = socket.create_connection((host, PORT_UPDATE), timeout=10); s.settimeout(60)
        s.sendall(("BIMOUPD1 key=%s cmd=get path=/tmp/ui.bgra\n" % key).encode())
        buf = b""
        while True:
            ch = s.recv(65536)
            if not ch: break
            buf += ch
        s.close()
        hdr, _, px = buf.partition(b"\n"); w, h = 800, 360
        if not hdr.startswith(b"DATA ") or len(px) < w * h * 4: print("  display: " + buf[:120].decode("utf-8", "replace")); sys.exit(1)
        rows = bytearray()
        for y in range(h):
            row = px[y * w * 4:(y + 1) * w * 4]; rgb = bytearray(w * 3); rgb[0::3] = row[2::4]; rgb[1::3] = row[1::4]; rgb[2::3] = row[0::4]
            rows.append(0); rows += rgb
        def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
        open(a.shot, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b""))
        print("  saved %s (%dx%d)" % (a.shot, w, h)); sys.exit(0)
    if a.put:
        src, _, dst = a.put.partition(":"); data = open(src, "rb").read(); md5 = hashlib.md5(data).hexdigest()
        r = talk(host, "BIMOUPD1 key=%s cmd=put path=%s size=%d md5=%s" % (key, dst, len(data), md5), data, timeout=120); sys.exit(0 if r.startswith("DONE") else 1)
    if a.get:
        src, _, dst = a.get.partition(":")
        s = socket.create_connection((host, PORT_UPDATE), timeout=10); s.settimeout(60)
        s.sendall(("BIMOUPD1 key=%s cmd=get path=%s\n" % (key, src)).encode())
        buf = b""
        while True:
            ch = s.recv(65536)
            if not ch: break
            buf += ch
        s.close()
        hdr, _, rest = buf.partition(b"\n")
        if not hdr.startswith(b"DATA "): print("  display: " + buf[:200].decode("utf-8", "replace")); sys.exit(1)
        n = int(hdr.split()[1]); open(dst, "wb").write(rest[:n]); print("  got %s -> %s (%d bytes)" % (src, dst, n)); sys.exit(0)
    if a.g2d_test: r = talk(host, "BIMOUPD1 key=%s cmd=g2dtest %s" % (key, a.g2d_test), timeout=20); sys.exit(0 if r.startswith("DONE") else 1)
    if a.vdec_dump: r = talk(host, "BIMOUPD1 key=%s cmd=vdecdump" % key, timeout=20); sys.exit(0 if r.startswith("DONE") else 1)
    if a.map_dump: r = talk(host, "BIMOUPD1 key=%s cmd=mapdump" % key, timeout=20); sys.exit(0 if r.startswith("DONE") else 1)
    if a.vdec_stat: r = talk(host, "BIMOUPD1 key=%s cmd=vdecstat" % key, timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.vdec_test: r = talk(host, "BIMOUPD1 key=%s cmd=vdec img=%s count=%d" % (key, a.vdec_test, a.count), timeout=90); sys.exit(0 if r.startswith("DONE") else 1)
    if a.ve: r = talk(host, "BIMOUPD1 key=%s cmd=ve" % key, timeout=20); sys.exit(0 if r.startswith("DONE") else 1)
    if a.sd_format: r = talk(host, "BIMOUPD1 key=%s cmd=sdformat confirm=yes" % key, timeout=120); sys.exit(0 if r.startswith("DONE") else 1)
    if a.set: n, _, v = a.set.partition("="); r = talk(host, "BIMOUPD1 key=%s cmd=set name=%s value=%s" % (key, n, v), timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.dmesg: r = talk(host, "BIMOUPD1 key=%s cmd=dmesg" % key, timeout=15); sys.exit(0 if r.startswith("DONE") else 1)
    if a.write: pth, _, txt = a.write.partition("="); r = talk(host, "BIMOUPD1 key=%s cmd=write path=%s text=%s" % (key, pth, txt), timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.map: r = talk(host, "BIMOUPD1 key=%s cmd=map" % key, timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.audio: r = talk(host, "BIMOUPD1 key=%s cmd=audio" % key, timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.cam: r = talk(host, "BIMOUPD1 key=%s cmd=cam" % key, timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.log: r = talk(host, "BIMOUPD1 key=%s cmd=log n=%d" % (key, a.log), timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    if a.ping: r = talk(host, "BIMOUPD1 key=%s cmd=ping" % key, timeout=10); sys.exit(0 if r.startswith("PONG") else 1)
    if a.restart: r = talk(host, "BIMOUPD1 key=%s cmd=restart" % key, timeout=10); sys.exit(0 if r.startswith("DONE") else 1)
    data = open(a.binary, "rb").read()
    md5 = hashlib.md5(data).hexdigest()
    mode = "stage" if a.stage else "install" if a.install else "run"
    print("%s: %d bytes md5 %s -> %s" % (os.path.basename(a.binary), len(data), md5, mode))
    hdr = "BIMOUPD1 key=%s size=%d md5=%s mode=%s reboot=%d" % (key, len(data), md5, mode, 1 if a.reboot else 0)
    t0 = time.time()
    r = talk(host, hdr, data, timeout=180)
    print("%s in %.1f s" % ("ok" if r.startswith("DONE") else "FAILED", time.time() - t0))
    if r.startswith("DONE") and mode != "stage" and not a.reboot:
        time.sleep(6)
        print("ping:", "alive" if port_open(host, PORT_UPDATE, 3) else "not back yet (watch for the beacon)")
    sys.exit(0 if r.startswith("DONE") else 1)


if __name__ == "__main__":
    main()
