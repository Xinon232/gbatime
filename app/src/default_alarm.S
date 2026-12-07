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
