#!/usr/bin/env python3
"""Runs the NDS build in melonDS (headless, Xvfb) with an SD card image on
an emulated DS flashcart (DLDI), plays a key script and takes screenshots.

Script lines: 'wait MS', 'tap KEY', 'hold KEY[+KEY] MS', 'down KEY', 'up KEY',
'lid MS' (closed for
MS), 'shot NAME' (both screens -> NAME.png, 256x384). Keys: A B X Y L R
START SELECT UP DOWN LEFT RIGHT. melonDS runs in real time, so waits are in
milliseconds (1 frame ~ 17 ms).

Needs: melonDS (MELONDS=path to its AppRun or binary), Xvfb, xdotool, xwd,
ImageMagick, mtools, dosfstools.
"""
import os, shutil, subprocess, time
from pathlib import Path

QT = {'A': 0x58, 'B': 0x5a, 'X': 0x53, 'Y': 0x41, 'L': 0x51, 'R': 0x57, 'START': 0x01000004,
      'SELECT': 0x56, 'UP': 0x01000013, 'DOWN': 0x01000015, 'LEFT': 0x01000012, 'RIGHT': 0x01000014}
XKEY = {'A': 'x', 'B': 'z', 'X': 's', 'Y': 'a', 'L': 'q', 'R': 'w', 'START': 'Return', 'SELECT': 'v',
        'UP': 'Up', 'DOWN': 'Down', 'LEFT': 'Left', 'RIGHT': 'Right', 'LID': 'b'}
LID = 'b'
ENV = dict(os.environ, MTOOLS_SKIP_CHECK='1', LANG='C.UTF-8', LC_ALL='C.UTF-8')

SLOW = float(os.environ.get('MELONDS_SLOW', 1))   # waits and holds that much longer (a slow PC)


def make_card(img, files, mb=64):
    """files: {'/gbatime/alarm.mp3': bytes}"""
    with open(img, 'wb') as f:
        f.truncate(mb << 20)
    subprocess.run(['mkfs.fat', '-F', '32', str(img)], check=True, capture_output=True)
    made = set()
    for path, data in files.items():
        parts = path.strip('/').split('/')
        for i in range(1, len(parts)):
            d = '/' + '/'.join(parts[:i])
            if d not in made:
                subprocess.run(['mmd', '-i', str(img), '::' + d], env=ENV, capture_output=True)
                made.add(d)
        tmp = Path(str(img) + '.tmp')
        tmp.write_bytes(data)
        subprocess.run(['mcopy', '-o', '-i', str(img), str(tmp), '::' + path], env=ENV, check=True)
        tmp.unlink()


def read_card(img, path):
    p = subprocess.run(['mtype', '-i', str(img), '::' + path], env=ENV, capture_output=True)
    return p.stdout if p.returncode == 0 else None


def list_card(img, path):
    p = subprocess.run(['mdir', '-b', '-i', str(img), '::' + path], env=ENV, capture_output=True, text=True)
    return p.stdout.split() if p.returncode == 0 else []


def config(home, img):
    d = home / '.config/melonDS'
    d.mkdir(parents=True, exist_ok=True)
    keys = '\n'.join(f'{k} = {v}' for k, v in [(f'{n}', c) for n, c in
                     [('A', QT['A']), ('B', QT['B']), ('X', QT['X']), ('Y', QT['Y']), ('L', QT['L']), ('R', QT['R']),
                      ('Start', QT['START']), ('Select', QT['SELECT']), ('Up', QT['UP']), ('Down', QT['DOWN']),
                      ('Left', QT['LEFT']), ('Right', QT['RIGHT'])]])
    (d / 'melonDS.toml').write_text(f'''PauseLostFocus = false
LimitFPS = true
[DLDI]
Enable = true
ImagePath = "{img}"
ImageSize = 0
ReadOnly = false
FolderSync = false
FolderPath = ""
[Emu]
DirectBoot = true
ConsoleType = 0
ExternalBIOSEnable = false
[Instance0]
JoystickID = 0
[Instance0.Keyboard]
{keys}
HK_Lid = {0x42}
''')


def run(rom, img, script, out, melon=None):
    """Plays script; screenshots in out/. Returns melonDS's log."""
    melon = melon or os.environ.get('MELONDS', 'melonDS')
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    work = out / '.melon'; shutil.rmtree(work, ignore_errors=True); work.mkdir()
    config(work / 'home', Path(img).resolve())
    disp = ':%d' % (90 + os.getpid() % 100)
    xvfb = subprocess.Popen(['Xvfb', disp, '-screen', '0', '640x480x24', '-nolisten', 'tcp'],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    env = dict(ENV, DISPLAY=disp, HOME=str(work / 'home'), QT_QPA_PLATFORM='xcb', SDL_AUDIODRIVER='dummy')
    if os.environ.get('MELON_AUDIO'):   # the sound output to a raw file (SDL disk driver: 16-bit stereo)
        env.update(SDL_AUDIODRIVER='disk', SDL_DISKAUDIOFILE=os.environ['MELON_AUDIO'])
    time.sleep(1)
    log = open(work / 'log.txt', 'w')
    emu = subprocess.Popen([melon, str(Path(rom).resolve())], env=env, stdout=log, stderr=subprocess.STDOUT)
    try:
        win = None
        for _ in range(100):
            p = subprocess.run(['xdotool', 'search', '--name', 'melonDS'], env=env, capture_output=True, text=True)
            ids = p.stdout.split()
            if ids:
                win = ids[-1]; break
            time.sleep(0.2)
        assert win, 'no melonDS window'
        subprocess.run(['xdotool', 'windowmove', win, '0', '0'], env=env)
        subprocess.run(['xdotool', 'windowfocus', '--sync', win], env=env, capture_output=True)

        def xd(*a):
            subprocess.run(['xdotool', *a], env=env, capture_output=True)

        def shot(name):
            raw = subprocess.run(['xwd', '-root', '-silent'], env=env, capture_output=True).stdout
            (out / f'{name}.xwd').write_bytes(raw) if os.environ.get('MELON_RAW') else None
            subprocess.run(['convert', 'xwd:-', '-crop', '256x384+0+20', '+repage', str(out / f'{name}.png')],
                           input=raw, check=True)
        for line in script:
            w = line.split()
            if w[0] == 'wait':
                time.sleep(SLOW * int(w[1]) / 1000)
            elif w[0] == 'tap':
                xd('keydown', XKEY[w[1]]); time.sleep(0.07); xd('keyup', XKEY[w[1]]); time.sleep(0.07)
            elif w[0] == 'hold':
                ks = [XKEY[k] for k in w[1].split('+')]
                for k in ks:
                    xd('keydown', k); time.sleep(0.03)
                time.sleep(SLOW * int(w[2]) / 1000)
                for k in reversed(ks):
                    xd('keyup', k)
                time.sleep(0.07)
            elif w[0] in ('down', 'up'):
                xd('key' + w[0], XKEY[w[1]]); time.sleep(0.07)
            elif w[0] == 'lid':
                xd('keydown', LID); time.sleep(SLOW * int(w[1]) / 1000); xd('keyup', LID); time.sleep(0.1)
            elif w[0] == 'shot':
                shot(w[1])
            else:
                raise ValueError(line)
    finally:
        emu.terminate()
        try:
            emu.wait(5)
        except subprocess.TimeoutExpired:
            emu.kill()
        xvfb.terminate()
        log.close()
    return (work / 'log.txt').read_text(errors='replace')
