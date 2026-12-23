#!/usr/bin/env python3
# halimj, 2026. GPL-3.0-or-later.
"""gbatime in the emulator (mGBA with gbaSD's cart models): setting the
time, the clock's accuracy and correction, alarms with the built-in sound,
an MP3 and a GB3 file (and a missing file), snooze, a missed alarm, the
countdown (also in the background and while locked), the stopwatch, the
lock, importing a sound, editing and deleting alarms, the settings and the
save. The core runs on all three cart models (SuperCard SD, EZ-Flash Omega,
EverDrive GBA). GB3 files are made with gbamp3's tools/gbacache.py (GBAMP3 =
its repository, default ../gbamp3-dev or ../gbamp3); without it the GB3
check is skipped.

  python3 tests/test_app.py [--work DIR] [--models all|supercard] [--sheet docs/screens.png]
"""
import argparse
import os
import subprocess
import sys
import tempfile
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
from common import SCR, FPS  # noqa: E402

R = Path(__file__).resolve().parents[1]
FAILS = []
RESULTS = []


def check(name, ok, info=''):
    RESULTS.append((name, bool(ok), info))
    print(f'{"ok  " if ok else "FAIL"} {name} {info}')
    if not ok:
        FAILS.append(name)


def ffmpeg(*a):
    common.run(['ffmpeg', '-v', 'error', '-y', *a])


def gbamp3_tools():
    for p in [os.environ.get('GBAMP3', ''), R.parent / 'gbamp3-dev', R.parent / 'gbamp3']:
        if p and (Path(p) / 'tools' / 'gbacache.py').exists():
            return Path(p) / 'tools'
    return None


def media(w):
    m = {}
    p = w / 'Wake Up.mp3'
    if not p.exists():   # a 3 s beeping tone, 128 kbps stereo 44.1 kHz with tags
        ffmpeg('-f', 'lavfi', '-i', 'sine=frequency=880:sample_rate=44100:duration=3', '-af', 'volume=4,apulsator=hz=4,aformat=channel_layouts=stereo',
               '-c:a', 'libmp3lame', '-b:a', '128k', '-metadata', 'title=Wake', str(p))
    m['mp3'] = p
    tools = gbamp3_tools()
    if tools:
        sys.path.insert(0, str(tools))
        import numpy as np
        import gbacache as g
        p = w / 'Morning.gb3'
        if not p.exists():
            raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(m['mp3']), '-ar', '32768', '-ac', '2', '-f', 's16le', '-'],
                                 capture_output=True, check=True).stdout
            pcm = np.frombuffer(raw, '<i2').reshape(-1, 2).astype(np.int64)
            p.write_bytes(g.build(pcm, 32768, g.metadata({'title': 'Morning'}), None, channels=2))
        m['gac'] = p
    return m


class Ctx:
    def __init__(self, work, models):
        self.work = work
        self.rom = Path(os.environ['GBT_ROM']) if os.environ.get('GBT_ROM') else common.build_app()[0]   # (GBT_ROM: test another build)
        self.runners = common.build_runners(work)
        self.models = models
        self.n = 0

    def card(self, **kw):
        self.n += 1
        img = self.work / f'card-{self.n}.img'
        if img.exists():
            img.unlink()
        return common.make_card(img, self.work, **kw)

    def run(self, img, keys, model='supercard', max_frames=60000, sound_log=None, shots=None, burst=0, extra_env=None):
        env = {'BURST': str(burst)} if burst else {}
        env.update(extra_env or {})
        if sound_log:
            env['SOUND_LOG'] = str(sound_log)
        return common.run_app(self.runners, model, self.rom, img, keys, extra_env=env, max_frames=max_frames, shots=shots)


# ---- key scripts (app_runner KEYS) ----
def set_time(h, m):
    """From the boot's time editor (12:00): to h:m (24 h), then A."""
    k = ['w23:', '+20:']
    dh = (h - 12) % 24
    k += ['+8:UP'] * dh if dh <= 12 else ['+8:DOWN'] * (24 - dh)
    k.append('+8:RIGHT')
    k += ['+8:UP'] * m if m <= 30 else ['+8:DOWN'] * (60 - m)
    k.append('+8:A')
    return k


def keys(*parts):
    out = []
    for p in parts:
        out += p if isinstance(p, list) else [p]
    return ';'.join(out)


def newest_save(img, work):
    sv = [common.read_save(common.card_read(img, f'/gbatime/GBATIME.SYS/SAVE{i}.DAT', work)) for i in (0, 1)]
    sv = [x for x in sv if x]
    return max(sv, key=lambda x: x[0]) if sv else None


def rms(path, skip=0):
    a = array('h', Path(path).read_bytes())
    a = a[skip:]
    if not a:
        return 0.0
    return (sum(x * x for x in a) / len(a)) ** 0.5


def frames(seconds):
    return int(seconds * FPS)


# ---- the tests ----
def t_boot_clock(c):
    img = c.card()
    d = c.run(img, keys(set_time(6, 59), 'w20:', f'+{frames(600)}:'), max_frames=frames(700))
    check('boot: the time editor first, then the clock', d['clock_sets'] == 1 and d['screen'] == SCR['CLOCK'], f"screen {d['screen']}")
    # 600 s of emulated time after the event (+ the frames after it): the clock counts the CPU's cycles
    t = d['tod_ms'] - (6 * 3600 + 59 * 60) * 1000
    want = (d['emu_frames'] - d['events'][len(set_time(6, 59)) - 1]['emu']) * 280896 / 16777216 * 1000
    check('clock: counts with the CPU clock (600 s)', abs(t - want) < 60, f'{t} ms vs {want:.0f} ms')
    check('clock: timer 3 turns counted (> 256 s)', t > 256000)
    sv = newest_save(img, c.work)
    check('boot: the first start saves only that the cart clock was looked for (none here)', sv and sv[1]['rtc_probed'] == 1 and sv[1]['rtc'] == 0
          and sv[2] == [], str(sv and sv[1]))
    check('boot: a new save: SuperFW digits, seconds on the lock screens (6.1)', sv and sv[1]['clock_font'] == 1 and sv[1]['seconds'] == 1
          and sv[1]['layout'] == 3, str(sv and sv[1]))


def t_rtc(c):
    """6.0: the first start looks for the cart's clock once (never on the
    SuperCard); found and set: Real-Time Clock On, the time from it at every
    start, no Set time in Settings. Never set: a message, it stays Off. The
    toggle (Settings, General) reads it when turned On. gbatime never writes
    the clock."""
    import calendar
    epoch = calendar.timegm((2026, 12, 12, 7, 15, 30, 0, 0, 0))
    env = {'RTC': str(epoch), 'TZ': 'UTC'}
    G, M = SCR['SET_GENERAL'], SCR['MESSAGE']
    img = c.card()
    d = c.run(img, keys('w20:', '+120:'), model='everdrive', extra_env=env, max_frames=frames(30))
    sv = newest_save(img, c.work)
    t = d['tod_ms'] - (7 * 3600 + 15 * 60 + 30) * 1000
    check('rtc: first start with a cart clock: found, On (saved), the time from it, no time editor', d['rtc_state'] == 1 and d['screen'] == SCR['CLOCK']
          and d['clock_sets'] == 1 and 0 <= t < 15000 and sv and sv[1]['rtc'] == 1 and sv[1]['rtc_probed'] == 1,
          f"state {d['rtc_state']}, screen {d['screen']}, {t} ms after 07:15:30, saved {sv and sv[1]}")
    d = c.run(img, keys('w20:', '+20:SELECT', 'w6:', '+20:A', '+30:'), model='everdrive', extra_env=env, max_frames=frames(30))
    check('rtc: next start: the time from the clock; Settings has no Set time (A on the first row opens General)',
          d['rtc_state'] == 1 and d['screen'] == G and d['rtc_reads'] == 1, f"state {d['rtc_state']}, screen {d['screen']}, reads {d['rtc_reads']}")
    check('rtc: General with the clock On has no Clock correction (Real-Time Clock, Time format)', d['count'] == 2, f"rows {d['count']}")
    for model in ('everdrive', 'omega', 'supercard'):
        img = c.card()
        d = c.run(img, keys(set_time(6, 59), 'w20:', '+30:'), model=model, max_frames=frames(30))
        sv = newest_save(img, c.work)
        check(f'rtc: first start without a clock ({model}): no message, the time editor, Off (saved)', d['screen'] == SCR['CLOCK'] and d['clock_sets'] == 1
              and d['rtc_reads'] == (0 if model == 'supercard' else 1) and sv and sv[1]['rtc'] == 0 and sv[1]['rtc_probed'] == 1,
              f"reads {d['rtc_reads']}, screen {d['screen']}, saved {sv and sv[1]}")
    img = c.card()
    d = c.run(img, keys(f'w{M}:', '+30:A', *set_time(8, 0), 'w20:', '+20:'), model='everdrive', extra_env=dict(env, RTC_UNSET='1'), max_frames=frames(30))
    sv = newest_save(img, c.work)
    check('rtc: first start, a clock never set: a message (set it in the flashcart), the time editor, Off', d['rtc_state'] == 3 and d['clock_sets'] == 1
          and d['screen'] == SCR['CLOCK'] and sv and sv[1]['rtc'] == 0, f"state {d['rtc_state']}, saved {sv and sv[1]}")
    for model in ('everdrive', 'omega', 'supercard'):       # On, but no clock answers (another cart): the message, then the time
        img = c.card(save=common.save_bytes(rtc=1))
        d = c.run(img, keys(f'w{M}:', '+60:A', 'w23:', '+20:A', 'w20:', '+20:SELECT', 'w6:', '+20:'), model=model, max_frames=frames(30))
        sv = newest_save(img, c.work)
        check(f'rtc: On without a clock ({model}, e.g. another cart): a message, turned Off (saved), the time editor, Set time back in Settings',
              d['rtc_state'] == 2 and d['clock_sets'] == 1 and sv and sv[1]['rtc'] == 0 and d['screen'] == SCR['SETTINGS'] and d['count'] == 5,
              f"state {d['rtc_state']}, sets {d['clock_sets']}, saved {sv and sv[1]}, screen {d['screen']}, rows {d['count']}")
    # Settings > General > Real-Time Clock: Off -> On (read at once, saved); On -> Off (Set time is back above General)
    img = c.card(save=common.save_bytes())             # (looked for before: Off)
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+10:A', f'w{G}:', '+20:A', f'w{M}:', '+30:A', f'w{G}:', '+20:'),
              model='everdrive', extra_env=env, max_frames=frames(40))
    sv = newest_save(img, c.work)
    t = d['tod_ms'] - (7 * 3600 + 15 * 60 + 30) * 1000
    check('rtc: General > Real-Time Clock On: read at once, the time from it, saved', sv and sv[1]['rtc'] == 1 and d['rtc_state'] == 1
          and 0 <= t < 30000, f"saved {sv and sv[1]}, state {d['rtc_state']}, {t} ms")
    d = c.run(img, keys('w20:', '+20:SELECT', 'w6:', '+20:A', f'w{G}:', '+20:A', '+20:B', 'w6:', '+20:'), model='everdrive', extra_env=env, max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('rtc: Real-Time Clock Off: saved; back on top, Set time is there again (General stays selected)', sv and sv[1]['rtc'] == 0
          and d['screen'] == SCR['SETTINGS'] and d['sel'] == 1 and d['count'] == 5, f"saved {sv and sv[1]}, sel {d['sel']}, rows {d['count']}")
    img = c.card()
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+10:A', f'w{G}:', '+20:A', f'w{M}:', '+30:A', f'w{G}:', '+20:'),
              model='omega', max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('rtc: turned On without a clock: a message, it stays Off', sv and sv[1]['rtc'] == 0 and d['rtc_state'] == 2 and d['screen'] == G,
          f"saved {sv and sv[1]}, state {d['rtc_state']}")
    check('rtc: gbatime never writes the cart clock', d['rtc_writes'] == 0)
    # 6.5: while On the time follows the cart's clock every 30 s, also across midnight (not a day back), Clock correction unused
    epoch = calendar.timegm((2026, 12, 12, 23, 59, 40, 0, 0, 0))
    img = c.card(save=common.save_bytes(rtc=1, correction=60))
    d = c.run(img, keys('w20:', f'+{frames(120)}:'), model='everdrive', extra_env={'RTC': str(epoch), 'TZ': 'UTC'}, max_frames=frames(130))
    want = (d['emu_frames'] * 280896 / 16777216 * 1000 - 20 * 1000) % 86400000
    check('rtc: the time follows the cart clock every 30 s (past midnight)', d['clock_follows'] >= 3 and abs(d['tod_ms'] - want) < 1500
          and d['rtc_writes'] == 0, f"follows {d['clock_follows']}, {d['tod_ms']} vs {want:.0f}")


def t_correction(c):
    img = c.card(save=common.save_bytes(correction=60))
    d = c.run(img, keys(set_time(10, 0), 'w20:', f'+{frames(864)}:'), max_frames=frames(900))
    t = d['tod_ms'] - 10 * 3600 * 1000
    raw = (d['emu_frames'] - d['events'][len(set_time(10, 0)) - 1]['emu']) * 280896 / 16777216 * 1000
    gain = t - raw
    check('clock correction +60 s a day: +0.6 s in 864 s', 540 < gain < 660, f'{gain:.0f} ms')
    # 6.1: changing it does not move the running time: the stopwatch (and a countdown, the time) go on without a jump
    # (before, the new value was applied to the whole time since start: after 10 min, +60 s a day moved them 0.4 s)
    img = c.card(save=common.save_bytes())
    k = [set_time(10, 0), 'w20:', '+20:L', 'w21:', '+20:A', f'+{frames(600)}:SELECT', 'w6:', '+20:DOWN', '+10:A', 'w32:', '+20:DOWN', '+8:DOWN',
         '+10:A', 'w7:', '+20:DOWN:200', '+10:A', '+10:B', 'w32:', '+20:B', 'w6:', '+20:B', 'w21:', '+30:B']
    d = c.run(img, keys(*k), max_frames=frames(700))
    sv = newest_save(img, c.work)
    want = (d['events'][-1]['emu'] - d['events'][len(set_time(10, 0)) + 3]['emu']) / FPS * 1000
    check('clock correction changed while the stopwatch runs: no jump', sv and sv[1]['correction'] >= 20 and abs(d['stopwatch_ms'] - want) < 60,
          f"correction {sv and sv[1]['correction']}, stopwatch {d['stopwatch_ms']} vs {want:.0f} ms")
    # with the cart's clock: the time comes from it at the start, the correction does not shift it, and a change does not either
    env = {'RTC': str(1700000000 + 7 * 3600), 'TZ': 'UTC'}
    img = c.card(save=common.save_bytes(rtc=1, correction=60))
    d = c.run(img, keys('w20:', f'+{frames(120)}:'), model='everdrive', extra_env=env, max_frames=frames(130))
    want = ((1700000000 + 7 * 3600) % 86400) * 1000 + d['emu_frames'] * 280896 / 16777216 * 1000
    check('real-time clock with correction +60: the time from the cart clock (no shift)', abs(d['tod_ms'] - want) < 1500, f"{d['tod_ms']} vs {want:.0f}")


def ring_run(c, img, sound_log=None, model='supercard', after='+600:A', extra=()):
    return c.run(img, keys(set_time(6, 59), 'w20:', 'w25:', *extra, after, 'w20:'), model=model, max_frames=frames(200), sound_log=sound_log)


def t_alarm_default(c):
    img = c.card(save=common.save_bytes(alarms=[(7 * 60, 1, '')]))
    log = c.work / 'snd-default.raw'
    d = ring_run(c, img, log)
    check('alarm (default sound): rang and stopped with A', d['alarms_fired'] == 1 and d['stops'] == 1, f"fired {d['alarms_fired']} stops {d['stops']}")
    check('alarm: within the minute', d['events'][2]['emu'] - d['events'][1]['emu'] < frames(61))
    check('alarm: the default sound is the built-in Motivation music', d['ring_default'] == 0 and d['snd_errors'] == 0 and d['song_frames'] > 0
          and d['snd_kind'] in (0, 2), f"default {d['ring_default']} frames {d['song_frames']} kind {d['snd_kind']}")
    check('alarm: sound heard (loud: 9-bit samples, rms of 256)', rms(log) > 25, f'rms {rms(log):.0f}')
    check('alarm: no gap in the sound', d['underruns'] == 0 and d['fifo_starved_playing'] == 0, f"underruns {d['underruns']}")


def t_alarm_file(c, m, kind, model='supercard'):
    name = m[kind].name
    img = c.card(gbatime=[m[kind]], save=common.save_bytes(alarms=[(7 * 60, 1, name)]))
    log = c.work / f'snd-{kind}-{model}.raw'
    d = ring_run(c, img, log, model=model)
    want = 2 if kind == 'mp3' else 3
    check(f'alarm ({kind}, {model}): plays the file', d['alarms_fired'] == 1 and d['snd_kind'] in (0, want) and d['ring_default'] == 0
          and d['song_frames'] > 0, f"kind {d['snd_kind']} default {d['ring_default']} frames {d['song_frames']}")
    check(f'alarm ({kind}, {model}): no decoder error, no gap', d['song_errors'] == 0 and d['underruns'] == 0 and d['snd_errors'] == 0,
          f"errors {d['song_errors']} underruns {d['underruns']} snd_errors {d['snd_errors']}")
    check(f'alarm ({kind}, {model}): loops (3 s file, 10 s ringing)', d['ring_loops'] >= 2, f"loops {d['ring_loops']}")
    check(f'alarm ({kind}, {model}): sound heard', rms(log) > 25, f'rms {rms(log):.0f}')


def t_alarm_hard(c, model):
    """A 320 kbps / 44.1 kHz stereo MP3 (the decoder's hardest kind) for 20 s."""
    hard = c.work / 'Loud Song 320.mp3'
    if not hard.exists():
        ffmpeg('-f', 'lavfi', '-i', 'anoisesrc=d=30:c=pink:r=44100:a=0.4', '-ac', '2', '-c:a', 'libmp3lame', '-b:a', '320k', str(hard))
    img = c.card(gbatime=[hard], save=common.save_bytes(alarms=[(7 * 60, 1, hard.name)]))
    d = ring_run(c, img, model=model, after=f'+{frames(20)}:A')
    busy = 100 * d['song_cycles'] / (d['song_frames'] * 1152 / 44100 * 16777216) if d['song_frames'] else 0
    check(f'alarm 320 kbps MP3 ({model}): 20 s without a gap, stopped with A', d['stops'] == 1 and d['underruns'] == 0 and d['song_errors'] == 0,
          f"underruns {d['underruns']} errors {d['song_errors']} decoder {busy:.0f} % of the CPU")


def t_alarm_music(c, name, model):
    """The built-in music (MP3 in the ROM) for 30 s: the better band mode, no gap."""
    img = c.card(save=common.save_bytes(alarms=[(7 * 60, 1, name)]))
    log = c.work / f'snd-{name[1:] or "default"}-{model}.raw'
    d = ring_run(c, img, log, model=model, after=f'+{frames(30)}:A')
    busy = 100 * d['song_cycles'] / (d['song_frames'] * 1152 / 44100 * 16777216) if d['song_frames'] else 0
    check(f'built-in music {name} ({model}): plays from the ROM, 30 s without a gap', d['stops'] == 1 and d['ring_default'] == 0 and d['song_frames'] > 1000
          and d['underruns'] == 0 and d['song_errors'] == 0 and d['snd_errors'] == 0 and d['song_mp3_mode'] == 1,
          f"frames {d['song_frames']} underruns {d['underruns']} errors {d['song_errors']} mode {d['song_mp3_mode']} decoder {busy:.0f} % of the CPU")
    check(f'built-in music {name} ({model}): heard', rms(log) > 25, f'rms {rms(log):.0f}')


def t_alarm_missing(c):
    img = c.card(save=common.save_bytes(alarms=[(7 * 60, 1, 'Gone.mp3')]))
    d = ring_run(c, img)
    check('alarm with a missing file: Motivation (the default) instead', d['alarms_fired'] == 1 and d['ring_default'] == 1 and d['snd_errors'] == 1
          and d['song_frames'] > 0, f"default {d['ring_default']} errors {d['snd_errors']} frames {d['song_frames']}")


def t_snooze_missed(c):
    img = c.card(save=common.save_bytes(snooze=0, alarms=[(7 * 60, 1, '')]))
    d = c.run(img, keys(set_time(6, 59), 'w20:', 'w25:', '+60:B', 'w20:', 'w25:', f'+{frames(301)}:', 'w29:', '+30:A', 'w20:', '+30:'),
              max_frames=frames(800))
    t1, t2 = d['events'][-8]['emu'], d['events'][-6]['emu']      # (B pressed, the second ring)
    check('snooze (2 min): rings again', d['snoozes'] == 1 and d['alarms_fired'] == 2, f"snoozes {d['snoozes']} fired {d['alarms_fired']}")
    check('snooze: 2 minutes later', abs((t2 - t1) / FPS - 120) < 2, f'{(t2 - t1) / FPS:.1f} s')
    # (6.3: a save from 6.1 / 6.2 had 5 / 9 / 10 min: 9 min becomes 10 min, 5 min stays)
    for old, new in ((0, 1), (1, 2), (2, 2)):
        img2 = c.card(save=common.save_bytes(snooze=old, layout=2, alarms=[(9 * 60, 1, '')]))
        c.run(img2, keys(set_time(8, 0), 'w20:', '+20:DOWN', '+10:A', '+30:'), max_frames=frames(20))
        sv = newest_save(img2, c.work)
        check(f'snooze: an older save\'s {(5, 9, 10)[old]} min becomes {(2, 5, 10)[new]} min', sv and sv[1]['snooze'] == new and sv[1]['layout'] == 3, str(sv and sv[1]))
    check('unanswered: stops after 5 min, "Missed alarm" shown', d['missed'] == 1 and d['stops'] == 0, f"missed {d['missed']}")
    check('missed: A closes it', d['screen'] == SCR['CLOCK'])


def t_countdown(c):
    img = c.card(save=common.save_bytes(count=(0, 0, 5)))
    # R: countdown, A: start, B held 1 s: back to the clock; it rings there; A stops it
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:R', 'w22:', '+20:A', '+10:B:70', 'w20:', 'w25:', '+60:A', 'w20:', '+20:'),
              max_frames=frames(60))
    t = (d['events'][-4]['emu'] - d['events'][-7]['emu']) / FPS
    check('countdown 5 s: rings on the clock (ran in the background)', d['countdown_ends'] == 1 and d['stops'] == 1, f'after {t:.2f} s')
    check('countdown: on time', abs(t - 5) < 0.1, f'{t:.3f} s')
    # pause and go on, and while locked
    img = c.card(save=common.save_bytes(count=(0, 0, 3)))
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:R', 'w22:', '+20:A', '+30:A', '+120:', '+8:A', '+5:L+R:4', 'w24:', 'w25:', '+60:A', 'w24:', '+30:'),
              max_frames=frames(60))
    check('countdown: pause, go on, rings while locked, back to the lock', d['countdown_ends'] == 1 and d['screen'] == SCR['LOCK'], f"screen {d['screen']}")


def t_stopwatch(c):
    img = c.card()
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L', 'w21:', '+20:A', f'+{frames(10)}:B', '+30:'), max_frames=frames(30))
    ms = d['stopwatch_ms']
    want = (d['events'][-2]['emu'] - d['events'][-3]['emu']) / FPS * 1000
    check('stopwatch: 10 s (B stops)', abs(ms - want) < 40, f'{ms} ms vs {want:.0f}')
    # 6.1: A while running takes a lap time (it goes on); four laps: the fourth replaces the first; B stops, B again resets
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L', 'w21:', '+20:A', '+60:A', '+60:A', '+60:A', '+60:A', '+30:'), max_frames=frames(30))
    want = (d['events'][-2]['emu'] - d['events'][-6]['emu']) / FPS * 1000
    check('stopwatch: A takes lap times while it runs on', d['file_index'] == 4 and abs(d['bookmark_frame'] - want) < 40 and d['stopwatch_ms'] > want,
          f"laps {d['file_index']} last {d['bookmark_frame']} vs {want:.0f}, running {d['stopwatch_ms']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L', 'w21:', '+20:A', '+60:A', '+60:B', '+60:', ), max_frames=frames(30))
    s1 = d['stopwatch_ms']
    check('stopwatch: B stops it (the lap stays)', s1 > 0 and d['file_index'] == 1, f"{s1} ms laps {d['file_index']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L', 'w21:', '+20:A', '+60:A', '+60:B', '+20:B', '+20:'), max_frames=frames(30))
    check('stopwatch: B again resets it and the laps', d['stopwatch_ms'] == 0 and d['file_index'] == 0)
    # 6.1: SELECT opens Settings in the stopwatch and the countdown too
    for v, key in (('stopwatch', 'L'), ('countdown', 'R')):
        d = c.run(img, keys(set_time(8, 0), 'w20:', f'+20:{key}', '+20:SELECT', 'w6:', '+20:'), max_frames=frames(30))
        check(f'SELECT opens Settings from the {v}', d['screen'] == SCR['SETTINGS'], f"screen {d['screen']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L', 'w21:', '+20:L', 'w22:', '+20:L', 'w20:', '+20:R', 'w22:', '+20:B:70', 'w20:', '+20:'),
              max_frames=frames(30))
    check('L / R switch the views, B held 1 s goes to the clock', d['screen'] == SCR['CLOCK'] and d['events_fired'] == len(d['events']))


def t_lock(c):
    img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')]))
    d = c.run(img, keys(set_time(8, 59), 'w20:', '+20:L+R:4', 'w24:', '+30:A', '+30:SELECT', '+30:START', '+30:B:80', '+30:L', '+30:R', '+30:'),
              max_frames=frames(30))
    check('lock: L + R; other keys (and START tapped) do nothing', d['screen'] == SCR['LOCK'] and d['locked'] == 1, f"screen {d['screen']}")
    d = c.run(img, keys(set_time(8, 59), 'w20:', '+20:L+R:4', 'w24:', 'w25:', '+60:A', 'w24:', '+30:START:70', 'w20:', '+30:'), max_frames=frames(120))
    check('lock: an alarm rings and stops; back to the lock; START held 1 s unlocks', d['alarms_fired'] == 1 and d['screen'] == SCR['CLOCK']
          and d['locked'] == 0, f"screen {d['screen']}")
    # 40.0: L + R locks in Settings and its pages too; unlocking goes back there
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+20:L+R:4', 'w24:', '+30:START:70', 'w6:', '+30:'),
              max_frames=frames(40))
    check('lock: L + R in Settings locks; START held unlocks back to Settings', d['screen'] == SCR['SETTINGS'] and d['locked'] == 0
          and d['sel'] == 1, f"screen {d['screen']} sel {d['sel']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+20:A', 'w32:', '+30:L+R:4', 'w24:', '+30:'), max_frames=frames(30))
    check('lock: L + R in a Settings page locks', d['screen'] == SCR['LOCK'] and d['locked'] == 1, f"screen {d['screen']}")


LOCK_STYLES = ['Clock light', 'Clock dark', 'Analog clock light', 'Analog clock dark', 'Big clock light', 'Big clock dark', 'Black']


def t_lock_styles(c):
    # a new save: Clock light; Settings: Lock screen -> Analog clock dark (4th of the list), saved; L + R then shows it
    img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')]))
    k = [set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+8:DOWN', '+10:A', 'w34:', '+20:DOWN', '+10:A', 'w7:', '+20:DOWN', '+8:DOWN', '+8:DOWN',
         '+10:A', '+10:B', 'w34:', '+20:B', 'w6:', '+20:B', 'w20:', '+30:L+R:4', 'w24:', '+30:']
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L+R:4', 'w24:', '+30:'), max_frames=frames(20))
    check('lock screen: Clock light by default', d['lock_screen'] == 0 and d['screen'] == SCR['LOCK'], f"style {d['lock_screen']}")
    d = c.run(img, keys(*k), max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('Settings: Lock screen -> Analog clock dark, saved, used by L + R', sv and sv[1]['lock_style'] == 3 and d['lock_screen'] == 3 and d['screen'] == SCR['LOCK'],
          f"saved {sv and sv[1]} shown {d['lock_screen']}")
    # (a save from before 6.0 with Drifting / Info panel / Night / Sunrise, and one from 6.0 with Night / Sunrise: Clock light)
    for old, new, lay in ((2, 2, 0), (5, 0, 1), (6, 0, 1), (4, 4, 1), (5, 0, 0), (6, 0, 0), (7, 0, 0), (8, 0, 0)):
        img = c.card(save=common.save_bytes(lock_style=old, layout=lay, alarms=[(9 * 60, 1, '*wake')]))
        d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:L+R:4', 'w24:', '+30:'), max_frames=frames(20))
        check(f'lock screen: an older save\'s ({"before 6.0" if lay == 0 else "6.0"}) style {old} shows style {new}', d['lock_screen'] == new, f"style {d['lock_screen']}")
    c.run(img, keys(set_time(8, 0), 'w20:', '+20:DOWN', '+10:A', '+30:'), max_frames=frames(20))     # (A: the alarm off, saved)
    sv = newest_save(img, c.work)
    check('older save: the alarm with *wake (Motivation) becomes the default sound', sv and sv[2] == [(9 * 60, 0, '')] and sv[1]['layout'] == 3
          and sv[1]['clock_font'] == 1, str(sv and sv[1:]))
    # every design: locked over minute changes (8:58 -> 9:00, Sunrise lights up),
    # with the countdown running; an alarm rings, A, back to the lock; START held 1 s unlocks
    for i, name in enumerate(LOCK_STYLES):
        img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')], lock_style=i))
        k = [set_time(8, 58), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+20:L+R:4', 'w24:', 'w25:', '+60:A', 'w24:', '+120:START:70', 'w20:', '+30:']
        d = c.run(img, keys(*k), max_frames=frames(200))
        check(f'lock screen {name}: shown for 2 min, the alarm rings over it, back, unlocked', d['lock_screen'] == i and d['alarms_fired'] == 1
              and d['stops'] == 1 and d['screen'] == SCR['CLOCK'] and d['locked'] == 0 and d['events_fired'] == len(d['events']),
              f"style {d['lock_screen']} fired {d['alarms_fired']} screen {d['screen']} events {d['events_fired']}/{len(d['events'])}")


def t_lock_black(c):
    """6.4: Black: the lock screen is all black; any key shows the time for 5 s, then black again."""
    from PIL import Image
    img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')], lock_style=6))
    d = c.work / 'shots-black'
    for f in d.glob('*.ppm') if d.exists() else []:
        f.unlink()
    c.run(img, keys(set_time(8, 0), 'w20:', '+20:L+R:4', 'w24:', '+60:SHOT', '+20:A', '+30:SHOT', '+420:SHOT', '+20:'), max_frames=frames(40), shots=d)
    shot = sorted(d.glob('ui-*.ppm'))
    lit = [sum(1 for p in Image.open(f).convert('RGB').getdata() if p != (0, 0, 0)) for f in shot]
    check('lock screen Black: all black; a key shows the time; black again after 5 s', len(lit) == 3 and lit[0] == 0 and lit[1] > 300 and lit[2] == 0, str(lit))


def t_night(c):
    """6.8: unlocked with SELECT held: night mode (saved, also after a restart);
    with START held: day again. The lock screen keeps its own colours."""
    from PIL import Image
    img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')]))
    def mean(f):
        px = list(Image.open(f).convert('L').getdata())
        return sum(px) / len(px)
    for nm, k in (('night', [set_time(8, 0), 'w20:', '+20:L+R:4', 'w24:', '+30:SHOT', '+30:SELECT:70', 'w20:', '+30:SHOT', '+20:']),
                  ('day', [set_time(8, 0), 'w20:', '+30:SHOT', '+20:L+R:4', 'w24:', '+30:SHOT', '+30:START:70', 'w20:', '+30:SHOT', '+20:'])):
        d = c.work / f'shots-{nm}'
        for f in d.glob('*.ppm') if d.exists() else []:
            f.unlink()
        r = c.run(img, keys(*k), max_frames=frames(60), shots=d)
        sv = newest_save(img, c.work)
        lum = [round(mean(f)) for f in sorted(d.glob('ui-*.ppm'))]
        if nm == 'night':
            check('night: SELECT held 1 s unlocks into night mode (saved); the lock screen stays light, the clock dark',
                  r['night'] == 1 and r['locked'] == 0 and sv and sv[1]['night'] == 1 and len(lum) == 2 and lum[0] > 150 and lum[1] < 80, f"night {r['night']} lum {lum} {sv and sv[1]}")
        else:
            check('night: after a restart still night; START held unlocks into day mode (saved)',
                  r['night'] == 0 and sv and sv[1]['night'] == 0 and len(lum) == 3 and lum[0] < 80 and lum[1] > 150 and lum[2] > 150, f"night {r['night']} lum {lum}")


def burst_pictures(d):
    """The pictures of a burst (every refresh), in order: [(picture, refreshes shown)]."""
    out = []
    for f in sorted(d.glob('burst-*.ppm')):
        b = f.read_bytes()
        if out and out[-1][0] == b:
            out[-1][1] += 1
        else:
            out.append([b, 1])
    return out


def t_no_flicker(c):
    """Mode 4, two pages: every refresh shows a whole picture. Over 2.2 s of
    refreshes (the time, a countdown, the blinking bar redraw meanwhile) no
    picture is shown for only one refresh (a half-drawn one would be; the
    Mode 3 build of 4.2 shows 4 to 10 of them)."""
    BURST = 130
    cases = [('the clock', [set_time(6, 59), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+30:SHOT', f'+{BURST + 10}:'], 1),
             ('locked (Clock light)', [set_time(6, 59), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+20:L+R:4', 'w24:', '+30:SHOT',
                                       f'+{BURST + 10}:'], 1),
             ('locked (Big clock)', [set_time(6, 59), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+20:L+R:4', 'w24:', '+30:SHOT',
                                      f'+{BURST + 10}:'], 4),
             ('ringing', [set_time(6, 59), 'w20:', 'w25:', '+30:SHOT', f'+{BURST + 10}:', '+5:A'], 1)]
    for name, k, style in cases:
        img = c.card(save=common.save_bytes(alarms=[(7 * 60, 1, '')], count=(0, 10, 0), lock_style=style))
        d = c.work / f'burst-{name.split()[0]}-{style}'
        if d.exists():
            for f in d.glob('*.ppm'):
                f.unlink()
        c.run(img, keys(*k), max_frames=frames(150), shots=d, burst=BURST)
        pics = burst_pictures(d)
        inner = pics[1:-1]                                # (the first and last may be cut by the burst)
        short = [n for _, n in inner if n < 2]
        total = sum(n for _, n in pics)
        check(f'no flicker: {name} ({total} refreshes, {len(pics)} pictures)', total == BURST and len(pics) >= 2 and not short,
              f'pictures shown one refresh only: {len(short)} of {len(inner)}')


def t_volume(c, m):
    # Settings > Alarms > Volume boost (2nd row): +6 dB at first; Right: +9, A: Off, Left: +9, Left: +6, A: +9
    img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')]))
    k = [set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+10:A', 'w33:', '+20:DOWN', '+10:RIGHT', '+20:']
    c.run(img, keys(*k), max_frames=frames(30))
    sv = newest_save(img, c.work)
    check('Volume boost: Right on the row: +9 dB, saved', sv and sv[1]['boost'] == 4, str(sv and sv[1]))
    k = [set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+10:A', 'w33:', '+20:DOWN', '+10:A', '+20:']
    c.run(img, keys(*k), max_frames=frames(30))
    sv = newest_save(img, c.work)
    check('Volume boost: A after +9 dB: Off', sv and sv[1]['boost'] == 1, str(sv and sv[1]))
    k = [set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+10:A', 'w33:', '+20:DOWN', '+10:LEFT', '+10:LEFT', '+20:']
    c.run(img, keys(*k), max_frames=frames(30))
    sv = newest_save(img, c.work)
    check('Volume boost: Left twice from Off: +6 dB', sv and sv[1]['boost'] == 3, str(sv and sv[1]))
    # louder with each step: the built-in alarm, an MP3, the built-in music
    for what, snd, files in (('default sound (Motivation)', '', []), ('MP3 file', m['mp3'].name, [m['mp3']]), ('built-in music', '*morning', [])):
        r = []
        for b in (1, 2, 3, 4):
            img = c.card(gbatime=files, save=common.save_bytes(alarms=[(7 * 60, 1, snd)], boost=b))
            log = c.work / f'vol-{b}.raw'
            d = ring_run(c, img, log)
            r.append(rms(log))
        ok = r[0] < r[1] < r[2] < r[3] and 1.25 < r[1] / r[0] < 1.6 and r[3] / r[0] > 1.8
        check(f'Volume boost: {what} louder with each step (rms Off / +3 / +6 / +9)', ok and d['underruns'] == 0, ' / '.join(f'{x:.0f}' for x in r))


def t_pick_listen(c):
    # an alarm's Sound: A on the sound already chosen plays it, A again stops it; A on another chooses it
    img = c.card(save=common.save_bytes(alarms=[(9 * 60, 1, '')]))
    k = [set_time(8, 0), 'w20:', '+20:DOWN', '+10:A:70', 'w26:', '+20:DOWN', '+8:DOWN', '+10:A', 'w27:', '+20:A', '+60:']
    d = c.run(img, keys(*k), max_frames=frames(30))
    check('sound list: A on the chosen sound (Motivation) plays it (the list stays)', d['screen'] == SCR['SOUND'] and d['snd_kind'] == 2,
          f"screen {d['screen']} playing {d['snd_kind']}")
    k = k[:-1] + ['+60:A', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(30))
    check('sound list: A again stops it', d['screen'] == SCR['SOUND'] and d['snd_kind'] == 0, f"screen {d['screen']} playing {d['snd_kind']}")
    k = k[:-1] + ['+20:DOWN', '+10:A', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    check('sound list: A on another sound chooses it, the list stays, nothing plays', d['screen'] == SCR['SOUND'] and d['snd_kind'] == 0,
          f"screen {d['screen']} playing {d['snd_kind']}")
    k = k[:-1] + ['+20:A', '+60:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    check('sound list: A again on the newly chosen sound plays it', d['screen'] == SCR['SOUND'] and d['snd_kind'] == 2,
          f"screen {d['screen']} playing {d['snd_kind']}")
    k = k[:-1] + ['+20:B', 'w26:', '+20:B', 'w20:', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('sound list: B goes back (the sound stops), the choice saved', d['snd_kind'] == 0 and sv and sv[2] == [(9 * 60, 1, '*morning')],
          str(sv and sv[2]))


def t_long_names(c, m):
    """The clock's alarm rows: a long sound name stops before the switch
    (x 200), cut with "...": nothing but the row's colour from x 193 to 199."""
    long = c.work / 'A very long name for an alarm sound.mp3'
    long.write_bytes(m['mp3'].read_bytes())
    img = c.card(gbatime=[long], save=common.save_bytes(alarms=[(6 * 60, 1, ''), (7 * 60, 0, long.name), (8 * 60, 1, '*morning')]))
    d = c.work / 'shots-long'
    for f in d.glob('*.ppm') if d.exists() else []:
        f.unlink()
    c.run(img, keys(set_time(5, 0), 'w20:', '+40:SHOT', '+20:'), max_frames=frames(30), shots=d)
    from PIL import Image
    shot = sorted(d.glob('ui-*.ppm'))
    im = Image.open(shot[-1]).convert('RGB') if shot else None
    bad = []
    if im:
        for row in range(3):
            y0 = 80 + (row + 1) * 16                       # (row 0: + New alarm; 16 px a row)
            bg = im.getpixel((196, y0 + 1))
            for y in range(y0, y0 + 16):
                if any(im.getpixel((x, y)) != bg for x in range(193, 200)):
                    bad.append(row)
                    break
    check('clock: long sound names (a long file) end before the on / off switch', im is not None and not bad,
          f'rows with text at the switch: {bad}')


def t_info_size(c):
    """Settings > Display > Timer text size (3rd row) -> Big, saved; the countdown line on
    the clock in each size: taller text from Small to Medium to Big, all in the
    16 px header (nothing drawn on rows 16-19)."""
    img = c.card(save=common.save_bytes())
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+8:DOWN', '+10:A', 'w34:', '+20:DOWN', '+8:DOWN', '+8:DOWN',
                        '+10:A', 'w7:', '+20:DOWN', '+8:DOWN', '+10:A', '+10:B', 'w34:', '+20:B', 'w6:', '+20:B', 'w20:', '+20:'), max_frames=frames(30))
    sv = newest_save(img, c.work)
    got = sv[1]['info_size'] if sv else None
    check('settings: Timer text size Big, saved', got == 2, f'saved {got}')
    from PIL import Image
    heights = []
    for size in range(3):
        d = c.work / f'shots-info{size}'
        for f in d.glob('*.ppm') if d.exists() else []:
            f.unlink()
        im2 = c.card(save=common.save_bytes(info_size=size))
        c.run(im2, keys(set_time(8, 0), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+30:SHOT', '+20:'), max_frames=frames(30), shots=d)
        shot = sorted(d.glob('ui-*.ppm'))
        if not shot:
            heights.append(None)
            continue
        im = Image.open(shot[-1]).convert('RGB')
        bg = im.getpixel((0, 0))
        xs = range(150, 240) if size == 0 else range(240)        # (Small: the right part; the title is beside it)
        rows = [y for y in range(0, 20) if 0 < sum(im.getpixel((x, y)) != bg for x in xs) < 80]   # (not the header's line)
        heights.append((min(rows), max(rows)) if rows else None)
    ok = all(heights) and all(h[1] <= 15 for h in heights) and \
        heights[0][1] - heights[0][0] < heights[1][1] - heights[1][0] < heights[2][1] - heights[2][0]
    check('clock: countdown line Small < Medium < Big, inside the header', ok, f'text rows {heights}')
    lk = []
    for size in range(3):                         # locked (Clock light): the countdown line under the next alarm
        d = c.work / f'shots-lockinfo{size}'
        for f in d.glob('*.ppm') if d.exists() else []:
            f.unlink()
        im2 = c.card(save=common.save_bytes(info_size=size))
        c.run(im2, keys(set_time(8, 0), 'w20:', '+20:R', 'w22:', '+10:A', '+30:L', 'w20:', '+20:L+R:4', 'w24:', '+60:SHOT', '+20:'),
              max_frames=frames(30), shots=d)
        shot = sorted(d.glob('ui-*.ppm'))
        if not shot:
            lk.append(None)
            continue
        im = Image.open(shot[-1]).convert('RGB')
        bg = im.getpixel((0, 0))
        rows = [y for y in range(104, 136) if any(im.getpixel((x, y)) != bg for x in range(240))]
        lk.append((min(rows), max(rows)) if rows else None)
    ok = all(lk) and lk[0][1] - lk[0][0] < lk[1][1] - lk[1][0] < lk[2][1] - lk[2][0]
    check('lock screen: countdown line Small < Medium < Big', ok, f'text rows {lk}')


def to_import(files):
    """Settings > Alarms > Countdown sound > the last row "Import sounds..." (after the
    2 built-in sounds and `files` imported ones) > A: the card browser."""
    return ['+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+10:A', 'w33:', '+20:DOWN', '+8:DOWN', '+10:A', 'w27:'] + ['+8:DOWN'] * (files + 2) + ['+10:A', 'w13:']


BACK_FROM_IMPORT = ['+20:B', 'w27:', '+20:B', 'w33:', '+20:B', 'w6:', '+20:B', 'w20:']


def t_import(c, m, model='supercard'):
    img = c.card(root=[m['mp3']], folders={'/Music/Alarms': [m['mp3']]})
    # START: the browser at the root (the folders gbatime (made at the first start) and Music, then the file); A on the file imports it
    d = c.run(img, keys(set_time(8, 0), 'w20:', *to_import(0), '+20:DOWN', '+10:DOWN', '+10:A', 'w10:', '+30:A', 'w13:', *BACK_FROM_IMPORT, '+20:'),
              model=model, max_frames=frames(40))
    got = common.card_read(img, '/gbatime/' + m['mp3'].name, c.work)
    check(f'import ({model}): copied into /gbatime, the same bytes', d['imports_ok'] == 1 and got == m['mp3'].read_bytes(),
          f"ok {d['imports_ok']} failed {d['imports_failed']} bytes {len(got or b'')}")
    # again (the root now lists gbatime, Music, the file): "It is in gbatime already" -> Replace it
    d = c.run(img, keys(set_time(8, 0), 'w20:', *to_import(1), '+20:DOWN', '+10:DOWN', '+10:A', 'w7:', '+20:UP', '+10:A', 'w10:', '+30:A', 'w13:', '+20:B', '+20:'),
              model=model, max_frames=frames(40))
    check(f'import ({model}): a second time asks, Replace copies again', d['imports_ok'] == 1, f"ok {d['imports_ok']}")
    if model != 'supercard':
        return
    # from a folder (A on "Music", A on "Alarms", A on the file)
    d = c.run(img, keys(set_time(8, 0), 'w20:', *to_import(1), '+20:DOWN', '+10:A', '+20:A', '+20:A', 'w7:', '+20:UP', '+10:A', 'w10:', '+30:A', '+20:'),
              max_frames=frames(40))
    check('import: from a folder', d['imports_ok'] == 1)


def t_no_black_start(c):
    """6.2: no black frame while starting (blanked = white until the first page)."""
    from PIL import Image
    d = c.work / 'blackstart'
    d.mkdir(exist_ok=True)
    for f in d.glob('*'):
        f.unlink()
    c.run(c.card(save=common.save_bytes()), '+1:SHOT;+120:', max_frames=frames(10), shots=d, burst=110)
    dark = []
    for f in sorted(d.glob('burst-*.ppm')):
        px = Image.open(f).convert('L').getdata()
        if sum(1 for v in px if v < 40) > len(px) // 2:
            dark.append(f.name)
    check('start: no black frame (first 110 frames)', not dark and any(d.glob('burst-*.ppm')), f'dark: {dark[:5]} ({len(dark)})')


def t_v61(c, m):
    """6.1: the sound list (2 built-ins, the imported files, "Import sounds..."); START
    on an alarm opens its page; Settings > Display > Display seconds Off, saved."""
    img = c.card(gbatime=[m['mp3']], save=common.save_bytes(alarms=[(9 * 60, 1, '')]))
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+10:A', 'w33:', '+20:DOWN', '+8:DOWN', '+10:A', 'w27:', '+20:'),
              max_frames=frames(30))
    check('sound list: Motivation, Morning, 1 file, Import sounds... (4 rows)', d['screen'] == SCR['SOUND'] and d['count'] == 4, f"screen {d['screen']} rows {d['count']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:START', 'w23:', '+20:B', 'w20:', '+20:DOWN', '+10:START', 'w26:', '+20:'), max_frames=frames(30))
    check('START on New alarm: the time editor; START on an alarm: its page', d['screen'] == SCR['ALARM'], f"screen {d['screen']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+8:DOWN', '+10:A', 'w34:', '+20:DOWN', '+8:DOWN', '+10:A', '+20:B', 'w6:', '+20:B', 'w20:', '+20:'),
              max_frames=frames(30))
    sv = newest_save(img, c.work)
    check('Display seconds: Off, saved', sv and sv[1]['seconds'] == 0, f"saved {sv and sv[1]['seconds']}")


def t_alarm_edit(c, m):
    img = c.card(gbatime=[m['mp3']])
    # a new alarm at 8:05 (New alarm: A, the editor starts at the time now), A; then hold A on it: its page
    k = [set_time(8, 0), 'w20:', '+20:A', 'w23:', '+20:RIGHT', '+8:UP', '+8:UP', '+8:UP', '+8:UP', '+8:UP', '+8:A', 'w20:', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('new alarm: saved (8:05, on, the default sound)', sv and sv[2] == [(8 * 60 + 5, 1, '')], str(sv and sv[2]))
    check('new alarm: selected in the list', d['sel'] == 1 and d['alarm_count'] == 1)
    # its page: Sound -> the file (rows: Motivation, Morning, Wake Up.mp3) ; Alarm: Off ; back
    k = [set_time(8, 0), 'w20:', '+20:DOWN', '+10:A:70', 'w26:', '+20:DOWN', '+10:A', '+10:DOWN', '+10:A', 'w27:', '+20:DOWN', '+8:DOWN', '+10:A', '+20:B', 'w26:',
         '+20:B', 'w20:', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('alarm page: off and the MP3 picked, saved', sv and sv[2] == [(8 * 60 + 5, 0, m['mp3'].name)], str(sv and sv[2]))
    # A on it: on again (a tap); then delete it
    k = [set_time(8, 0), 'w20:', '+20:DOWN', '+10:A', '+30:', '+10:A:70', 'w26:', '+20:DOWN', '+8:DOWN', '+8:DOWN', '+10:A', 'w7:', '+20:UP',
         '+10:A', 'w20:', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    newest = newest_save(img, c.work)
    check('A on an alarm: on / off; Delete alarm removes it', newest[2] == [] and d['alarm_count'] == 0 and d['saves_ok'] == 2,
          f'{newest[2]} saves {d["saves_ok"]}')
    # ten at most
    img = c.card(save=common.save_bytes(alarms=[(i * 60, 0, '') for i in range(10)]))
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:A', '+60:'), max_frames=frames(20))
    check('ten alarms at most ("New alarm" does nothing)', d['screen'] == SCR['CLOCK'] and d['alarm_count'] == 10)


def t_listnav(c):
    """gbavocab-style lists: a fresh press past either end wraps, holding stops there, 24 + 8 frame repeat."""
    img = c.card(save=common.save_bytes(alarms=[(7 * 60, 1, ''), (8 * 60, 0, ''), (9 * 60, 0, '')]))
    base = [set_time(8, 0), 'w20:']
    for k, good, what in [(['+20:SELECT', 'w6:', '+20:UP', '+20:'], lambda d: d['sel'] == d['count'] - 1, 'Settings: Up on the first row wraps to the last'),
                          (['+20:SELECT', 'w6:', '+20:UP', '+20:DOWN', '+20:'], lambda d: d['sel'] == 0, 'Settings: Down on the last row wraps to the first'),
                          (['+20:SELECT', 'w6:', '+20:DOWN:240', '+20:'], lambda d: d['sel'] == d['count'] - 1, 'Settings: holding Down stops on the last row'),
                          (['+20:SELECT', 'w6:', '+20:DOWN:40', '+2:'], lambda d: d['sel'] == 3, 'Settings: held Down, 24 frames then a row every 8'),
                          (['+20:UP', '+20:'], lambda d: d['screen'] == SCR['CLOCK'] and d['sel'] == 3, 'alarm list: Up on New alarm wraps to the last alarm'),
                          (['+20:UP', '+20:DOWN', '+20:'], lambda d: d['sel'] == 0, 'alarm list: Down on the last alarm wraps to New alarm'),
                          (['+20:DOWN:240', '+20:'], lambda d: d['sel'] == 3, 'alarm list: holding Down stops on the last alarm')]:
        d = c.run(img, keys(*(base + k)), max_frames=frames(30))
        check(what, good(d), f"screen {d['screen']} sel {d['sel']} count {d['count']}")
    d = c.run(img, keys(*(base + ['+20:SELECT+DOWN:70', '+10:'])), max_frames=frames(30))
    check('Settings opened with Down still held: the cursor stays', d['screen'] == SCR['SETTINGS'] and d['sel'] == 0, f"screen {d['screen']} sel {d['sel']}")
    # a tap of one refresh while the screen is being drawn still counts (L / R act when let go)
    lost = []
    for k in range(1, 9):
        d = c.run(img, keys(*(base + ['+20:L', f'+{k + 2}:L:1', '+40:'])), max_frames=frames(30))
        if d['screen'] != SCR['COUNTDOWN']:
            lost.append(k)
    check('a very quick L right after another: none lost', not lost, f'lost at {lost}')


def t_pick_stays(c):
    """27.x: a setting's choice list stays open after A (the tick moves), B goes back (as in gbareader)."""
    img = c.card(save=common.save_bytes())
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+10:A', 'w32:', '+20:DOWN', '+10:A', 'w7:', '+20:DOWN', '+10:A', '+40:'),
              max_frames=frames(30))
    check('choice list: A ticks the option, the list stays open', d['screen'] == 7, f"screen {d['screen']}")
    d = c.run(img, keys(set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+10:A', 'w32:', '+20:DOWN', '+10:A', 'w7:', '+20:DOWN', '+10:A', '+20:B',
                        'w32:', '+20:B', 'w6:', '+20:B', 'w20:', '+30:'), max_frames=frames(30))
    sv = newest_save(img, c.work)
    check('choice list: B goes back, the new choice saved', d['screen'] == SCR['CLOCK'] and sv and sv[1]['time_format'] == 1, str(sv and sv[1]))


def t_settings(c):
    img = c.card(save=common.save_bytes(alarms=[(7 * 60, 1, '')]))
    # SELECT: Settings (Set time, General, Alarms, Display, Credits); General > Time format -> 6:56 pm; Alarms > Snooze -> 2 min; back
    k = [set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+10:A', 'w32:', '+20:DOWN', '+10:A', 'w7:', '+20:DOWN', '+10:A', '+10:B', 'w32:', '+20:B', 'w6:',
         '+20:DOWN', '+10:A', 'w33:', '+20:A', 'w7:', '+20:UP', '+10:A', '+10:B', 'w33:', '+20:B', 'w6:', '+20:B', 'w20:', '+30:']
    d = c.run(img, keys(*k), max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('settings: General > time format 12 h and Alarms > snooze 2 min saved', sv and sv[1]['time_format'] == 1 and sv[1]['snooze'] == 0, str(sv and sv[1]))
    # Set time from Settings: 8:00 -> 9:30 (12 h editor: hours, minutes, am / pm)
    k = ['w23:', '+20:A', 'w20:', '+20:SELECT', 'w6:', '+20:A', 'w23:', '+20:UP', '+8:RIGHT'] + ['+8:UP'] * 30 + ['+8:A', 'w6:', '+20:B', 'w20:', '+30:']
    d = c.run(img, ';'.join(k), max_frames=frames(40))
    check('settings: Set time (12 h editor)', d['clock_sets'] == 2 and abs(d['tod_ms'] - (13 * 3600 + 30 * 60) * 1000) < 5000, f"{d['tod_ms']}")
    # Display > Clock font (1st row) -> SuperFW, saved; the clock's digits then drawn differently, in the same place
    k = [set_time(8, 0), 'w20:', '+20:SELECT', 'w6:', '+20:DOWN', '+8:DOWN', '+8:DOWN', '+10:A', 'w34:', '+20:A', 'w7:', '+20:DOWN', '+10:A', '+10:B', 'w34:',
         '+20:B', 'w6:', '+20:B', 'w20:', '+30:']
    c.run(img, keys(*k), max_frames=frames(40))
    sv = newest_save(img, c.work)
    check('settings: Display > Clock font SuperFW saved', sv and sv[1]['clock_font'] == 1, str(sv and sv[1]))
    from PIL import Image
    pics = []
    for f in (0, 1):
        d = c.work / f'shots-font{f}'
        for x in d.glob('*.ppm') if d.exists() else []:
            x.unlink()
        c.run(c.card(save=common.save_bytes(clock_font=f)), keys(set_time(8, 0), 'w20:', '+30:SHOT', '+20:'), max_frames=frames(30), shots=d)
        shot = sorted(d.glob('ui-*.ppm'))
        pics.append(Image.open(shot[-1]).convert('RGB') if shot else None)
    def ink(im):
        bg = im.getpixel((2, 40))
        rows = [y for y in range(17, 80) if any(im.getpixel((x, y)) != bg for x in range(240))]
        return (min(rows), max(rows)) if rows else None
    a, b = (ink(p) if p else None for p in pics)
    check('clock font SuperFW: other digits, same place and about the same height', a and b and pics[0].tobytes() != pics[1].tobytes()
          and abs(a[0] - b[0]) < 10 and abs(a[1] - b[1]) < 10, f'Inter rows {a}, SuperFW rows {b}')


def t_no_drift_in_menus(c):
    """The clock does not lose time while the card is read (an import) and in menus."""
    big = c.work / 'big.mp3'
    if not big.exists():
        ffmpeg('-f', 'lavfi', '-i', 'anoisesrc=d=300:c=pink:r=44100:a=0.3', '-ac', '2', '-c:a', 'libmp3lame', '-b:a', '320k', str(big))
    img = c.card(root=[big])
    d = c.run(img, keys(set_time(8, 0), 'w20:', *to_import(0), '+20:DOWN', '+10:A', 'w10:', '+30:A', 'w13:', *BACK_FROM_IMPORT, '+30:'), max_frames=frames(400))
    t = d['tod_ms'] - 8 * 3600 * 1000
    want = (d['emu_frames'] - d['events'][set_time(8, 0).__len__() - 1]['emu']) * 280896 / 16777216 * 1000
    check('import of 12 MB: copied; the clock keeps time meanwhile', d['imports_ok'] == 1 and abs(t - want) < 60,
          f"copy {d['copy_bytes']} bytes, clock {t} vs {want:.0f} ms")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--work')
    ap.add_argument('--models', default='all')
    ap.add_argument('--only')
    a = ap.parse_args()
    work = Path(a.work or tempfile.mkdtemp(prefix='gbt-'))
    work.mkdir(parents=True, exist_ok=True)
    models = list(common.MODELS) if a.models == 'all' else a.models.split(',')
    c = Ctx(work, models)
    m = media(work)
    tests = [('boot', lambda: t_boot_clock(c)), ('rtc', lambda: t_rtc(c)), ('correction', lambda: t_correction(c)), ('default', lambda: t_alarm_default(c)),
             ('mp3', lambda: [t_alarm_file(c, m, 'mp3', x) for x in models]),
             ('gac', lambda: t_alarm_file(c, m, 'gac') if 'gac' in m else print('skip GB3 (no gbamp3 tools)')),
             ('hard', lambda: [t_alarm_hard(c, x) for x in models]),
             ('music', lambda: [t_alarm_music(c, n, x) for n in ('*morning', '', '*wake') for x in models]), ('missing', lambda: t_alarm_missing(c)), ('snooze', lambda: t_snooze_missed(c)), ('countdown', lambda: t_countdown(c)),
             ('stopwatch', lambda: t_stopwatch(c)), ('lock', lambda: t_lock(c)), ('locks', lambda: t_lock_styles(c)), ('black', lambda: t_lock_black(c)), ('night', lambda: t_night(c)), ('flicker', lambda: t_no_flicker(c)), ('volume', lambda: t_volume(c, m)), ('listen', lambda: t_pick_listen(c)), ('names', lambda: t_long_names(c, m)), ('info', lambda: t_info_size(c)),
             ('import', lambda: [t_import(c, m, x) for x in models]), ('edit', lambda: t_alarm_edit(c, m)), ('v61', lambda: t_v61(c, m)), ('blackstart', lambda: t_no_black_start(c)),
             ('listnav', lambda: t_listnav(c)), ('pickstay', lambda: t_pick_stays(c)), ('settings', lambda: t_settings(c)), ('drift', lambda: t_no_drift_in_menus(c))]
    for name, f in tests:
        if a.only and name not in a.only.split(','):
            continue
        try:
            f()
        except Exception as e:   # a run that broke is a failure, the others go on
            check(f'{name}: ran', False, repr(e)[:300])
    print(f'\n{len(RESULTS) - len(FAILS)} of {len(RESULTS)} checks passed')
    sys.exit(1 if FAILS else 0)


if __name__ == '__main__':
    main()
