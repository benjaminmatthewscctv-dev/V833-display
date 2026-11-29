#!/usr/bin/env python3
"""Run a bimo ARM binary under qemu-user (WSL, unprivileged) and drive it through the hub and mirror ports.
usage: run_scenario.py <binary> <label> <frames_dir> <out_dir> [rear_takeover]
Writes <out_dir>/<label>.log, <label>_*.png (800x360 UI dumps) and prints a summary."""
import json, os, signal, socket, struct, subprocess, sys, threading, time, zlib

binary, label, frames_dir, out_dir = sys.argv[1:5]
rear_takeover = sys.argv[5] if len(sys.argv) > 5 else '1'
work = '/tmp/bimo-t-%s' % label
root = work + '/root'
os.makedirs(root + '/dev', exist_ok=True); os.makedirs(root + '/etc', exist_ok=True); os.makedirs(out_dir, exist_ok=True)
open(root + '/dev/i2c-3', 'w').close()                       # a plain file: the touch thread starts, i2c ioctls fail
open(root + '/etc/bimo.conf', 'w').write('wifi_mode=off\nusb_tether=0\nrear_takeover=%s\ngps_map=1\ngps_full=1\nvdec=0\nhostname=NAV\n' % rear_takeover)
for f in ('/tmp/ui.bgra', '/tmp/ui_full.bgra'):
    try: os.remove(f)
    except OSError: pass
logp = '%s/%s.log' % (out_dir, label)
logf = open(logp, 'w')
p = subprocess.Popen(['qemu-arm-static', '-L', root, binary], stdout=logf, stderr=subprocess.STDOUT, cwd=work)

def log(): return open(logp, errors='replace').read()
def wait_log(s, timeout=90, since=0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if s in log()[since:]: return True
        if p.poll() is not None: return False
        time.sleep(0.2)
    return False
def cpu_ticks():
    f = open('/proc/%d/stat' % p.pid).read().rsplit(')', 1)[1].split()
    return int(f[11]) + int(f[12])                           # utime + stime, 100 ticks/s
def threads():
    return len(os.listdir('/proc/%d/task' % p.pid))
def ctxsw():
    n = 0
    for t in os.listdir('/proc/%d/task' % p.pid):
        try:
            for l in open('/proc/%d/task/%s/status' % (p.pid, t)):
                if l.startswith('voluntary_ctxt_switches'): n += int(l.split()[1])
        except OSError: pass
    return n
def measure(seconds, what):
    c0, w0, t0 = cpu_ticks(), ctxsw(), time.time(); time.sleep(seconds)
    c1, w1, dt = cpu_ticks(), ctxsw(), time.time() - t0
    r = dict(what=what, cpu_pct=round((c1 - c0) / dt, 1), wakes_per_s=round((w1 - w0) / dt))
    print('MEASURE', json.dumps(r)); return r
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
    t0 = time.time(); need = 1600 * 720 * 4
    while time.time() - t0 < 20:
        try:
            if os.path.getsize('/tmp/ui_full.bgra') == need and os.path.getsize('/tmp/ui.bgra') == 800 * 360 * 4: break
        except OSError: pass
        time.sleep(0.2)
    else:
        print('SHOT', name, 'FAILED'); return None
    time.sleep(0.3)
    d = open('/tmp/ui.bgra', 'rb').read(); png('%s/%s_%s.png' % (out_dir, label, name), 800, 360, d)
    full = open('/tmp/ui_full.bgra', 'rb').read()
    open('%s/%s_%s.bgra' % (out_dir, label, name), 'wb').write(full)
    print('SHOT', name, 'ok'); return full

class Hub:
    def __init__(self, name, role):
        self.s = socket.create_connection(('127.0.0.1', 5834), timeout=5); self.buf = b''
        self.lock = threading.Lock()
        self.send({'t': 'hello', 'name': name, 'role': role, 'ver': 'test'})
        threading.Thread(target=self.keepalive, daemon=True).start()      # the hub drops a node that is silent for 30 s
    def keepalive(self):
        while True:
            time.sleep(5)
            try: self.send({'t': 'ping'})
            except OSError: return
    def send(self, o):
        with self.lock: self.s.sendall((json.dumps(o) + '\n').encode())
    def view(self, n): self.send({'t': 'view', 'name': n})
    def tap(self, x, y, ms=120): self.send({'t': 'tap', 'x': x, 'y': y, 'ms': ms})
class Mirror:
    def __init__(self, name, role, w, h):
        self.s = socket.create_connection(('127.0.0.1', 5833), timeout=5)
        self.msg(2, json.dumps({'name': name, 'role': role, 'w': w, 'h': h, 'touch': False}).encode())
    def msg(self, t, payload): self.s.sendall(b'BMR1' + bytes([t, 0, 0, 0]) + struct.pack('<I', len(payload)) + payload)
    def frame(self, jpg): self.msg(1, jpg)
    def close(self): self.s.close()

res = {'label': label}
try:
    if not wait_log('ui: up', 120): raise SystemExit('firmware did not come up:\n' + log()[-3000:])
    print('UP after', 'see log'); time.sleep(3)
    res['threads'] = threads()
    res['idle_deck'] = measure(32, 'idle on DECK, nothing connected')
    shot('deck')

    hub = Hub('deckhub', 'deck')
    hub.send({'t': 'telemetry', 'items': [{'k': 'cpu', 'label': 'CPU', 'v': 12, 'u': '%'}, {'k': 'window', 'label': 'WINDOW', 'v': 'MAP'}]})
    hub.send({'t': 'nav', 'active': True, 'status': 'driving', 'dest': 'Home', 'step': 'Turn right onto Main St', 'dist': '0.4 mi', 'remaining': '12 mi', 'eta': '18:40'})
    def gps(i): hub.send({'t': 'gps', 'src': 'deck', 'recv': 'uno-q', 'fix': 3, 'lat': 34.73 + i * 1e-5, 'lon': -86.58, 'alt': 190, 'mph': 42 + (i // 25) % 3, 'hdg': 90, 'sats': 12, 'vis': 15, 'hdop': 0.9, 'utc': '12:00:%02d' % (i % 60)})
    gps(0)
    mark = len(log()); hub.view('gps'); res['view_gps'] = wait_log('ui: view -> GPS', 8, mark)
    time.sleep(1.5)
    # the map: a 'map' source at the canvas size, 10 frames/s for ~34 s, GPS at 5 Hz alongside
    frames = [open('%s/map_%02d.jpg' % (frames_dir, i), 'rb').read() for i in range(12)]
    mp = Mirror('deck-map', 'map', 1136, 720); time.sleep(1.0)
    mark = len(log()); c0, w0, t0 = cpu_ticks(), ctxsw(), time.time(); sent = 0; i = 0
    while time.time() - t0 < 34:
        mp.frame(frames[i % 12]); sent += 1; i += 1
        if i % 2 == 0: gps(i)
        time.sleep(0.1)
    dt = time.time() - t0
    res['map_stream'] = dict(sent=sent, cpu_pct=round((cpu_ticks() - c0) / dt, 1), wakes_per_s=round((ctxsw() - w0) / dt))
    print('MEASURE', json.dumps(res['map_stream']))
    mp.frame(frames[7]); time.sleep(2.5); shot('gps_map')
    res['idle_map'] = measure(32, 'GPS full-screen map, source connected but still')
    mp.close(); time.sleep(1)

    # screen mirror: tap MIRROR on the rail, a framed 800x480 source
    mark = len(log()); hub.view('mirror'); res['view_mirror'] = wait_log('ui: view -> MIRROR', 8, mark); time.sleep(1)
    sframes = [open('%s/scr_%02d.jpg' % (frames_dir, i), 'rb').read() for i in range(12)]
    sm = Mirror('test-pc', 'pc', 800, 480); time.sleep(0.5)
    for k in range(40): sm.frame(sframes[k % 12]); time.sleep(0.1)
    sm.frame(sframes[5]); time.sleep(2.5); shot('mirror')
    sm.close(); time.sleep(1)

    # cameras: CAMS (they start), then back to DECK (standby again)
    mark = len(log()); hub.view('cams'); res['view_cams'] = wait_log('ui: view -> CAMS', 8, mark); time.sleep(3); shot('cams')
    res['on_cams'] = measure(10, 'CAMS view (no camera devices here: the threads retry the open)')
    mark = len(log()); hub.view('system'); res['view_system'] = wait_log('ui: view -> SYSTEM', 8, mark); time.sleep(2); shot('system')
    mark = len(log()); hub.view('radar'); wait_log('ui: view -> RADAR', 8, mark); time.sleep(2); shot('radar')
    mark = len(log()); hub.view('deck'); wait_log('ui: view -> DECK', 8, mark); time.sleep(2)
    hub.send({'t': 'event', 'title': 'TEST', 'msg': 'toast over the deck view', 'lvl': 'info'}); time.sleep(1.5); shot('deck_nodes')
    res['idle_deck_node'] = measure(32, 'idle on DECK, one hub node connected')
    # touch path (injected taps through the touch thread and LVGL's pointer): rail buttons, each after the pointer timer has paused
    taps = []
    # the rail has five buttons sharing its height (1.3.0): HOME 58..184, MAP ..316, DISPATCH (MIRROR until 1.5.0), CAMS, RADAR ..714 with the top bar shown
    for name, y in (('RADAR', 651), ('DECK', 100), ('GPS', 253), ('DECK', 100)):
        time.sleep(1.2)
        mark = len(log()); t0 = time.time(); hub.tap(76, y)
        ok = wait_log('ui: view -> ' + name, 6, mark); taps.append((name, ok, round(time.time() - t0, 2)))
    res['taps'] = taps
    res['alive'] = p.poll() is None
finally:
    L = log()
    res['prof'] = [l.split('  ', 1)[-1].strip() for l in L.splitlines() if 'prof:' in l]
    res['crash'] = 'signal ' in L or os.path.exists('/tmp/bimo_crash.txt')
    if p.poll() is None: p.terminate(); time.sleep(0.5)
    if p.poll() is None: p.kill()
    print('RESULT', json.dumps(res, indent=1))
