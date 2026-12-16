/* halimj, 2026. GPL-3.0-or-later.
 * SuperFW font glyphs (GPL-3.0-or-later; UNSCII / GNU Unifont sources), Latin,
 * Greek, Cyrillic, CJK, kana and Hangul (app/vendor/superfw_font/NOTICE.txt). */
    .section .rodata.font_pack_main,"a"
    .align 2
    .global font_pack_main
font_pack_main:
    .incbin "fonts.pack"
    .section .note.GNU-stack,"",%progbits
