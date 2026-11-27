#!/usr/bin/env python3
# dectex.py TEX [TLUT1 [TLUT2]] OUT.png : decode a dumped GX CI4/CI8 texture (tiled) with BE u16 TLUT(s).
# Inputs are the files SWV_DUMP_TEX=DIR writes during a frame dump (SWV_DUMP_PRIMS; docs/controls.md):
#   tex_ADDR_WxH_fFMT_tNAME.bin    texels; size and format are taken from the name
#   tlut_ADDR_fFMT_nCOUNT_slotN.bin  palette; its format is taken from the name
# Texture fmt 9 = CI8 (8x4 tiles), 8 = CI4 (8x8 tiles). One TLUT: IA8 (f0), RGB565 (f1) or RGB5A3 (f2).
# No TLUT: the indices as grey. Needs ImageMagick (magick or convert).
# Two TLUTs (game's 0x20 mode): written as RGBA = (t1 hi, t1 lo, t2 hi, t2 lo) for inspection, plus alpha map.
import re, sys, struct, subprocess, os, shutil

if len(sys.argv) < 3:
    sys.exit('usage: dectex.py tex_ADDR_WxH_fFMT_tNAME.bin [tlut_*.bin [tlut_*.bin]] OUT.png')
idx, out = sys.argv[1], sys.argv[-1]
pals = sys.argv[2:-1]
m = re.search(r'_(\d+)x(\d+)_f(\d+)(?:_t\d+)?\.\w+$', os.path.basename(idx))
if not m:
    sys.exit('dectex: %s is not named like tex_ADDR_WxH_fFMT_tNAME.bin' % idx)
w, h, fmt = int(m[1]), int(m[2]), int(m[3])
if fmt not in (8, 9):
    sys.exit('dectex: texture format %d is not CI4 (8) or CI8 (9)' % fmt)
data = open(idx, 'rb').read()
ind = [0] * (w * h)
if fmt == 9:
    tw, th = 8, 4
    p = 0
    for ty in range(0, h, th):
        for tx in range(0, w, tw):
            for y in range(th):
                for x in range(tw):
                    if p < len(data) and ty + y < h and tx + x < w:
                        ind[(ty + y) * w + tx + x] = data[p]
                    p += 1
else:
    tw, th = 8, 8
    p = 0
    for ty in range(0, h, th):
        for tx in range(0, w, tw):
            for y in range(th):
                for x in range(0, tw, 2):
                    b = data[p] if p < len(data) else 0
                    p += 1
                    if ty + y < h and tx + x < w:
                        ind[(ty + y) * w + tx + x] = b >> 4
                        ind[(ty + y) * w + tx + x + 1] = b & 15
def u16s(f):
    d = open(f, 'rb').read()
    return [struct.unpack('>H', d[i:i + 2])[0] for i in range(0, len(d) - 1, 2)]
P = [u16s(f) for f in pals]
rgba = bytearray()
for i in ind:
    if len(P) == 2:
        a, b = P[0][i] if i < len(P[0]) else 0, P[1][i] if i < len(P[1]) else 0
        rgba += bytes([a & 255, a >> 8, b & 255, b >> 8])
    elif len(P) == 1:
        v = P[0][i] if i < len(P[0]) else 0
        tm = re.search(r'_f(\d+)_n\d+', os.path.basename(pals[0]))
        tf = int(tm[1]) if tm else 2
        if tf == 1:
            r, g, bb, al = (v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255
        elif tf == 2:
            if v & 0x8000:
                r, g, bb, al = (v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31, 255
            else:
                al = (v >> 12 & 7) * 255 // 7
                r, g, bb = (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17
        else:
            al, r = v >> 8, v & 255
            g = bb = r
        rgba += bytes([r, g, bb, al])
    else:
        rgba += bytes([i, i, i, 255])
raw = out + '.rgba'
open(raw, 'wb').write(rgba)
subprocess.run([shutil.which('magick') or 'convert', '-size', f'{w}x{h}', '-depth', '8', f'rgba:{raw}', out], check=True)
os.remove(raw)
print(out, w, h, fmt, len(P))
