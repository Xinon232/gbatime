# halimj, 2026. GPL-3.0-or-later.
"""Helpers of gbatime's emulator tests (after gbavideo's tests/common.py):
building the ROM and the mGBA runner per cart model, making SD card images,
running the ROM with a key script, reading screenshots and the save."""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

R = Path(__file__).resolve().parent.parent
GBASD = R / 'gbasd'
CARD_PY = GBASD / 'tests' / 'large_cards' / 'card.py'
sys.path.insert(0, str(R / 'app'))

MODELS = {   # name: (runner, environment)
    'supercard': ('supercard', {'SDHC': '1'}),
    'omega': ('omega', {}),
    'omega-blue': ('omega', {'EZFO_BLUE': '1'}),   # Omega DE B: game at PSRAM page 0x0400
    'everdrive': ('everdrive', {'SDHC': '1'}),
    'everdrive-pro': ('everdrive-pro', {}),
}
RUNNER_DEFS = {'supercard': [], 'omega': ['-DEZFO_MODEL'], 'everdrive': ['-DEDGBA_MODEL'], 'everdrive-pro': ['-DEDGBA_MODEL', '-DEDGBA_PRO_MODEL']}

# stats.h screens
SCR = dict(LIST=1, CHOICE=7, SETTINGS=6, ABOUT=8, MESSAGE=10, IMPORT=13, CLOCK=20, STOPWATCH=21, COUNTDOWN=22,
           SETTIME=23, LOCK=24, RING=25, ALARM=26, SOUND=27, COPY=28, MISSED=29, SECRET=30, SETDATE=31, SET_GENERAL=32, SET_ALARMS=33, SET_DISPLAY=34)
FPS = 16777216 / 280896      # refreshes a second


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode:
        raise RuntimeError(f'{" ".join(map(str, cmd))} failed ({r.returncode}):\n{r.stdout[-3000:]}{r.stderr[-3000:]}')
    return r.stdout


def build_app(defines=(), out='gbatime_test'):
    import build
    rom, layout = build.build(defines, out, quiet=True)
    return rom, layout


def build_runners(work):
    exes = {}
    for name, defs in RUNNER_DEFS.items():
        exe = Path(work) / f'app-runner-{name}'
        run(['cc', '-O2', *defs, R / 'tests' / 'emu' / 'app_runner.c', '-lmgba', '-o', exe])
        exes[name] = exe
    return exes


def make_card(img, work, gbatime=(), root=(), folders=None, fs='exfat', save=None):
    """A sparse exFAT (64 GiB) or FAT32 (32 GiB) card: gbatime: files in /gbatime; root: files in the root;
    folders: {path: [files]}; save: bytes of /gbatime/GBATIME.SYS/SAVE0.DAT."""
    tree = Path(work) / ('tree-' + hashlib.md5(str(img).encode()).hexdigest()[:8])
    if tree.exists():
        shutil.rmtree(tree)
    tree.mkdir(parents=True)
    allf = []
    for f in gbatime:
        (tree / 'gbatime').mkdir(exist_ok=True)
        shutil.copy(f, tree / 'gbatime')
        allf.append(f)
    for f in root:
        shutil.copy(f, tree)
        allf.append(f)
    for d, fl in (folders or {}).items():
        (tree / d.strip('/')).mkdir(parents=True, exist_ok=True)
        for f in fl:
            shutil.copy(f, tree / d.strip('/'))
            allf.append(f)
    if save is not None:
        (tree / 'gbatime' / 'GBATIME.SYS').mkdir(parents=True, exist_ok=True)
        (tree / 'gbatime' / 'GBATIME.SYS' / 'SAVE0.DAT').write_bytes(save)
    env = dict(os.environ, LARGE_CARDS_BUILD=str(Path(work) / 'card-build'))
    size = '64G' if fs == 'exfat' else '32G'
    tail = max(64 << 20, (sum(Path(f).stat().st_size for f in allf) * 3 + (16 << 20)) & ~((1 << 20) - 1))
    run([sys.executable, CARD_PY, 'make', img, '--size', size, '--fs', fs, '--tree', f'{tree}:/', '--end',
         '--tail', str(tail)], env=env)
    shutil.rmtree(tree)
    return img


def card_read(img, path, work):
    """A file from the card image (gbaSD's card.py), or None."""
    out = Path(work) / ('read-' + hashlib.md5((str(img) + path).encode()).hexdigest()[:8])
    env = dict(os.environ, LARGE_CARDS_BUILD=str(Path(work) / 'card-build'))
    r = subprocess.run([sys.executable, str(CARD_PY), 'tool', str(img), 'get', path, str(out)], capture_output=True, text=True, env=env)
    if r.returncode or not out.exists():
        return None
    b = out.read_bytes()
    out.unlink()
    return b


def run_app(runners, model, rom, img, keys, stop='events', extra_env=None, max_frames=400000, shots=None):
    runner, env0 = MODELS[model]
    env = dict(os.environ, SD_IMAGE=str(img), SD_ALLOW_INDEX_WRITES='1', KEYS=keys, STOP=stop, **env0, **(extra_env or {}))
    if shots:
        Path(shots).mkdir(parents=True, exist_ok=True)
        env.update(SHOTS=str(shots))
    r = subprocess.run([str(runners[runner]), str(rom), str(max_frames)], capture_output=True, text=True, env=env)
    try:
        d = json.loads(r.stdout.strip().splitlines()[-1])
    except Exception:
        raise RuntimeError(f'runner {model} exit {r.returncode}: {r.stdout[-2000:]} {r.stderr[-2000:]}')
    d['model_name'] = model
    d['runner_exit'] = r.returncode
    return d


def read_shot(path):
    """(width, height, rgb bytes) of a runner's .ppm screenshot."""
    b = Path(path).read_bytes()
    parts = b.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]


def fnv(b, h=2166136261):
    for x in b:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


# ---- the save (app/src/save.h) ----
def save_bytes(generation=1, time_format=0, snooze=1, correction=0, count=(0, 5, 0), alarms=(), countdown_sound='', lock_style=0, boost=0, info_size=0, rtc=0, clock_font=0, rtc_probed=1, layout=3, seconds=1):
    """alarms: [(minute, on, sound)]"""
    b = bytearray(b'GBTSAVE1') + struct.pack('<I', generation)
    st = bytes([time_format, snooze, correction & 255, *count, lock_style, boost, info_size, rtc, clock_font, rtc_probed, layout, seconds]) + bytes(50)
    b += st
    for i in range(10):
        if i < len(alarms):
            m, on, snd = alarms[i]
            b += struct.pack('<HBB', m, 1, on) + bytes(4) + snd.encode().ljust(120, b'\0')
        else:
            b += bytes(128)
    b += countdown_sound.encode().ljust(120, b'\0') + bytes(8)
    b += struct.pack('<I', fnv(b))
    assert len(b) == 1488
    return bytes(b)


def read_save(data):
    """(generation, settings, [(minute, on, sound)], countdown_sound) or None."""
    if not data or len(data) != 1488 or data[:8] != b'GBTSAVE1' or struct.unpack_from('<I', data, 1484)[0] != fnv(data[:1484]):
        return None
    gen = struct.unpack_from('<I', data, 8)[0]
    s = data[12:76]
    st = dict(time_format=s[0], snooze=s[1], correction=struct.unpack('b', s[2:3])[0], count=tuple(s[3:6]), lock_style=s[6], boost=s[7], info_size=s[8], rtc=s[9], clock_font=s[10], rtc_probed=s[11], layout=s[12], seconds=s[13], night=s[14])
    al = []
    for i in range(10):
        o = 76 + i * 128
        m, used, on = struct.unpack_from('<HBB', data, o)
        if used:
            al.append((m, on, data[o + 8:o + 128].split(b'\0')[0].decode()))
    cs = data[1356:1476].split(b'\0')[0].decode()
    return gen, st, al, cs
