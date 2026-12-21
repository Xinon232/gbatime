#!/usr/bin/env python3
# halimj, 2026. GPL-3.0-or-later. Writes gbmp3_tab.h: make_tables.py minimp3.h > gbmp3_tab.h
# The Huffman, scale factor band and window tables are minimp3's (CC0).
import re, sys, math
M = open(sys.argv[1]).read()
def nums(name):
    m = re.search(name + r'(?:\[[^\]]*\])+\s*=\s*\{(.*?)\};', M, re.S)
    return [int(x) for x in re.findall(r'-?\d+', re.sub(r'/\*.*?\*/', '', m.group(1)))]
def out(decl, v, n=20):
    print(decl + ' = {')
    for i in range(0, len(v), n): print(' ' + ','.join(str(x) for x in v[i:i + n]) + ',')
    print('};')
print('/* Written by make_tables.py; tables from minimp3 (CC0), pow and gains computed. */\n#ifdef GBMP3_HOT')
out('static const int16_t huff_tabs[] HUFFTAB', nums('tabs'), 32)
out('static const int16_t huff_index[32] FASTTAB', nums('tabindex'), 32)
out('static const uint8_t huff_linbits[32] FASTTAB', nums('g_linbits'), 32)
out('static const uint8_t scf_part[3][28] FASTTAB', nums('g_scf_partitions'), 28)
out('static const uint8_t quad_a[] FASTTAB', nums('tab32'), 32)
out('static const uint8_t quad_b[] FASTTAB', nums('tab33'), 32)
print('#else')
out('static const uint8_t sfb_long[8][23]', nums('g_scf_long'), 23)
def rows(name):   # 40 per row, rows end with 0: pad
    m = re.search(name + r'\[8\]\[40\] = \{(.*?)\};', M, re.S)
    r = []
    for l in re.findall(r'\{([^{}]*)\}', m.group(1)):
        v = [int(x) for x in l.split(',')]; r += v + [0] * (40 - len(v))
    return r
out('static const uint8_t sfb_short[8][40]', rows('g_scf_short'), 40)
out('static const uint8_t sfb_mixed[8][40]', rows('g_scf_mixed'), 40)
print('#endif\n#ifdef GBMP3_HOT')
# |x|^(4/3): 0..15 in Q26 (Q10 for 32-bit products), 16.. in Q14
print('#if GBMP3_NARROW')
out('static const uint32_t pow_small[16] FASTTAB', [round(x ** (4 / 3) * 2**10) for x in range(16)], 16)
print('#else')
out('static const uint32_t pow_small[16] FASTTAB', [min(2**32 - 1, round(x ** (4 / 3) * 2**26)) for x in range(16)], 8)
print('#endif')
out('static const uint32_t pow_big[8207]', [round(x ** (4 / 3) * 2**14) for x in range(8207)], 12)
# the synthesis window D[0..511] (Q16) from minimp3's folded table
g = nums(r'g_win'); D = [0] * 513
end = [0, -29, 213, -459, 2037, 5153 * -1, 6574, -37489, 75038]
for i, v in enumerate(end): D[32 * i] = v
for k in range(8):
    s0 = -1 if k == 0 else (1 if end[k] > 0 else -1)
    e1 = end[k + 1] if (k + 1) % 2 else -end[k + 1]    # D changes sign at each multiple of 64
    s1 = 1 if e1 > 0 else -1
    s0 *= 1 if g[2 * k] > 0 else -1; s1 *= 1 if g[2 * k + 1] > 0 else -1
    for r in range(15):
        D[32 * k + r + 1] = s0 * g[16 * r + 2 * k]; D[32 * k + 31 - r] = s1 * g[16 * r + 2 * k + 1]
for k, v in enumerate([5, 104, 146, 1567, 45, 9727, 9975, 64019]):   # j = 16
    n = D[32 * k + 15] + D[32 * k + 17]; D[32 * k + 16] = v if n > 0 else -v
for i in range(1, 256): D[512 - i] = D[i] if i % 64 == 0 else -D[i]
w = []
for R in range(17):
    j1, j2 = 16 - R, 16 + R
    for off, sa, sb in ((0, 1, -1), (32, -1, -1)):
        for ages in ((7, 6, 5, 4), (3, 2, 1, 0)):
            w += [sa * D[64 * a + off + j1] for a in ages]
            w += [sb * D[64 * a + off + j2] if j2 < 32 else 0 for a in ages]
print('#if GBMP3_NARROW\n#define WQ(x) (((x) + 4) >> 3)\ntypedef int32_t win_t;\n#elif GBMP3_W16\n#define WQ(x) (((x) + 2) >> 2)\ntypedef int16_t win_t;\n#else\n#define WQ(x) (x)\ntypedef int32_t win_t;\n#endif')
print('static const win_t synth_win[17 * 32] WINTAB = {')
for i in range(0, len(w), 16): print(' ' + ','.join('WQ(%d)' % x for x in w[i:i + 16]) + ',')
print('};')
print('#endif')
