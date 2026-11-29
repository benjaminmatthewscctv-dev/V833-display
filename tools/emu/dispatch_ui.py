#!/usr/bin/env python3
"""DISPATCH view (1.5.0) under qemu-user: a pretend deck node sends "tasks", the view is opened from the rail, APPROVE /
DENY / CANCEL and a typed request are read back from the commands the deck receives; then the rail (no MIRROR button)
and the three ways the mirror view still opens (hub "view", a screen starting to arrive, HOME's tile).
usage: dispatch_ui.py <binary> <label> <frames_dir> <out_dir>      (frames: make_frames.py; screenshots are 1600x720)"""
import json, os, signal, socket, struct, subprocess, sys, threading, time, zlib

binary, label, frames_dir, out_dir = sys.argv[1:5]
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
                try: self.rx.append((json.loads(line), line.decode(errors='replace')))
                except ValueError: pass
    def send(self, o):
        with self.lock: self.s.sendall((json.dumps(o) + '\n').encode())
    def got(self, ident, timeout=4):                 # the next {"t":"cmd","id":ident,...} line, as it came off the socket
        t0 = time.time()
        while time.time() - t0 < timeout:
            for m in self.rx:
                if m[0].get('t') == 'cmd' and m[0].get('id') == ident: self.rx.remove(m); return m[1]
            time.sleep(0.1)
        return None
    def close(self): self.s.close()
class Mirror:
    def __init__(self, name, role, w, h):
        self.s = socket.create_connection(('127.0.0.1', 5833), timeout=5)
        self.msg(2, json.dumps({'name': name, 'role': role, 'w': w, 'h': h, 'touch': False}).encode())
    def msg(self, t, payload): self.s.sendall(b'BMR1' + bytes([t, 0, 0, 0]) + struct.pack('<I', len(payload)) + payload)
    def close(self): self.s.close()

CX, CY = 160, 60                                    # content origin on the 1600x720 UI (rail 152 + 8, top bar 52 + 8)
def rail_y(i): return 52 + 6 + 63 + i * 132.4       # HOME, MAP, DISPATCH, CAMS, RADAR
def row(i): return CX + 400, CY + 60 + i * 100 + 44 # the five request rows
TA = (CX + 796 + 300, CY + 52)                      # the request box
SPEAK = (CX + 796 + 150, CY + 116 + 36)
SEND = (CX + 796 + 312 + 158, CY + 116 + 36)
def act(i): return CX + 796 + 15 + i * 203 + 95, CY + 200 + 15 + 346 + 36      # APPROVE, DENY, CANCEL in the detail panel
KEYS = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'keys.json')))

fails = []; lines = []
def check(name, ok, detail=''):
    print('%-74s %s %s' % (name, 'ok' if ok else 'FAIL', detail))
    if not ok: fails.append(name)
def item(i, s, x, m): return {'id': i, 's': s, 'x': x, 'm': m}
T_ASK = item('t-1a2b3c', 'ask', 'text the other radio that I am late', 'lora_send to "Base": "Running 20 min late" - send it?')
T_RUN = item('t-77aa01', 'run', 'find a gas station on the way to Redstone Gateway', 'searching along the route...')
T_DONE = item('t-5e0f12', 'done', 'what is the weather in Huntsville tonight', 'Clear, low 41 F, light north wind. No rain before Sunday.')
T_FAIL = item('t-09c4d1', 'fail', 'turn the garage lights off', 'home assistant did not answer (timeout after 20 s)')
def tasks(deck, items, brain='home', online=1, n=7): deck.send({'t': 'tasks', 'brain': brain, 'online': online, 'n': n, 'items': items})

try:
    if not wait_log('ui: up', 120): raise SystemExit('firmware did not come up:\n' + log()[-3000:])
    time.sleep(2.5)
    deck = Hub('deckhub', 'deck'); time.sleep(0.5)
    def tap(x, y, ms=150, settle=0.7): deck.send({'t': 'tap', 'x': int(x), 'y': int(y), 'ms': ms}); time.sleep(ms / 1000.0 + settle)
    def tap_view(x, y, name, t=5):
        mark = len(log()); deck.send({'t': 'tap', 'x': int(x), 'y': int(y), 'ms': 150}); ok = wait_log('ui: view -> ' + name + '\n', t, mark); time.sleep(0.9); return ok
    def cmd(ident, t=4):
        l = deck.got(ident, t)
        if l: lines.append(l)
        return l

    # ---- the rail: HOME, MAP, DISPATCH, CAMS, RADAR; the third button opens DISPATCH, nothing on it opens MIRROR
    shot('home')
    check('rail button 3 opens DISPATCH', tap_view(76, rail_y(2), 'DISPATCH'))
    shot('dispatch_empty')                                   # a deck node, but no tasks message yet: NO DISPATCHER

    # ---- (a) four requests, the second one asking: it selects itself
    tasks(deck, [T_RUN, T_ASK, T_DONE, T_FAIL]); time.sleep(1.2)
    shot('dispatch_tasks')
    # ---- (b) APPROVE -> dispatch_act "approve <id>"; a second touch inside 4 s sends nothing
    x, y = act(0); tap(x, y); l = cmd('dispatch_act')
    check('APPROVE sends dispatch_act approve t-1a2b3c', l == '{"t":"cmd","id":"dispatch_act","text":"approve t-1a2b3c"}', repr(l))
    tap(x, y, settle=0.3); check('a second touch right after sends nothing', deck.got('dispatch_act', 1.2) is None)
    shot('dispatch_approved')
    # the deck reports it running: CANCEL is offered, APPROVE / DENY are gone (a touch where APPROVE was sends nothing)
    tasks(deck, [T_RUN, dict(T_ASK, s='run', m='sending over LoRa...'), T_DONE, T_FAIL]); time.sleep(1.0)
    x, y = act(0); tap(x, y, settle=0.3); check('no APPROVE on a running request', deck.got('dispatch_act', 1.2) is None)
    x, y = act(2); tap(x, y); l = cmd('dispatch_act')
    check('CANCEL on the running request', l == '{"t":"cmd","id":"dispatch_act","text":"cancel t-1a2b3c"}', repr(l))
    # a new request asks: selected by itself again, DENY
    T_ASK2 = item('t-c0ffee', 'ask', 'open the garage door', 'garage_door open - it is 23:10, are you sure?')
    tasks(deck, [T_ASK2, T_RUN, dict(T_ASK, s='stop', m='cancelled'), T_DONE, T_FAIL], n=8); time.sleep(1.0)
    shot('dispatch_ask2')
    x, y = act(1); tap(x, y); l = cmd('dispatch_act')
    check('DENY on the new asking request', l == '{"t":"cmd","id":"dispatch_act","text":"deny t-c0ffee"}', repr(l))
    # touching a row selects it: row 2 is the running one -> CANCEL acts on it; row 4 (done) offers nothing
    x, y = row(1); tap(x, y)
    x, y = act(2); tap(x, y); l = cmd('dispatch_act')
    check('row 2 selected by touch, CANCEL acts on it', l == '{"t":"cmd","id":"dispatch_act","text":"cancel t-77aa01"}', repr(l))
    x, y = row(3); tap(x, y); shot('dispatch_done_selected')
    x, y = act(2); tap(x, y, settle=0.3); check('a finished request offers no CANCEL', deck.got('dispatch_act', 1.2) is None)
    # the deck's own model, then the home dispatcher gone
    tasks(deck, [T_ASK2, T_RUN, T_DONE], brain='local', online=0, n=3); time.sleep(1.0); shot('dispatch_local')

    # ---- (c) a typed request: the box and SEND stay above the keyboard
    tap(*TA); time.sleep(0.6); shot('dispatch_keyboard')
    for ch in 'call home':
        tap(*KEYS['space' if ch == ' ' else ch], ms=110, settle=0.35)
    shot('dispatch_typed')
    tap(*SEND); l = cmd('dispatch_new')
    check('typed request, SEND -> dispatch_new', l == '{"t":"cmd","id":"dispatch_new","text":"call home"}', repr(l))
    time.sleep(0.6); shot('dispatch_sent')
    tap(*SEND, settle=0.3); check('SEND with an empty box sends nothing', deck.got('dispatch_new', 1.2) is None)
    # SPEAK: there is no microphone under qemu, so only the refusal can be seen here (the label goes back to SPEAK)
    mark = len(log()); tap(*SPEAK); time.sleep(1.5); shot('dispatch_speak_nomic')

    # ---- (d) the mirror view without a rail button
    mark = len(log()); deck.send({'t': 'view', 'name': 'mirror'})
    check('hub view "mirror" opens the MIRROR view', wait_log('ui: view -> MIRROR\n', 5, mark)); time.sleep(1.0); shot('mirror_by_view_msg')
    check('the rail leaves it (HOME)', tap_view(76, rail_y(0), 'DECK'))
    check('HOME tile MIRROR opens it', tap_view(CX + 692 + 87, CY + 159, 'MIRROR'))
    check('rail DISPATCH from the mirror view', tap_view(76, rail_y(2), 'DISPATCH'))
    # the map's renderer connecting is not a screen: nothing happens
    mark = len(log()); mp = Mirror('deck-map', 'map', 1136, 720); time.sleep(0.3)
    for i in range(4): mp.msg(1, open('%s/map_%02d.jpg' % (frames_dir, i), 'rb').read()); time.sleep(0.3)
    time.sleep(2.0); check('a map source does not open MIRROR', 'ui: view -> MIRROR' not in log()[mark:])
    # the deck starts mirroring (bimo-mirror.py says role "deck"): the view opens by itself, and DISPATCH comes back when it stops
    mark = len(log()); sm = Mirror('deckhub', 'deck', 800, 480); time.sleep(0.3)
    scr = [open('%s/scr_%02d.jpg' % (frames_dir, i), 'rb').read() for i in range(12)]
    for k in range(8): sm.msg(1, scr[k % 12]); time.sleep(0.15)
    check('a deck screen starting to arrive opens MIRROR', wait_log('ui: view -> MIRROR\n', 5, mark))
    for k in range(12): sm.msg(1, scr[k % 12]); time.sleep(0.15)
    time.sleep(1.5); shot('mirror_auto')
    mark = len(log()); sm.close()
    check('the stream ends: back to DISPATCH', wait_log('ui: view -> DISPATCH\n', 6, mark)); time.sleep(1.0); shot('dispatch_after_mirror')
    # leaving by hand is respected: stream running, HOME pressed, stream ends -> still HOME
    sm = Mirror('deckhub', 'deck', 800, 480); time.sleep(0.3); mark = len(log())
    for k in range(8): sm.msg(1, scr[k % 12]); time.sleep(0.15)
    wait_log('ui: view -> MIRROR\n', 5, mark)
    check('HOME on the rail leaves a running mirror', tap_view(76, rail_y(0), 'DECK'))
    for k in range(10): sm.msg(1, scr[k % 12]); time.sleep(0.15)
    mark2 = len(log()); time.sleep(1.5); sm.close(); time.sleep(2.5)
    check('it is not taken back, and its end changes nothing', 'ui: view ->' not in log()[mark2:], log()[mark2:][-200:])
    # a camera picture shown full screen (what the rear camera's takeover does) is not interrupted: the mirror waits for it to end
    tap_view(76, rail_y(3), 'CAMS'); tap(CX + 1348, CY + 539); time.sleep(0.5)             # CAMS, FULL
    mark = len(log()); sm = Mirror('deckhub', 'deck', 800, 480); time.sleep(0.3)
    for k in range(20): sm.msg(1, scr[k % 12]); time.sleep(0.15)
    check('full-screen camera view: the mirror does not take it', 'ui: view ->' not in log()[mark:], log()[mark:][-200:])
    mark = len(log()); deck.send({'t': 'view', 'name': 'dispatch'})
    for k in range(14): sm.msg(1, scr[k % 12]); time.sleep(0.15)
    check('camera view over: the waiting mirror opens', wait_log('ui: view -> MIRROR\n', 5, mark))
    mark = len(log()); sm.close()
    check('and hands back to the view under it', wait_log('ui: view -> DISPATCH\n', 6, mark)); time.sleep(0.8)
    # the deck node goes away: NO DISPATCHER
    tap_view(76, rail_y(2), 'DISPATCH'); deck2 = Hub('probe', 'other'); time.sleep(0.3); deck.close(); time.sleep(2.0)
    shot('dispatch_no_deck')
    check('alive, no crash', p.poll() is None and 'signal ' not in log())
finally:
    try: p.terminate()
    except Exception: pass
print('HUB LINES RECEIVED:'); [print('  ' + l) for l in lines]
print('RESULT', 'all passed' if not fails else 'FAILED: ' + '; '.join(fails))
