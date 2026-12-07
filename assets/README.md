# The built-in alarm

`default_alarm.wav` is "Alarm Sound Effect" by **bonzille**, from
OpenGameArt.org (https://opengameart.org/content/alarm-sound-effect),
released under **CC0 1.0** (public domain dedication). `tools/make_alarm.py`
turns it into `app/data/default_alarm.bin` (mono, 32768 Hz, 9 bits), the
sound an alarm plays when it has no file or its file cannot be played.

To use another sound, run `python3 tools/make_alarm.py OTHER.wav` and build
again.
