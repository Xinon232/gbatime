# The built-in alarm

`default_alarm.wav` is "Alarm Sound Effect" by **bonzille**, from
OpenGameArt.org (https://opengameart.org/content/alarm-sound-effect),
released under **CC0 1.0** (public domain dedication). `tools/make_alarm.py`
turns it into `app/data/default_alarm.bin` (mono, 32768 Hz, 9 bits), the
sound an alarm plays when it has no file or its file cannot be played.

To use another sound, run `python3 tools/make_alarm.py OTHER.wav` and build
again.

# The built-in wake-up music

Two pieces of music are in the ROM as MP3s (`app/data/good_morning.mp3`,
`app/data/wake_up.mp3`), made by `tools/make_music.py` (mono, 44.1 kHz,
96 kbps, levelled to -14 LUFS):

- "Good Morning" by **Cakeflaps @ You're Perfect Studio**, from
  OpenGameArt.org (https://opengameart.org/content/good-morning), offered
  under **CC0 1.0** (among other licences).
- "Motivation To Wake Up" by **Alex McCulloch / Pro Sensory**, from
  OpenGameArt.org (https://opengameart.org/content/motivation-to-wake-up),
  **CC0 1.0**.
