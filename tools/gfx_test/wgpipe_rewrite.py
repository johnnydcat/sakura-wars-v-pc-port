#!/usr/bin/env python3
"""Rewrite the game's direct GX write-gather stores for the PC build (workstream F).

    *(volatile f32 *)0xCC008000 = x;     ->  SWV_WGP_F32(x);      (in an #ifdef TARGET_PC branch)

Each run of store lines (runs separated by at most MERGE_GAP other lines, no preprocessor lines) becomes

    #ifdef TARGET_PC
    <rewritten lines>
    #else
    <original lines>
    #endif

so the Wii build compiles exactly the original text. `#include "revolution/gx_wgpipe.h"` is added (guarded)
after the file's `#include "common.h"`. A u32 store of an array element (a colour loaded from memory) becomes
SWV_WGP_U32_MEM, which keeps the memory byte order like the Wii's big-endian load + store.

Usage: wgpipe_rewrite.py [--apply] FILE...   (without --apply: print a summary and a unified diff)
Idempotent: files that already include gx_wgpipe.h are skipped.
"""
import difflib, re, sys

STORE = re.compile(r'\*\s*\(\s*(?:volatile\s+)?(u8|s8|u16|s16|u32|s32|f32)\s*\*\s*\)\s*0xCC008000\s*=\s*([^;]+);')
MERGE_GAP = 3
INCLUDE = '#ifdef TARGET_PC\n#include "revolution/gx_wgpipe.h"\n#endif\n'


def rewrite_line(line):
    def sub(m):
        t, e = m.group(1), m.group(2).strip()
        if t == 'u32' and re.search(r'\w+\s*\[[^\]]+\]$', e):
            return 'SWV_WGP_U32_MEM(%s);' % e
        return 'SWV_WGP_%s(%s);' % ({'s32': 'U32'}.get(t, t.upper()), e)
    return STORE.sub(sub, line)


def process(text):
    if 'revolution/gx_wgpipe.h' in text:
        return text, 0, 0
    lines = text.splitlines(keepends=True)
    hits = [i for i, l in enumerate(lines) if STORE.search(l)]
    if not hits:
        return text, 0, 0
    groups = [[hits[0], hits[0]]]
    for i in hits[1:]:
        gap = lines[groups[-1][1] + 1:i]
        if i - groups[-1][1] - 1 <= MERGE_GAP and not any(g.lstrip().startswith('#') for g in gap):
            groups[-1][1] = i
        else:
            groups.append([i, i])
    out, pos = [], 0
    for a, b in groups:
        out += lines[pos:a]
        orig = lines[a:b + 1]
        out.append('#ifdef TARGET_PC\n')
        out += [rewrite_line(l) for l in orig]
        out.append('#else\n')
        out += orig
        out.append('#endif\n')
        pos = b + 1
    out += lines[pos:]
    res = ''.join(out)
    m = re.search(r'^#include "common\.h"\n', res, re.M)
    if not m:
        raise SystemExit('no #include "common.h" to anchor the gx_wgpipe.h include')
    res = res[:m.end()] + INCLUDE + res[m.end():]
    return res, len(hits), len(groups)


def main():
    apply = '--apply' in sys.argv
    for path in [a for a in sys.argv[1:] if a != '--apply']:
        text = open(path).read()
        new, n, g = process(text)
        print('%s: %d stores in %d blocks' % (path, n, g), file=sys.stderr)
        if new == text:
            continue
        if apply:
            open(path, 'w').write(new)
        else:
            sys.stdout.writelines(difflib.unified_diff(text.splitlines(True), new.splitlines(True), path, path))


if __name__ == '__main__':
    main()
