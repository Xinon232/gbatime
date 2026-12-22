#!/usr/bin/env python3
"""Runs the 3DS build (.3dsx) in Azahar (Xvfb), with a folder as its SD card,
plays a key script and takes screenshots.

Script lines: 'wait MS', 'tap KEY', 'hold KEY[+KEY] MS', 'down KEY', 'up KEY',
'shot NAME' (NAME.png: the top screen 400x240 above the bottom one 320x240,
centred, 400x480). Keys: A B X Y L R START SELECT UP DOWN LEFT RIGHT
(Azahar's default keyboard map). Azahar runs in real time (1 frame ~ 17 ms).
Azahar has no lid, so the lid is not tested here.

AZAHAR_AUDIO=file: the sound is written there (needs output_type SDL2 in
Azahar's config, set_sdl_audio()).

Needs: Azahar (AZAHAR=path to its AppRun or binary), Xvfb, xdotool, xwd,
ImageMagick.
"""
import os, shutil, subprocess, time
from pathlib import Path

XKEY = {'A': 'a', 'B': 's', 'X': 'z', 'Y': 'x', 'L': 'q', 'R': 'w', 'START': 'm', 'SELECT': 'n',
        'UP': 't', 'DOWN': 'g', 'LEFT': 'f', 'RIGHT': 'h'}
ENV = dict(os.environ, LANG='C.UTF-8', LC_ALL='C.UTF-8')
SLOW = float(os.environ.get('AZAHAR_SLOW', 1))   # waits and holds that much longer (a slow PC)
MENU = 20   # Azahar's menu bar above the screens


def sd_dir(home):
    return Path(home) / '.local/share/azahar-emu/sdmc'


def make_sd(home, files):
    """files: {'/gbatime/alarm.mp3': bytes}; a fresh card."""
    sd = sd_dir(home)
    shutil.rmtree(sd, ignore_errors=True)
    sd.mkdir(parents=True)
    for path, data in files.items():
        p = sd / path.strip('/')
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    return sd


def set_sdl_audio(home):
    """Azahar's sound output: SDL2 (for AZAHAR_AUDIO)."""
    ini = Path(home) / '.config/azahar-emu/qt-config.ini'
    t = ini.read_text()
    import re
    t = re.sub(r'(?m)^output_type=.*$', 'output_type=4', t)
    t = t.replace('output_type\\default=true', 'output_type\\default=false')
    ini.write_text(t)


def run(app, home, script, out, azahar=None):
    """Plays script with HOME=home (its SD card: make_sd); screenshots in out/."""
    azahar = azahar or os.environ.get('AZAHAR', 'azahar')
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    disp = ':%d' % (190 + os.getpid() % 100)
    xvfb = subprocess.Popen(['Xvfb', disp, '-screen', '0', '1024x768x24', '-nolisten', 'tcp'],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    env = dict(ENV, DISPLAY=disp, HOME=str(home), QT_QPA_PLATFORM='xcb', SDL_AUDIODRIVER='dummy')
    if os.environ.get('AZAHAR_AUDIO'):   # the sound into a file (raw s16 stereo; Azahar's SDL2 output)
        env.update(SDL_AUDIODRIVER='disk', SDL_DISKAUDIOFILE=os.environ['AZAHAR_AUDIO'])
    time.sleep(1)
    log = open(out / 'azahar-log.txt', 'w')
    emu = subprocess.Popen([azahar, str(Path(app).resolve())], env=env, stdout=log, stderr=subprocess.STDOUT)
    try:
        win = None
        for _ in range(150):
            p = subprocess.run(['xdotool', 'search', '--name', 'Azahar'], env=env, capture_output=True, text=True)
            ids = p.stdout.split()
            if ids:
                win = ids[-1]; break
            time.sleep(0.2)
        assert win, 'no Azahar window'
        time.sleep(1)
        subprocess.run(['xdotool', 'windowmove', win, '0', '0'], env=env)
        subprocess.run(['xdotool', 'windowfocus', '--sync', win], env=env, capture_output=True)
        time.sleep(0.3)

        def xd(*a):
            subprocess.run(['xdotool', *a], env=env, capture_output=True)

        def shot(name):
            raw = subprocess.run(['xwd', '-root', '-silent'], env=env, capture_output=True).stdout
            full = out / f'.{name}-root.png'
            subprocess.run(['convert', 'xwd:-', str(full)], input=raw, check=True)
            from PIL import Image
            im = Image.open(full).convert('RGB')
            # the window (no window manager: where Qt put it) by its light menu bar
            x = y = w = None
            for yy in range(im.size[1]):
                xs = [xx for xx in range(0, im.size[0], 2) if sum(im.getpixel((xx, yy))) > 600]
                if len(xs) > 150:
                    x, y, w = xs[0], yy, xs[-1] - xs[0] + 2
                    break
            assert x is not None, 'no Azahar window on screen'
            y += MENU
            pic = Image.new('RGB', (400, 480), (0, 0, 0))
            pic.paste(im.crop((x + (w - 400) // 2, y, x + (w - 400) // 2 + 400, y + 240)), (0, 0))
            pic.paste(im.crop((x + (w - 320) // 2, y + 240, x + (w - 320) // 2 + 320, y + 480)), (40, 240))
            pic.save(out / f'{name}.png')
            if not os.environ.get('AZAHAR_RAW'):
                full.unlink()
        for line in script:
            w = line.split()
            if w[0] == 'wait':
                time.sleep(SLOW * int(w[1]) / 1000)
            elif w[0] == 'tap':
                xd('keydown', XKEY[w[1]]); time.sleep(0.08); xd('keyup', XKEY[w[1]]); time.sleep(0.08)
            elif w[0] == 'hold':
                ks = [XKEY[k] for k in w[1].split('+')]
                for k in ks:
                    xd('keydown', k); time.sleep(0.03)
                time.sleep(SLOW * int(w[2]) / 1000)
                for k in reversed(ks):
                    xd('keyup', k)
                time.sleep(0.08)
            elif w[0] in ('down', 'up'):
                xd('key' + w[0], XKEY[w[1]]); time.sleep(0.08)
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
