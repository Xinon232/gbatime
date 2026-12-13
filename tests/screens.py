#!/usr/bin/env python3
# halimj, 2026. GPL-3.0-or-later.
"""gbatime's screens in the emulator, for the manual: docs/screens/*.png
(2x) and a sheet of all of them.

  python3 tests/screens.py [--work DIR]
"""
import argparse
import sys
import tempfile
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
import test_app as t  # noqa: E402

R = Path(__file__).resolve().parents[1]
OUT = R / 'docs' / 'screens'


def shots(c, img, script, names, max_s=200, model='supercard', env=None):
    """script: KEYS with SHOT events; names: the file name of each SHOT in order."""
    d = c.work / 'shots'
    for f in d.glob('*.ppm'):
        f.unlink()
    c.run(img, script, model=model, max_frames=t.frames(max_s), shots=d, extra_env=env)
    got = sorted(d.glob('ui-*.ppm'))
    if len(got) != len(names):
        print('shots', len(got), 'of', len(names), names)
    for f, n in zip(got, names):
        im = Image.open(f).convert('RGB')
        im.resize((480, 320), Image.NEAREST).save(OUT / f'{n}.png')


def sb(**k):
    """A save with SuperFW clock digits (the default since 6.0)."""
    return common.save_bytes(**{'clock_font': 1, **k})


LOCKS = ['clock-light', 'clock-dark', 'analog-light', 'analog-dark', 'big-light', 'big-dark', 'black']


def lock_shots(c, k, S, only=None):
    """Each lock screen design (Settings: Lock screen), at 6:40 with an alarm
    at 6:52, the stopwatch and a countdown running; and the choice."""
    if not only:
        img = c.card(save=sb(lock_style=4))
        shots(c, img, k(t.set_time(6, 40), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+8:DOWN', '+10:A', 'w34:', '+20:DOWN', '+10:A', 'w7:', S),
              ['39-lock-choice'], max_s=40)
        img = c.card(save=sb(alarms=[(6 * 60 + 52, 1, ''), (7 * 60 + 30, 1, '')], count=(0, 10, 0), clock_font=0))
        shots(c, img, k(t.set_time(6, 40), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+30:SHOT', '+20:L+R:4', 'w24:', '+130:SHOT'),
              ['23-clock-inter', '38-lock-inter'], max_s=60)
    for i, name in enumerate(LOCKS):
        if only and name not in only:
            continue
        img = c.card(save=sb(alarms=[(6 * 60 + 52, 1, ''), (7 * 60 + 30, 1, '')], count=(0, 10, 0), lock_style=i))
        shots(c, img, k(t.set_time(6, 40), 'w20:', '+20:L', 'w21:', '+20:A', '+30:R', 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:',
                        '+20:L+R:4', 'w24:', *(['+60:A', '+30:SHOT'] if name == 'black' else ['+130:SHOT'])),   # (Black: a key shows the time)
              [f'{30 + i}-lock-{name}'], max_s=60)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--work')
    ap.add_argument('--locks', help='only these lock screens (comma list)')
    a = ap.parse_args()
    work = Path(a.work or tempfile.mkdtemp(prefix='gbt-screens-'))
    work.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    c = t.Ctx(work, ['supercard'])
    m = t.media(work)
    k = t.keys
    S = '+40:SHOT'
    if a.locks:
        return lock_shots(c, k, S, a.locks.split(','))
    alarms = [(6 * 60 + 30, 1, ''), (7 * 60, 1, m['mp3'].name), (7 * 60 + 15, 0, ''), (22 * 60, 0, m['mp3'].name)]
    img = c.card(gbatime=[m['mp3']], root=[m['mp3']], folders={'/Music': [m['mp3']]},
                 save=sb(alarms=alarms, count=(0, 10, 0)))
    # boot, clock, alarm page, sound picker, settings, a choice, about (at most 64 events a run)
    shots(c, img, k('w23:', '+30:SHOT', t.set_time(6, 12)[2:], 'w20:', '+70:SHOT', '+10:DOWN', '+10:DOWN', '+10:A:70', 'w26:', S,
                    '+10:DOWN', '+10:DOWN', '+10:A', 'w27:', S, '+10:B', 'w26:', '+10:B', 'w20:', '+20:SELECT', 'w6:', S,
                    '+10:DOWN', '+10:A', 'w32:', S, '+10:DOWN', '+10:A', 'w7:', S, '+10:B', 'w32:', '+10:B', 'w6:', '+10:UP', '+10:A', 'w23:', S,
                    '+10:B', 'w6:', '+10:B', 'w20:', '+20:'),
          ['01-set-time', '02-clock', '03-alarm', '04-sound', '05-settings', '05b-general', '06-time-format', '07-set-time-again'])
    shots(c, img, k(t.set_time(6, 12), 'w20:', '+20:SELECT', 'w6:', '+10:DOWN', '+10:DOWN', '+10:A', 'w33:', S, '+10:B', 'w6:', '+10:DOWN', '+10:A',
                    'w34:', S, '+10:B', 'w6:', '+10:DOWN', '+10:A', 'w8:', S, '+10:RIGHT', S),
          ['21-settings-alarms', '22-settings-display', '08-about', '09-controls'], max_s=60)
    # stopwatch, countdown, lock, ring, missed (the 6:30 alarm)
    img = c.card(gbatime=[m['mp3']], save=sb(alarms=alarms, count=(0, 10, 0)))
    shots(c, img, k(t.set_time(6, 29), 'w20:', '+20:L', 'w21:', '+20:A', '+50:A', '+50:A', '+50:A', '+60:A', '+40:SHOT', '+10:R', 'w20:', '+20:R', 'w22:', S, '+10:A',
                    '+100:SHOT', '+10:L+R:4', 'w24:', S, 'w25:', S, f'+{t.frames(301)}:', 'w29:', S, '+20:A', 'w24:', '+20:'),
          ['11-stopwatch', '12-countdown', '13-countdown-running', '14-lock', '15-ring', '16-missed'], max_s=500)
    # 12 h clock with a snooze
    img = c.card(save=sb(time_format=1, alarms=[(18 * 60 + 57, 1, '')]))
    shots(c, img, k('w23:', '+20:', '+8:UP', '+8:UP', '+8:UP', '+8:UP', '+8:UP', '+8:UP', '+8:RIGHT', '+8:DOWN', '+8:DOWN', '+8:DOWN',
                    '+8:DOWN', '+8:SHOT', '+8:A', 'w20:', 'w25:', S, '+20:B', 'w20:', S), ['17-set-time-12h', '18-ring-12h', '19-snoozed-12h'], max_s=300)
    # the import browser
    img = c.card(root=[m['mp3']], folders={'/Music': [m['mp3']]})
    shots(c, img, k(t.set_time(8, 0), 'w20:', *t.to_import(0)[:-1], 'w13:', S, '+10:DOWN', '+10:DOWN', '+10:A', 'w10:', S), ['10-import', '20-imported'], max_s=60)
    lock_shots(c, k, S)
    files = sorted(OUT.glob('[0-9]*.png'))
    sheet = Image.new('RGB', (2 * 480 + 30, ((len(files) + 1) // 2) * 330 + 10), (200, 200, 200))
    for i, f in enumerate(files):
        sheet.paste(Image.open(f), (10 + (i % 2) * 490, 10 + (i // 2) * 330))
    sheet.save(OUT / 'sheet.png')
    print(OUT / 'sheet.png')


if __name__ == '__main__':
    main()
