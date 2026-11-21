#!/usr/bin/env python3
"""Test JPEG frames for the display's mirror port (baseline 4:2:0, sizes are multiples of 16), used by run_scenario.py.
usage: make_frames.py [out_dir]     (default: <temp>/bimo-frames; needs Pillow)"""
import os, sys, tempfile
from PIL import Image, ImageDraw
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(tempfile.gettempdir(), 'bimo-frames')
os.makedirs(out, exist_ok=True)
def mk(w, h, n, tag):
    for i in range(n):
        im = Image.new('RGB', (w, h), (18, 40, 30))
        d = ImageDraw.Draw(im)
        for gx in range(0, w, 80): d.line([(gx, 0), (gx, h)], fill=(40, 70, 60))
        for gy in range(0, h, 80): d.line([(0, gy), (w, gy)], fill=(40, 70, 60))
        x = 40 + i * (w - 160) // max(1, n - 1)
        d.rectangle([x, h // 2 - 60, x + 80, h // 2 + 60], fill=(0, 220, 255))       # cyan marker moving left to right
        d.rectangle([0, 0, 220, 60], fill=(200, 30, 30)); d.text((12, 20), '%s frame %02d' % (tag, i), fill=(255, 255, 255))
        d.rectangle([w - 60, h - 60, w - 1, h - 1], fill=(30, 30, 220))             # blue corner (chroma order check)
        im.save(os.path.join(out, '%s_%02d.jpg' % (tag, i)), 'JPEG', quality=80, subsampling=2, progressive=False, optimize=False)
mk(1136, 720, 12, 'map')
mk(800, 480, 12, 'scr')
print(out, len(os.listdir(out)))
