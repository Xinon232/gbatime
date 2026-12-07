#!/usr/bin/env python3
# Halim Jarrar, 2026. GPL-3.0-or-later.
"""Writes app/data/default_alarm.bin, the built-in alarm (sound.c): the
sound of assets/default_alarm.wav (CC0, see assets/README.md) as mono 32768
Hz, levelled to -1 dBFS, then gbavideo's 9-bit output: every sample q
(-256..255, noise shaped) as two signed bytes a = q >> 1 and b = q - a; all
a, then all b. Needs ffmpeg.

  python3 tools/make_alarm.py [SOUND]
"""
import subprocess
import sys
from array import array
from pathlib import Path

R = Path(__file__).resolve().parent.parent
src = sys.argv[1] if len(sys.argv) > 1 else str(R / 'assets' / 'default_alarm.wav')
raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-ac', '1', '-ar', '32768', '-f', 's16le', '-'],
                     capture_output=True, check=True).stdout
x = array('h', raw)
peak = max(1, max(abs(v) for v in x))
g = 29204 / peak                       # -1 dBFS
n = len(x) & ~3
a = bytearray(n)
b = bytearray(n)
e = 0
for i in range(n):
    y = int(round(x[i] * g)) + e
    y = max(-32768, min(32511, y))
    q = (y + 64) >> 7
    e = y - (q << 7)
    ha = q >> 1
    a[i] = ha & 255
    b[i] = (q - ha) & 255
out = R / 'app' / 'data' / 'default_alarm.bin'
out.write_bytes(bytes(a) + bytes(b))
print(f'{out}: {n} samples ({n / 32768:.2f} s), gain {g:.2f}')
