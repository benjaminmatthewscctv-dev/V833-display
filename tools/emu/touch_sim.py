#!/usr/bin/env python3
"""Touch rules under qemu-user: scripted GT911 reports (hub "tsim") through the firmware's real touch thread, checked against
the per-touch lines it logs, then typed on the on-screen keyboard and read back from the nav_go command the deck receives.
usage: touch_sim.py <binary> <label> <out_dir> [shots]"""
import json, os, re, signal, socket, struct, subprocess, sys, threading, time, zlib

binary, label, out_dir = sys.argv[1:4]
SHOTS = len(sys.argv) > 4
work = '/tmp/bimo-t-%s' % label
root = work + '/root'
os.makedirs(root + '/dev', exist_ok=True); os.makedirs(root + '/etc', exist_ok=True); os.makedirs(out_dir, exist_ok=True)
open(root + '/dev/i2c-3', 'w').close()
open(root + '/etc/bimo.conf', 'w').write('wifi_mode=off\nusb_tether=0\nrear_takeover=1\ngps_map=1\ngps_full=1\nvdec=0\nhostname=NAV\nui_click=0\n')
logp = '%s/%s.log' % (out_dir, label)
p = subprocess.Popen(['qemu-arm-static', '-L', root, binary], stdout=open(logp, 'w'), stderr=subprocess.STDOUT, cwd=work)
def log(): return open(logp, errors='replace').read()
def wait_log(s, timeout=20, since=0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if s in log()[since:]: return True
        if p.poll() is not None: return False
        time.sleep(0.1)
    return False
def png(path, w, h, bgra):
    rows = bytearray()
    for y in range(h):
        row = bgra[y * w * 4:(y + 1) * w * 4]
        rows.append(0); rgb = bytearray(w * 3); rgb[0::3] = row[2::4]; rgb[1::3] = row[1::4]; rgb[2::3] = row[0::4]; rows += rgb
    def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(bytes(rows), 6)) + ch(b'IEND', b''))
def shot(name):
    for f in ('/tmp/ui.bgra', '/tmp/ui_full.bgra'):
        try: os.remove(f)
        except OSError: pass
    os.kill(p.pid, signal.SIGUSR1)
    t0 = time.time()
    while time.time() - t0 < 20:
        try:
            if os.path.getsize('/tmp/ui_full.bgra') == 1600 * 720 * 4: break
        except OSError: pass
        time.sleep(0.2)
    else: print('SHOT', name, 'FAILED'); return
    time.sleep(0.3)
    png('%s/%s_%s.png' % (out_dir, label, name), 1600, 720, open('/tmp/ui_full.bgra', 'rb').read()); print('SHOT', name)

class Hub:
    def __init__(self, name, role):
        self.s = socket.create_connection(('127.0.0.1', 5834), timeout=5); self.lock = threading.Lock(); self.rx = []
        self.send({'t': 'hello', 'name': name, 'role': role, 'ver': 'test'})
        threading.Thread(target=self.keepalive, daemon=True).start(); threading.Thread(target=self.reader, daemon=True).start()
    def keepalive(self):
        while True:
            time.sleep(5)
            try: self.send({'t': 'ping'})
            except OSError: return
    def reader(self):
        buf = b''
        while True:
            try: d = self.s.recv(4096)
            except OSError: return
            if not d: return
            buf += d
            while b'\n' in buf:
                line, buf = buf.split(b'\n', 1)
                try: self.rx.append(json.loads(line))
                except ValueError: pass
    def send(self, o):
        with self.lock: self.s.sendall((json.dumps(o) + '\n').encode())
    def got(self, t, ident, timeout=5):
        t0 = time.time()
        while time.time() - t0 < timeout:
            for m in self.rx:
                if m.get('t') == t and m.get('id') == ident: self.rx.remove(m); return m
            time.sleep(0.1)
        return None

RAW_Y = 715 / 720.0                                 # no calibration in the emulator: ui y = raw y * 720 / 715
def reports(t0, t1, x, y, fid=0, step=10): return [(t, 1, fid, x, int(y * RAW_Y)) for t in range(t0, t1 + 1, step)]
def lift(t): return [(t, 0, 0, 0, 0)]
def script(rep): return ';'.join('%d,%d,%d,%d,%d' % r for r in rep)
def tap(t0, x, y, ms=110, fid=0, lifted=True): return reports(t0, t0 + ms, x, y, fid) + (lift(t0 + ms + 10) if lifted else [])
fails = []
def check(name, ok, detail=''):
    print('%-58s %s %s' % (name, 'ok' if ok else 'FAIL', detail))
    if not ok: fails.append(name)

try:
    if not wait_log('ui: up', 120): raise SystemExit('firmware did not come up:\n' + log()[-3000:])
    time.sleep(2.5)
    deck = Hub('deckhub', 'deck'); time.sleep(0.5)
    def run(rep, settle=0.9):
        since = len(log()); last = max(r[0] for r in rep)
        deck.send({'t': 'tsim', 's': script(rep)})
        time.sleep(last / 1000.0 + settle)
        return re.findall(r'touch: #\d+ (\d+) ms at (\d+),(\d+) .*?(\d+) reports, longest gap (\d+) ms, size [\d.]+, ([^\n]*)', log()[since:])

    # ---- A: when does a touch end (an empty stretch of screen: nothing is pressed)
    X, Y = 700, 300
    t = run(tap(0, X, Y, 120))
    check('a tap is one touch, ended by the lift report', len(t) == 1 and 'lift reported' in t[0][5], str(t))
    t = run(reports(0, 40, X, Y) + reports(160, 230, X, Y) + lift(240))
    check('120 ms quiet spell after touch-down: still one touch', len(t) == 1 and 'quiet spell bridged' in t[0][5], str(t))
    t = run(reports(0, 100, X, Y), settle=1.0)
    check('lift report lost: one touch, ended by the silence', len(t) == 1 and 'no reports' in t[0][5], str(t))
    t = run(reports(0, 50, X, Y) + lift(60) + reports(80, 150, X, Y) + lift(160))
    check('a 20 ms dropout of a light finger: still one touch', len(t) == 1 and 'dropout bridged' in t[0][5], str(t))
    t = run(tap(0, X, Y, 80) + tap(200, X, Y, 80))
    check('two taps on the same spot, 110 ms apart: two touches', len(t) == 2, str(t))
    two = reports(0, 90, 500, Y, 0)
    for tt in range(100, 301, 10): two += [(tt, 2, 0, 500, int(Y * RAW_Y)), (tt, 2, 1, 900, int(Y * RAW_Y))]
    two += reports(310, 380, 900, Y, 1) + lift(390)
    t = run(two)
    check('a second finger while the first is down: a press of its own', len(t) == 2 and 'another finger' in t[0][5] and abs(int(t[1][1]) - 900) < 3, str(t))
    t = run(reports(0, 80, 500, Y) + reports(200, 260, 900, Y) + lift(270))
    check('lost lift, next tap elsewhere 120 ms later: two touches', len(t) == 2 and 'elsewhere' in t[0][5], str(t))

    # ---- B: the keyboard. WHERE TO? on the full-screen map; keys found by pressing them (see the screenshots with "shots")
    deck.send({'t': 'view', 'name': 'gps'}); time.sleep(1.5)
    if SHOTS: shot('gps')
    TA = (1440, 498)                                 # the WHERE TO? box in the full-screen map's column
    run(tap(0, *TA)); time.sleep(0.8)
    if SHOTS: shot('keyboard')
    KEYS = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'keys.json'))) if os.path.exists(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'keys.json')) else None
    if KEYS:
        def typed(rep, settle=0.9):
            run(rep, settle)
            if SHOTS: shot('typed%d' % len(fails))
            run(tap(0, *KEYS['ok'])); m = deck.got('cmd', 'nav_go', 4)   # the keyboard's tick folds it away and starts the route
            txt = (m or {}).get('text') if m else None
            time.sleep(1.3)
            run(tap(0, *TA)); time.sleep(0.6)                         # box again, keyboard up
            for _ in range(len(txt or '') + 1): run(tap(0, *KEYS['bksp'], 90), 0.25)
            return txt
        k = KEYS
        seq = []; t0 = 0
        for c in 'hello':
            seq += tap(t0, *k[c], 100); t0 += 260
        check('typing "hello" (five taps, "ll" as two taps)', typed(seq) == 'hello')
        # the same word the way this panel delivers it: quiet spells, lost lifts, dropouts
        seq = reports(0, 30, *k['h']) + reports(150, 200, *k['h']) + lift(210)                 # quiet spell inside the tap
        seq += reports(400, 500, *k['e'])                                                      # lift lost
        seq += reports(800, 840, *k['l']) + lift(850) + reports(870, 930, *k['l']) + lift(940) # dropout inside the tap
        seq += tap(1200, *k['l'], 90) + tap(1500, *k['o'], 100)
        r = typed(seq, 1.2)
        check('"hello" with a quiet spell, a lost lift and a dropout', r == 'hello', repr(r))
        # two thumbs: the second key goes down before the first is let go
        a, b = k['a'], k['s']
        seq = reports(0, 90, *a, 0)
        for tt in range(100, 181, 10): seq += [(tt, 2, 0, a[0], int(a[1] * RAW_Y)), (tt, 2, 1, b[0], int(b[1] * RAW_Y))]
        seq += reports(190, 260, *b, 1) + lift(270)
        r = typed(seq)
        check('two thumbs overlapping ("as")', r == 'as', repr(r))
        # SHIFT and 1# act on release: one press must toggle once, also when the tap has a quiet spell in it
        seq = reports(0, 30, *k['mode']) + reports(150, 200, *k['mode']) + lift(210) + tap(600, *k['q'], 100)   # 1# then the key where q was = "1"
        r = typed(seq, 1.2)
        check('1# with a quiet spell in the tap switches once (a digit)', bool(r) and len(r) == 1 and r.isdigit(), repr(r))
finally:
    try: p.terminate()
    except Exception: pass
print('RESULT', 'all passed' if not fails else 'FAILED: ' + '; '.join(fails))
