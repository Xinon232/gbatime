#!/usr/bin/env python3
"""gbatime 3DS build in Azahar. Usage: tests/3ds/test_3ds.py gbatime.3dsx [workdir]
(AZAHAR=path to Azahar, AZAHAR_CONFIG=a prepared Azahar config folder).
Checks:
1. The clock on the bottom screen (320 wide), the top one dark; the
   system's clock used (no "Set the time" page).
2. L+R: the lock screen; START held 1 s: back.
3. Hold X 1 s: the top screen (400 wide), saved in /gbatime/SCREEN.3DS and
   after a restart; hold X again: the bottom.
   "Large" at first (the picture drawn 1.5 / 1.33 times bigger, over the
   whole screen); hold Y 1 s: "Normal" (smaller digits), saved too.
4. A FLAC, Ogg Vorbis, WAV, M4A (AAC) and Opus file as the countdown sound
   (Settings > Alarms > Countdown sound): the countdown rings with it
   (a 1 kHz tone recorded).
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path
import numpy as np
from PIL import Image
sys.path.insert(0, str(Path(__file__).resolve().parent))
import azahar  # noqa: E402

FAILS = []
DSP = {'/3ds/dspfirm.cdc': bytes(0x10000)}


def check(name, ok, info=''):
    print(('ok   ' if ok else 'FAIL ') + name + (f'  ({info})' if info else ''))
    if not ok:
        FAILS.append(name)


def screens(png):
    """(top 400x240, bottom 320x240)"""
    im = Image.open(png).convert('RGB')
    return im.crop((0, 0, 399, 240)), im.crop((40, 240, 360, 480))


def lum(im):
    a = np.asarray(im, dtype=np.float64)
    return a.mean()


def same(a, b):
    return np.array_equal(np.asarray(a), np.asarray(b))


def ink_span(im, y0, y1):
    a = np.asarray(im.convert('L'))[y0:y1]
    xs = np.where((a < 200).any(axis=0))[0]
    return (int(xs[0]), int(xs[-1])) if len(xs) else (-1, -1)


def digits_height(im):
    """the height of the clock's digits (dark rows near the top)"""
    a = np.asarray(im.convert('L'))[:120]
    rows = np.where((a < 60).sum(axis=1) > 6)[0]
    return int(rows[-1] - rows[0] + 1) if len(rows) else 0


def tone(raw, rate=32728):
    """(the strongest frequency, how many seconds were loud) of a raw s16 stereo file."""
    s = np.frombuffer(raw.read_bytes(), dtype='<i2').astype(np.float64)
    left = s[0::2]
    w = rate // 4
    wins = [left[i:i + w] for i in range(0, len(left) - w, w)]
    loud = [x for x in wins if np.sqrt((x * x).mean()) > 300]
    if not loud:
        return None, 0
    x = np.concatenate(loud[1:-1] or loud)
    f = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    return float(np.argmax(f) * rate / len(x)), len(loud) / 4


def main():
    app = Path(sys.argv[1]).resolve()
    work = Path(sys.argv[2] if len(sys.argv) > 2 else '/tmp/gbatime-3ds-test').resolve()
    work.mkdir(parents=True, exist_ok=True)
    home = work / 'home'
    conf = os.environ.get('AZAHAR_CONFIG')
    if conf and not (home / '.config').exists():
        shutil.copytree(conf, home / '.config')
    sd = azahar.make_sd(home, {'/gbatime/readme.txt': b'test\n'})

    out = work / 'a'
    s = ['wait 7000', 'shot clock', 'hold L+R 300', 'wait 1500', 'shot lock', 'hold START 1400', 'wait 1500',
         'shot unlock', 'hold X 1400', 'wait 2000', 'shot top']
    azahar.run(app, home, s, out)
    t, b = screens(out / 'clock.png')
    check('the clock on the bottom screen, top dark', lum(b) > 150 and lum(t) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    span = ink_span(b, 220, 240)
    check('the view tabs across the 320-wide screen', span[0] < 60 and span[1] > 260, f'ink x {span}')
    _, lock = screens(out / 'lock.png')
    _, unl = screens(out / 'unlock.png')
    check('L+R: the lock screen', not same(lock, b))
    check('START held 1 s: back to the clock', lum(unl) > 150 and not same(unl, lock))
    t, b = screens(out / 'top.png')
    check('hold X 1 s: the top screen, bottom dark', lum(t) > 150 and lum(b) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    span = ink_span(t, 220, 240)
    check('drawn 400 wide', span[0] < 70 and span[1] > 330, f'ink x {span}')
    saved = sd / 'gbatime/SCREEN.3DS'
    check('the top screen saved (/gbatime/SCREEN.3DS)', saved.exists(), repr(saved.read_bytes() if saved.exists() else None))

    out = work / 'b'
    azahar.run(app, home, ['wait 7000', 'shot boot', 'hold X 1400', 'wait 2000', 'shot bottom', 'hold Y 1400', 'wait 2000',
                           'shot normal'], out)
    t, b = screens(out / 'boot.png')
    check('restart: the top screen again', lum(t) > 150 and lum(b) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    t, b = screens(out / 'bottom.png')
    check('hold X again: the bottom screen', lum(b) > 150 and lum(t) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    _, n = screens(out / 'normal.png')
    big, small = digits_height(b), digits_height(n)
    check('Large: the clock 1.33 times as big as with Y (Normal)', 1.25 < big / max(small, 1) < 1.42, f'{big} / {small} px')
    check('the size saved', saved.read_bytes() == b'bottom\nnormal\n', repr(saved.read_bytes()))

    # the countdown sound from other formats
    m = work / 'media'
    m.mkdir(exist_ok=True)
    azahar.set_sdl_audio(home)
    for name, args in (('tone.flac', ['-ar', '44100']), ('tone.ogg', ['-ar', '44100', '-c:a', 'libvorbis']),
                       ('tone.wav', ['-ar', '32000']), ('tone.m4a', ['-ar', '44100', '-c:a', 'aac']),
                       ('tone.opus', ['-c:a', 'libopus'])):
        f = m / name
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'sine=frequency=1000:duration=20',
                        '-af', 'volume=0.5', '-ac', '1', *args, str(f)], check=True)
        azahar.make_sd(home, {'/gbatime/' + name: f.read_bytes(), **DSP})
        raw = work / (name + '.raw')
        raw.unlink(missing_ok=True)
        os.environ['AZAHAR_AUDIO'] = str(raw)
        s = ['wait 7000', 'tap SELECT', 'wait 800', 'tap DOWN', 'tap A', 'wait 800', 'tap DOWN', 'tap DOWN', 'tap A',
             'wait 1000', 'tap DOWN', 'tap DOWN', 'tap A', 'wait 500', 'shot pick', 'tap B', 'wait 500', 'shot alarms',
             'tap B', 'wait 500', 'tap B', 'wait 800', 'tap R', 'wait 800', 'tap RIGHT'] + ['tap DOWN'] * 5 + \
            ['tap RIGHT'] + ['tap UP'] * 5 + ['tap A', 'wait 9000', 'shot ring', 'tap A', 'wait 1500']
        azahar.run(app, home, s, work / name)
        del os.environ['AZAHAR_AUDIO']
        _, al = screens(work / name / 'alarms.png')
        hz, secs = tone(raw) if raw.exists() else (None, 0)
        check(f'{name} as the countdown sound: a 1 kHz tone rings', hz is not None and abs(hz - 1000) < 5 and secs >= 2,
              f'{hz} Hz, {secs} s loud')
    print(f'{len(FAILS)} failed' if FAILS else 'all passed')
    return 1 if FAILS else 0


if __name__ == '__main__':
    sys.exit(main())
