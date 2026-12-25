import re, sys
S, dessen, out = sys.argv[1], sys.argv[2], sys.argv[3]
def arr(text, name=None):
    if name: text = text[text.index(name):]
    body = text[text.index('{')+1:text.index('}')]
    return [int(x,16) for x in re.findall(r'0x[0-9A-Fa-f]{2}', body)]
def turn(n, b):
    """CrossPoint's icons are stored on their side, as its drawIcon wants them: 90 degrees clockwise."""
    px = [[b[y*n//8+x//8] >> (7-x%8) & 1 for x in range(n)] for y in range(n)]
    return [sum(px[n-1-k*8-i][y] << (7-i) for i in range(8)) for y in range(n) for k in range(n//8)]
lines = ["// Home menu icons for the launchers. Generated; see tools in the repo history.",
 "// 32x32 and 24x24 icons: CrossPoint Reader's Lyra icon set (MIT, Copyright (c) 2025 CrossPoint",
 "// Reader organization), DSN_BITMAP_MASK format (clear bits are ink).",
 "// 30x30 icons: Lucide (https://lucide.dev, ISC), from dessen's apps/home_icons.h,",
 "// DSN_BITMAP_BW format (set bits are ink).",
 "#pragma once", ""]
for n in ["folder","library","transfer","settings2"]:
    b = turn(32, arr(open(f"{S}/{n}.h").read())); assert len(b)==128, (n,len(b))
    lines.append(f"static const unsigned char ic_{n}[128] = {{{', '.join('0x%02x'%x for x in b)}}};")
h = open(dessen).read()
for n in ["ic_globe","ic_puzzle"]:
    b = arr(h, n+"[]"); assert len(b)==120, (n,len(b))
    lines.append(f"static const unsigned char {n}[120] = {{{', '.join('0x%02x'%x for x in b)}}};")
for n in ["folder24","book24"]:
    b = turn(24, arr(open(f"{S}/{n}.h").read())); assert len(b)==72, (n,len(b))
    lines.append(f"static const unsigned char ic_{n}[72] = {{{', '.join('0x%02x'%x for x in b)}}};")
open(out,"w").write("\n".join(lines)+"\n")
