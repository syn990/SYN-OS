#!/usr/bin/env python3
"""Makes resources/syn-trace.ico (the Windows exe's and window's icon)
from resources/syn-trace.svg: rsvg-convert draws the SVG at each size
Windows asks icons for, and those PNGs go into one .ico. Run it again
whenever the SVG changes.

    tools/make-ico.py
"""
import pathlib
import struct
import subprocess

res = pathlib.Path(__file__).resolve().parent.parent / "resources"
sizes = [16, 20, 24, 32, 40, 48, 64, 256]
pngs = [subprocess.run(["rsvg-convert", "-w", str(n), "-h", str(n), str(res / "syn-trace.svg")],
                       check=True, capture_output=True).stdout for n in sizes]
# ICONDIR, one ICONDIRENTRY per size (0 means 256), then the PNGs.
out = struct.pack("<HHH", 0, 1, len(sizes))
offset = 6 + 16 * len(sizes)
for n, png in zip(sizes, pngs):
    out += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(png), offset)
    offset += len(png)
(res / "syn-trace.ico").write_bytes(out + b"".join(pngs))
print("wrote syn-trace.ico (%s px)" % ", ".join(map(str, sizes)))
