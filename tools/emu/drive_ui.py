#!/usr/bin/env python3
"""Drive-UI walk-through under qemu-user: taps the HOME tiles and the rail, dumps a screenshot of each state.
usage: drive_ui.py <binary> <label> <frames_dir> <out_dir>"""
import json, os, signal, socket, struct, subprocess, sys, threading, time, zlib

binary, label, frames_dir, out_dir = sys.argv[1:5]
work = '/tmp/bimo-t-%s' % label
root = work + '/root'
os.makedirs(root + '/dev', exist_ok=True); os.makedirs(root + '/etc', exist_ok=True); os.makedirs(out_dir, exist_ok=True)
open(root + '/dev/i2c-3', 'w').close()
open(root + '/etc/bimo.conf', 'w').write('wifi_mode=off\nusb_tether=0\nrear_takeover=1\ngps_map=1\ngps_full=1\nvdec=0\nhostname=NAV\n'
                                         'nav_fav0=Home\nnav_fav1=Work\n'
                                         'nav_recent0=Costco Wholesale, 1205 N Memorial Pkwy\nnav_recent1=Redstone Gateway, Huntsville\nnav_recent2=Home\n')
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
def shot(name, full=False):
    for f in ('/tmp/ui.bgra', '/tmp/ui_full.bgra'):
        try: os.remove(f)
        except OSError: pass
    os.kill(p.pid, signal.SIGUSR1)
    t0 = time.time()
    while time.time() - t0 < 20:
        try:
            if os.path.getsize('/tmp/ui_full.bgra') == 1600 * 720 * 4 and os.path.getsize('/tmp/ui.bgra') == 800 * 360 * 4: break
        except OSError: pass
        time.sleep(0.2)
    else: print('SHOT', name, 'FAILED'); return
    time.sleep(0.3)
    if full: png('%s/%s_%s.png' % (out_dir, label, name), 1600, 720, open('/tmp/ui_full.bgra', 'rb').read())
    else: png('%s/%s_%s.png' % (out_dir, label, name), 800, 360, open('/tmp/ui.bgra', 'rb').read())
    print('SHOT', name)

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
class Mirror:
    def __init__(self, name, role, w, h):
        self.s = socket.create_connection(('127.0.0.1', 5833), timeout=5)
        self.msg(2, json.dumps({'name': name, 'role': role, 'w': w, 'h': h, 'touch': False}).encode())
    def msg(self, t, payload): self.s.sendall(b'BMR1' + bytes([t, 0, 0, 0]) + struct.pack('<I', len(payload)) + payload)

CX, CY = 160, 60                                   # content origin on the 1600x720 UI (rail 152 + 8, top bar 52 + 8)
def rail_y(i, full=False): return (6 + 68 + i * 142.8) if full else (52 + 6 + 63 + i * 132.4)
res = {}
try:
    if not wait_log('ui: up', 120): raise SystemExit('firmware did not come up:\n' + log()[-3000:])
    time.sleep(2.5); shot('home_cold', full=True)
    deck = Hub('deckhub', 'deck'); bimo = Hub('bimo-pi', 'bimo'); time.sleep(0.3)
    deck.send({'t': 'telemetry', 'items': [{'k': 'cpu', 'label': 'CPU', 'v': 12, 'u': '%'}, {'k': 'temp', 'label': 'TEMP', 'v': 51, 'u': 'C'}]})
    bimo.send({'t': 'telemetry', 'items': [{'k': 'batt', 'label': 'BATT', 'v': 87, 'u': '%'}, {'k': 'mood', 'label': 'MOOD', 'v': 'curious'}]})
    deck.send({'t': 'gps', 'src': 'deck', 'recv': 'uno-q', 'fix': 3, 'lat': 34.73, 'lon': -86.58, 'alt': 190, 'mph': 47, 'hdg': 90, 'sats': 12, 'vis': 15, 'hdop': 0.9, 'utc': '12:00:01'})
    deck.send({'t': 'radar', 'band': 'K', 'freq': 24.150, 'str': 0, 'dir': 'front', 'alert': False, 'speed': 47, 'limit': 55, 'mode': 'highway', 'text': ''})
    time.sleep(1.5); shot('home_idle', full=True)
    def gps(i=0): deck.send({'t': 'gps', 'src': 'deck', 'recv': 'uno-q', 'fix': 3, 'lat': 34.73, 'lon': -86.58 + i * 1e-5, 'alt': 190, 'mph': 62, 'hdg': 90, 'sats': 12, 'vis': 15, 'hdop': 0.9, 'utc': '12:00:%02d' % (i % 60)})
    deck.send({'t': 'nav', 'active': True, 'status': 'driving', 'dest': 'Redstone Gateway', 'step': 'Turn right onto Memorial Parkway Southwest', 'dist': '0.4 mi', 'remaining': '12 mi', 'eta': '18:40'})
    gps(1); time.sleep(1.5); shot('home_nav', full=True)

    def tap(x, y, ms=150): deck.send({'t': 'tap', 'x': int(x), 'y': int(y), 'ms': ms})
    def tap_view(x, y, name, t=5):
        mark = len(log()); tap(x, y); ok = wait_log('ui: view -> ' + name, t, mark); time.sleep(0.8); return ok
    def home(full=False): return tap_view(76, 100, 'DECK')            # y 100 is inside HOME with or without the top bar
    def place(i): return CX + (i % 3) * 231 + 109, CY + 332 + (i // 3) * 164 + 76          # the six place buttons on HOME
    def tile(i): return CX + 692 + (i % 4) * 186 + 87, CY + (i // 4) * 330 + 159            # the eight view tiles
    def row(col, i): return CX + col * 718 + 300, CY + 76 + i * 96 + 44                      # PLACES rows (0 favorites, 1 lookups)
    def act(col, i): return CX + col * 718 + 706 - 75, CY + 76 + i * 96 + 44                 # REMOVE / SAVE beside a row
    def conf(prefix): return [l for l in open(root + '/etc/bimo.conf').read().splitlines() if l.startswith(prefix)]

    # STOP ROUTE inside the NAVIGATE tile (acts on release) -> ctrl nav_stop
    tap(CX + 549, CY + 264); res['stop_route_ctrl'] = bool(deck.got('ctrl', 'nav_stop'))
    deck.send({'t': 'nav', 'active': False, 'status': 'idle', 'where': 'Memorial Pkwy SW'}); time.sleep(1.0)
    # the NAVIGATE tile -> the map
    res['tile_navigate'] = tap_view(CX + 300, CY + 150, 'GPS')
    mp = Mirror('deck-map', 'map', 1136, 720); time.sleep(0.8)
    for i in range(6): mp.msg(1, open('%s/map_%02d.jpg' % (frames_dir, i), 'rb').read()); gps(i + 2); time.sleep(0.25)
    time.sleep(2.0); shot('map', full=True)
    res['rail_home_from_map'] = home()
    # FAVORITE 1 -> nav_go "Home"; RECENT 1 -> the newest lookup that is not one of the favourites shown
    x, y = place(0); mark = len(log()); tap(x, y); m = deck.got('cmd', 'nav_go'); res['favorite_cmd'] = m and m.get('text'); res['favorite_opens_map'] = wait_log('ui: view -> GPS', 5, mark); time.sleep(0.8); home()
    x, y = place(3); tap(x, y); m = deck.got('cmd', 'nav_go'); res['recent_cmd'] = m and m.get('text'); time.sleep(0.8); home()
    # PLACES: the lists, EDIT, SAVE a lookup as a favourite, REMOVE one, then use the new favourite
    x, y = place(5); tap(x, y); time.sleep(1.2); shot('places', full=True)
    tap(CX + 1424 - 75, CY + 36); time.sleep(0.8)                                       # EDIT on
    x, y = act(1, 2); tap(x, y); time.sleep(0.8)                                         # SAVE "Redstone Gateway, Huntsville" (third lookup)
    res['fav_after_save'] = conf('nav_fav'); shot('places_edit', full=True)
    x, y = row(0, 0); tap(x, y); res['edit_blocks_go'] = deck.got('cmd', 'nav_go', 1.5) is None
    x, y = act(0, 1); tap(x, y); time.sleep(0.8); res['fav_after_remove'] = conf('nav_fav')   # REMOVE "Work"
    tap(CX + 1424 - 75, CY + 36); time.sleep(0.8)                                       # EDIT off
    x, y = row(0, 1); mark = len(log()); tap(x, y); m = deck.got('cmd', 'nav_go'); res['places_row_cmd'] = m and m.get('text'); wait_log('ui: view -> GPS', 5, mark); time.sleep(0.8)
    home(); time.sleep(0.6); shot('home_places', full=True)
    # STATUS tile -> the old dashboard; HOME on the rail -> back to the drive page
    x, y = tile(7); tap(x, y); time.sleep(1.5); shot('status'); home()
    # PLACES > NEW DESTINATION -> the map with the keyboard up
    x, y = place(5); tap(x, y); time.sleep(0.8)
    res['new_dest_opens_map'] = tap_view(CX + 1424 - 150 - 12 - 145, CY + 36, 'GPS'); time.sleep(0.8); shot('search')
    # rail: DISPATCH (from the full-screen map; MIRROR's place until 1.5.0, see dispatch_ui.py), CAMS, RADAR
    res['rail_DISPATCH'] = tap_view(76, rail_y(2, True), 'DISPATCH')
    res['rail_CAMS'] = tap_view(76, rail_y(3), 'CAMS'); time.sleep(0.6); shot('cams', full=True)
    # FRONT CAM switch in CAMS -> front_cam=0 in the config, the CAMS tile on HOME says so
    tap(CX + 1241, CY + 607); time.sleep(1.2); res['front_cam_conf'] = conf('front_cam'); shot('cams_front_off', full=True)
    res['rail_RADAR'] = tap_view(76, rail_y(4), 'RADAR')
    home()
    x, y = tile(6); res['tile_SYSTEM'] = tap_view(x, y, 'SYSTEM'); home()
    x, y = tile(3); res['tile_BIMO'] = tap_view(x, y, 'BIMO')
    deck.send({'t': 'radar', 'band': 'Ka', 'freq': 34.700, 'str': 7, 'dir': 'front', 'alert': True, 'speed': 71, 'limit': 55, 'mode': 'highway', 'text': 'Ka ahead'})
    home(); time.sleep(1.0); shot('home_alert', full=True)
    res['alive'] = p.poll() is None
    res['lookups_in_conf'] = conf('nav_recent')
finally:
    L = log(); res['crash'] = 'signal ' in L
    if p.poll() is None: p.terminate(); time.sleep(0.5)
    if p.poll() is None: p.kill()
    print('RESULT', json.dumps(res, indent=1))
