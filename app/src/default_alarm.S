@ Halim Jarrar, 2026. GPL-3.0-or-later. The built-in alarm (sound.c; tools/make_alarm.py).
    .section .rodata.default_alarm, "a"
    .balign 4
    .global default_alarm, default_alarm_len
default_alarm_len:
    .word (default_alarm_end - default_alarm) / 2
default_alarm:
    .incbin "default_alarm.bin"
default_alarm_end:
    .balign 4

@ The built-in wake-up music (tools/make_music.py): MP3s, played from the ROM.
    .section .rodata.builtin_music, "a"
    .balign 4
    .global music_morning, music_morning_end, music_wake, music_wake_end
music_morning:
    .incbin "good_morning.mp3"
music_morning_end:
    .balign 4
music_wake:
    .incbin "wake_up.mp3"
music_wake_end:
    .balign 4
