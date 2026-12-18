#!/usr/bin/env python3
"""gbatime NDS build in melonDS (DS mode, the SD card on an emulated
flashcart through DLDI). Usage: tests/nds/test_nds.py nds/gbatime.nds [workdir]
(MELONDS=path to melonDS).
Checks:
1. The clock on the bottom screen, the top one dark; the console's clock
   used (no "Set the time" page at the first start).
2. R: the countdown. Set to 0:00:05 and started; the lid closed while it
   runs: both screens dark, and the countdown still rings (sound recorded
   while the lid is closed). Lid opened: the ring screen; A stops it.
3. L+R: the lock screen with "Hold START or SELECT to unlock"; START held
   1 s: back, the same view.
4. Hold X 1 s: the top screen, saved in /gbatime/SCREEN.NDS and kept after
   a restart.
"""
import os
import struct
import sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).resolve().parent))
import melon  # noqa: E402

FAILS = []


def check(name, ok, info=''):
    print(('ok   ' if ok else 'FAIL ') + name + (f'  ({info})' if info else ''))
    if not ok:
        FAILS.append(name)


def screens(png):
    im = Image.open(png).convert('RGB')
    return im.crop((0, 0, 256, 192)), im.crop((0, 192, 256, 384))


def lum(im):
    px = list(im.get_flattened_data())
    return sum(sum(p) for p in px) / (3 * im.size[0] * im.size[1])


def same(a, b):
    return list(a.get_flattened_data()) == list(b.get_flattened_data())


def loud_runs(raw, rate=32768, win=0.25):
    """Per 0.25 s window: the RMS of the recorded 16-bit stereo sound."""
    n = len(raw) // 4
    s = struct.unpack('<%dh' % (n * 2), raw[:n * 4])
    w = int(rate * win)
    out = []
    for i in range(0, n - w, w):
        seg = s[2 * i:2 * (i + w):2]
        out.append((sum(v * v for v in seg) / len(seg)) ** 0.5)
    return out


def main():
    rom = Path(sys.argv[1]).resolve()
    work = Path(sys.argv[2] if len(sys.argv) > 2 else '/tmp/gbatime-nds-test').resolve()
    work.mkdir(parents=True, exist_ok=True)
    img = work / 'card.img'
    melon.make_card(img, {'/gbatime/readme.txt': b'test\n'})
    out = work / 'a'
    audio = work / 'sound.raw'
    if audio.exists():
        audio.unlink()
    os.environ['MELON_AUDIO'] = str(audio)
    s = ['wait 6000', 'shot clock', 'tap R', 'wait 800', 'shot cd',
         'tap RIGHT', 'wait 200'] + ['tap DOWN', 'wait 150'] * 5 + ['tap RIGHT', 'wait 200'] + \
        ['tap UP', 'wait 150'] * 5 + ['wait 500', 'shot set', 'tap A', 'wait 800', 'tap LID', 'wait 2000', 'shot lid',
         'wait 6000', 'shot lidring', 'tap LID', 'wait 2500', 'shot ring', 'tap A', 'wait 1500', 'shot stopped',
         'wait 2500', 'hold L+R 300', 'wait 1500', 'shot lock', 'hold START 1400', 'wait 1500', 'shot unlock',
         'hold X 1400', 'wait 1500', 'shot top']
    melon.run(rom, img, s, out)
    del os.environ['MELON_AUDIO']
    t, b = screens(out / 'clock.png')
    check('the clock on the bottom screen, top dark', lum(b) > 150 and lum(t) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    _, cd = screens(out / 'cd.png')
    check('R: another view (the countdown)', not same(cd, b))
    _, st = screens(out / 'set.png')
    check('the countdown set (the picture changed)', not same(st, cd))
    for name in ('lid', 'lidring'):
        t, b = screens(out / f'{name}.png')
        check(f'lid closed ({name}): both screens dark', lum(t) < 5 and lum(b) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    t, ring = screens(out / 'ring.png')
    _, stopped = screens(out / 'stopped.png')
    check('lid opened: the ring screen', lum(ring) > 20 and not same(ring, st), f'{lum(ring):.0f}')
    check('A: the ring stopped', not same(stopped, ring))
    rms = loud_runs(audio.read_bytes()) if audio.exists() else []
    loud = [i for i, v in enumerate(rms) if v > 300]
    check('the ring sound recorded (it plays while the lid is closed)', len(loud) >= 8,
          f'{len(loud)} loud windows of {len(rms)}')
    tail = rms[-6:] if rms else []
    check('quiet after A', tail and max(tail) < 100, f'tail rms {[round(v) for v in tail]}')
    _, lock = screens(out / 'lock.png')
    _, unl = screens(out / 'unlock.png')
    check('L+R: the lock screen', not same(lock, stopped))
    check('START held: the same view again', same(unl, stopped) or lum(unl) > 150)
    t, b = screens(out / 'top.png')
    check('hold X: the top screen', lum(t) > 150 and lum(b) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    check('the choice saved in /gbatime/SCREEN.NDS', melon.read_card(img, '/gbatime/SCREEN.NDS') is not None,
          str(melon.list_card(img, '/gbatime')))
    out2 = work / 'b'
    melon.run(rom, img, ['wait 6000', 'shot again'], out2)
    t, b = screens(out2 / 'again.png')
    check('after a restart: still the top screen', lum(t) > 150 and lum(b) < 5, f'{lum(t):.0f}/{lum(b):.0f}')
    print('FAILED: ' + ', '.join(FAILS) if FAILS else 'all passed')
    return 1 if FAILS else 0


if __name__ == '__main__':
    sys.exit(main())
