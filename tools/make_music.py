#!/usr/bin/env python3
# halimj, 2026. GPL-3.0-or-later.
"""Writes the built-in wake-up music (sound.c): app/data/good_morning.mp3 and
app/data/wake_up.mp3, mono 44.1 kHz 96 kbps MP3s (no tags, no Xing frame),
levelled to -14 LUFS (peaks -1.5 dBFS), from the originals (CC0, see
assets/README.md). Needs ffmpeg.

  python3 tools/make_music.py GOOD_MORNING.(ogg|wav) MOTIVATION_TO_WAKE_UP.mp3
  python3 tools/make_music.py --ds

--ds: the DS build's copies, app/data/ds/*.mp3 (from app/data's), mono
32 kHz 48 kbps, so the program fits the DS's 4 MB of RAM.
"""
import subprocess
import sys
from pathlib import Path

R = Path(__file__).resolve().parent.parent
MP3 = ['-c:a', 'libmp3lame', '-map_metadata', '-1', '-write_xing', '0', '-id3v2_version', '0']
if sys.argv[1:2] == ['--ds']:
    (R / 'app' / 'data' / 'ds').mkdir(exist_ok=True)
    for name in ('good_morning.mp3', 'wake_up.mp3'):
        out = R / 'app' / 'data' / 'ds' / name
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(R / 'app' / 'data' / name), '-ac', '1', '-ar', '32000',
                        '-b:a', '48k', *MP3, str(out)], check=True)
        print(out, out.stat().st_size)
    sys.exit()
for src, name in zip(sys.argv[1:3], ('good_morning.mp3', 'wake_up.mp3')):
    out = R / 'app' / 'data' / name
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-af', 'loudnorm=I=-14:TP=-1.5:LRA=11', '-ac', '1', '-ar', '44100',
                    '-b:a', '96k', *MP3, str(out)], check=True)
    print(out, out.stat().st_size)
