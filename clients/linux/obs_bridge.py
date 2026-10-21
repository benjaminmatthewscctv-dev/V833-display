#!/usr/bin/env python3
"""
obs_bridge.py - STUDIO panel for the channel: bridges OBS Studio (obs-websocket
v5, built into OBS 28+) to the BIMO display (hub role "studio").

The display shows: ON AIR / recording state, scene buttons, stream & record
toggles, mic mute, stream time, dropped frames, CPU. Pressing a scene button
on the display switches OBS.

    pip install websocket-client
    python3 obs_bridge.py --obs-host 127.0.0.1 --obs-port 4455 --obs-password SECRET --host 192.168.43.1
"""
import argparse
import base64
import hashlib
import json
import threading
import time
from bimohub import HubClient

try:
    import websocket  # websocket-client
except ImportError:
    raise SystemExit("pip install websocket-client")


class OBS:
    def __init__(self, host, port, password):
        self.url, self.password = f"ws://{host}:{port}", password
        self.ws = None
        self.lock = threading.Lock()
        self.rid = 0
        self.pending = {}
        self.on_event = None
        self.connected = False

    def connect(self):
        self.ws = websocket.WebSocket()
        self.ws.connect(self.url, timeout=5)
        hello = json.loads(self.ws.recv())
        d = hello["d"]
        ident = {"rpcVersion": 1, "eventSubscriptions": 0x7FF}
        if "authentication" in d:
            a = d["authentication"]
            secret = base64.b64encode(hashlib.sha256((self.password + a["salt"]).encode()).digest()).decode()
            auth = base64.b64encode(hashlib.sha256((secret + a["challenge"]).encode()).digest()).decode()
            ident["authentication"] = auth
        self.ws.send(json.dumps({"op": 1, "d": ident}))
        resp = json.loads(self.ws.recv())
        if resp.get("op") != 2:
            raise RuntimeError("obs auth failed")
        self.connected = True
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        try:
            while True:
                m = json.loads(self.ws.recv())
                if m["op"] == 7:
                    ev = threading.Event()
                    self.pending[m["d"]["requestId"]] = (ev, m["d"])
                    ev.set()
                elif m["op"] == 5 and self.on_event:
                    self.on_event(m["d"]["eventType"], m["d"].get("eventData", {}))
        except Exception:
            self.connected = False

    def req(self, rtype, data=None, timeout=3):
        with self.lock:
            self.rid += 1
            rid = str(self.rid)
            self.ws.send(json.dumps({"op": 6, "d": {"requestType": rtype, "requestId": rid, "requestData": data or {}}}))
        t0 = time.time()
        while time.time() - t0 < timeout:
            if rid in self.pending:
                ev, d = self.pending.pop(rid)
                return d.get("responseData", {}), d["requestStatus"]["result"]
            time.sleep(0.01)
        return {}, False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=None, help="BIMO display")
    ap.add_argument("--obs-host", default="127.0.0.1")
    ap.add_argument("--obs-port", type=int, default=4455)
    ap.add_argument("--obs-password", default="")
    ap.add_argument("--name", default="OBS")
    args = ap.parse_args()

    hub = HubClient(args.name, role="studio", host=args.host, version="1.0")
    obs = OBS(args.obs_host, args.obs_port, args.obs_password)
    scenes = []
    st = {"stream": 0, "rec": 0, "mic_mute": 0, "scene": "", "stream_time": "00:00:00", "rec_time": "00:00:00",
          "dropped": 0, "cpu": 0, "fps": 0, "mic_name": "Mic/Aux"}

    def push_controls():
        items = [
            {"id": "stream", "label": "STREAM", "kind": "toggle", "group": "Output", "color": "alert", "v": st["stream"]},
            {"id": "rec", "label": "RECORD", "kind": "toggle", "group": "Output", "color": "alert", "v": st["rec"]},
            {"id": "mic_mute", "label": "MIC MUTE", "kind": "toggle", "group": "Audio", "color": "warn", "v": st["mic_mute"]},
        ]
        for i, sc in enumerate(scenes[:12]):
            items.append({"id": f"scene{i}", "label": sc[:18], "kind": "button", "group": "Scenes",
                          "color": "accent" if sc == st["scene"] else ""})
        hub.controls(items)

    def refresh():
        d, ok = obs.req("GetSceneList")
        if ok:
            scenes[:] = [s["sceneName"] for s in reversed(d.get("scenes", []))]
            st["scene"] = d.get("currentProgramSceneName", "")
        d, ok = obs.req("GetStreamStatus")
        if ok:
            st["stream"] = int(d.get("outputActive", False)); st["stream_time"] = d.get("outputTimecode", "00:00:00")[:8]
            st["dropped"] = d.get("outputSkippedFrames", 0)
        d, ok = obs.req("GetRecordStatus")
        if ok:
            st["rec"] = int(d.get("outputActive", False)); st["rec_time"] = d.get("outputTimecode", "00:00:00")[:8]
        d, ok = obs.req("GetStats")
        if ok:
            st["cpu"] = round(d.get("cpuUsage", 0)); st["fps"] = round(d.get("activeFps", 0))
        d, ok = obs.req("GetInputMute", {"inputName": st["mic_name"]})
        if ok:
            st["mic_mute"] = int(d.get("inputMuted", False))

    def on_control(cid, v):
        if not obs.connected:
            hub.log("obs not connected", "warn"); return
        if cid == "stream":
            obs.req("StartStream" if v else "StopStream"); hub.log("stream " + ("start" if v else "stop"))
        elif cid == "rec":
            obs.req("StartRecord" if v else "StopRecord"); hub.log("record " + ("start" if v else "stop"))
        elif cid == "mic_mute":
            obs.req("SetInputMute", {"inputName": st["mic_name"], "inputMuted": bool(v)})
        elif cid.startswith("scene"):
            i = int(cid[5:])
            if i < len(scenes):
                obs.req("SetCurrentProgramScene", {"sceneName": scenes[i]}); hub.log("scene -> " + scenes[i])
        time.sleep(0.3); refresh(); push_controls()
    hub.on_control(on_control)

    def on_event(etype, data):
        if etype in ("CurrentProgramSceneChanged", "StreamStateChanged", "RecordStateChanged", "InputMuteStateChanged", "SceneListChanged"):
            refresh(); push_controls()
            if etype == "StreamStateChanged":
                hub.event("STUDIO", "ON AIR" if st["stream"] else "stream stopped", "alert" if st["stream"] else "info")
    obs.on_event = on_event
    hub.on_connect(lambda: push_controls())
    hub.start()

    while True:
        if not obs.connected:
            try:
                obs.connect(); hub.log("obs connected"); refresh(); push_controls()
            except Exception as e:  # noqa
                hub.telemetry("obs", "offline", label="OBS")
                time.sleep(5); continue
        refresh()
        hub.telemetry_batch([
            {"k": "onair", "label": "On air", "v": "LIVE" if st["stream"] else "off"},
            {"k": "stime", "label": "Stream time", "v": st["stream_time"]},
            {"k": "rtime", "label": "Record time", "v": st["rec_time"]},
            {"k": "scene", "label": "Scene", "v": st["scene"]},
            {"k": "fps", "label": "OBS fps", "v": st["fps"], "u": "", "min": 0, "max": 60},
            {"k": "cpu", "label": "OBS CPU", "v": st["cpu"], "u": "%", "min": 0, "max": 100},
            {"k": "drop", "label": "Dropped", "v": st["dropped"]},
        ])
        time.sleep(2)


if __name__ == "__main__":
    main()
