#!/usr/bin/env python3
"""Big-endian structured data emitted as u8[] in the decomp (platform_spec.md section 8, "typed re-emission").

The decomp keeps some initialised data as byte arrays in the PPC's memory order (`u8 lbl_803B3560[96] = {0, 0, 0, 1,
2, 128, ...}`) that the code reads as u32/u16/f32 fields. On the PC those multi-byte reads see the bytes reversed. This
tool rewrites each listed array's definition as

    #ifdef TARGET_PC
    <same declaration, bytes reversed within each field>
    #else
    <original line>
    #endif

so the matching build is unchanged. Layouts (per array) are lists of field widths, `N*K` repeats, a trailing `4*`
fills the rest with words. Idempotent (an array already inside such a block is skipped).

Usage: be_tables.py DECOMP_DIR [--apply]       (the table list is tools/be_tables.txt)
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))


def parse_layout(spec, n):
    out = []
    for tok in spec.split():
        if '*' in tok:
            w, k = tok.split('*')
            w = int(w)
            if k == '':
                while sum(out) + w <= n:
                    out.append(w)
            else:
                out += [w] * int(k)
        else:
            out.append(int(tok))
    if sum(out) != n:
        raise SystemExit('layout %r covers %d of %d bytes' % (spec, sum(out), n))
    return out


def main():
    decomp = sys.argv[1]
    apply = '--apply' in sys.argv
    rows = []
    for l in open(os.path.join(HERE, 'be_tables.txt')):
        l = l.split('#', 1)[0].strip()
        if l:
            f, name, layout = l.split(None, 2)
            rows.append((f, name, layout))
    for f, name, layout in rows:
        p = os.path.join(decomp, 'src', f)
        s = open(p).read()
        m = re.search(r'^([^\n]*\bu8\s+' + re.escape(name) + r'\s*\[\s*\w*\s*\]\s*=\s*\{)([^}]*)(\};[^\n]*)$', s, re.M)
        if not m:
            print('NOT FOUND', f, name)
            continue
        before = s[:m.start()].rstrip('\n').split('\n')
        if '(tools/be_tables.py)' in m.group(0) or (before and before[-1].strip() == '#else'):
            print('already', f, name)
            continue
        vals = [v.strip() for v in m.group(2).split(',') if v.strip()]
        fields = parse_layout(layout, len(vals))
        out, k = [], 0
        for w in fields:
            out += list(reversed(vals[k:k + w]))
            k += w
        pc = m.group(1) + ' ' + ', '.join(out) + ' ' + m.group(3) + ' /* PC: fields byte-reversed (tools/be_tables.py) */'
        print('%s %s: %d bytes, %d fields' % (f, name, len(vals), len(fields)))
        if apply:
            s = s[:m.start()] + '#ifdef TARGET_PC\n' + pc + '\n#else\n' + m.group(0) + '\n#endif' + s[m.end():]
            open(p, 'w').write(s)


if __name__ == '__main__':
    main()
