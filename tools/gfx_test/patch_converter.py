#!/usr/bin/env python3
"""Write a copy of the decomp's text_80398158.c with the proposed TARGET_PC byte-order fix for the HTX texture
converter (16-bit and 32-bit texels and 16-bit CLUT entries stored big-endian, as aurora/GX expects). This is the
edit proposed for the decomp (docs/gfx_bridge.md, "Byte order"); gfx_test_fixed is built from it.
Usage: patch_converter.py IN OUT"""
import sys

src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
edits = [
    ('    arg0[arg1] = out;\n}\n\nvoid IzTexConv_PutRGBA8',
     '#ifdef TARGET_PC\n    arg0[arg1] = __builtin_bswap16(out); /* PC: GX texels are big-endian */\n#else\n'
     '    arg0[arg1] = out;\n#endif\n}\n\nvoid IzTexConv_PutRGBA8'),
    ('    c = arg2[arg3];\n    a = c;',
     '#ifdef TARGET_PC\n    c = __builtin_bswap32(arg2[arg3]); /* PC: the Wii read the PS2 bytes R,G,B,A as a big-endian word */\n'
     '#else\n    c = arg2[arg3];\n#endif\n    a = c;'),
    ('    v = __rlwimi(v, c, 24, 24, 31);\n    arg0[arg1] = v;',
     '    v = __rlwimi(v, c, 24, 24, 31);\n#ifdef TARGET_PC\n    arg0[arg1] = __builtin_bswap32(v);\n#else\n'
     '    arg0[arg1] = v;\n#endif'),
    ('        *dest = out;\n',
     '#ifdef TARGET_PC\n        *dest = __builtin_bswap16(out); /* PC: TLUT entries are big-endian */\n#else\n'
     '        *dest = out;\n#endif\n'),
]
for old, new in edits:
    if s.count(old) != 1:
        sys.exit('patch_converter: pattern not found exactly once: %r' % old[:60])
    s = s.replace(old, new)
open(dst, 'w').write(s)
