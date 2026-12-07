/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * SuperFW font glyphs (GPL-3.0-or-later; UNSCII / GNU Unifont sources), the
 * Latin-1 Supplement, Latin Extended-A/B, Greek and Cyrillic subset made for
 * gbamp3 (app/vendor/superfw_font/NOTICE.txt). */
    .section .rodata.font_pack_latin,"a"
    .align 2
    .global font_pack_latin
font_pack_latin:
    .incbin "fonts-latin-greek-cyrillic.pack"
    .section .note.GNU-stack,"",%progbits
