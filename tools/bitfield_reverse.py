#!/usr/bin/env python3
"""Bitfield order (platform_spec section 8 / compat_notes section 5): mwcc allocates bitfields from the most
significant bit of their storage unit, x86 compilers from the least significant one. The game mixes bitfield and
mask access on the same words (`f.busy = 1` vs `f4 & 0x80000000`) and the words hold the same numeric value on both
platforms, so on the PC every bitfield group gets its fields declared in reverse order (with explicit padding for a
partly used unit), which puts each field at the bit mwcc gives it:

    #ifdef TARGET_PC
    <fields reversed per storage unit>
    #else
    <original>
    #endif

Usage: bitfield_reverse.py FILE... [--apply]     Idempotent: groups already inside #ifdef/#else are skipped.
"""
import re, sys

UNIT = {'u32': 32, 's32': 32, 'u16': 16, 's16': 16, 'u8': 8, 's8': 8, 'unsigned int': 32, 'int': 32,
        'unsigned': 32, 'unsigned short': 16, 'unsigned char': 8, 'BOOL': 32}
FIELD = re.compile(r'^(\s*)((?:volatile\s+)?(u32|s32|u16|s16|u8|s8|unsigned int|unsigned short|unsigned char|unsigned|int|BOOL))\s+(\w*)\s*:\s*(\d+)\s*;(.*)$')
INLINE = re.compile(r'((?:volatile\s+)?(?:u32|s32|u16|s16|u8|s8|unsigned int|unsigned|int))\s+(\w*)\s*:\s*(\d+)\s*;')


def reverse_fields(fields):
    """fields: [(type, name, width, rest)] all of one unit type -> reversed list per storage unit (with padding)."""
    unit = UNIT[re.sub(r'volatile\s+', '', fields[0][0])]
    units, cur, used = [], [], 0
    for f in fields:
        w = int(f[2])
        if used + w > unit:
            units.append((cur, used))
            cur, used = [], 0
        cur.append(f)
        used += w
    units.append((cur, used))
    out = []
    for fs, used in units:
        if used < unit:
            out.append((fs[0][0], '', str(unit - used), ' /* PC: unused low bits */'))
        out += list(reversed(fs))
    return out


def process(path, apply):
    L = open(path).read().split('\n')
    out, i, n = [], 0, 0
    depth_pc = []  # stack of preprocessor context: True if inside TARGET_PC-related block
    while i < len(L):
        line = L[i]
        s = line.strip()
        if s.startswith('#if'):
            depth_pc.append('TARGET_PC' in s)
        elif s.startswith('#endif') and depth_pc:
            depth_pc.pop()
        inpc = any(depth_pc)
        m = FIELD.match(line)
        if m and not inpc:
            j, grp = i, []
            while j < len(L):
                mm = FIELD.match(L[j])
                if not mm or re.sub(r'volatile\s+', '', mm.group(3)) != re.sub(r'volatile\s+', '', m.group(3)):
                    break
                grp.append((mm.group(2), mm.group(4), mm.group(5), mm.group(6)))
                j += 1
            if len(grp) >= 1 and not (len(grp) == 1 and int(grp[0][2]) == UNIT[m.group(3)]):
                ind = m.group(1)
                rev = reverse_fields(grp)
                out.append('#ifdef TARGET_PC /* bitfields: mwcc order is MSB-first (tools/bitfield_reverse.py) */')
                out += ['%s%s %s : %s;%s' % (ind, t, nm, w, rest) for t, nm, w, rest in rev]
                out.append('#else')
                out += L[i:j]
                out.append('#endif')
                n += 1
                i = j
                continue
        # one-line struct with bitfields
        if not inpc and line.count(':') >= 2 and INLINE.search(line) and '{' in line and '}' in line and not s.startswith('//'):
            body = line[line.index('{') + 1:line.rindex('}')]
            fl = INLINE.findall(body)
            if len(fl) >= 2 and INLINE.sub('', body).strip() == '':
                rev = reverse_fields([(t, nm, w, '') for t, nm, w in fl])
                pc = line[:line.index('{') + 1] + ' ' + ' '.join('%s %s : %s;' % (t, nm, w) for t, nm, w, _ in rev) + ' ' + line[line.rindex('}'):]
                out += ['#ifdef TARGET_PC /* bitfields: mwcc order is MSB-first (tools/bitfield_reverse.py) */', pc, '#else', line, '#endif']
                n += 1
                i += 1
                continue
        out.append(line)
        i += 1
    if n:
        print('%s: %d bitfield groups' % (path, n))
        if apply:
            open(path, 'w').write('\n'.join(out))


if __name__ == '__main__':
    apply = '--apply' in sys.argv
    for p in sys.argv[1:]:
        if p != '--apply':
            process(p, apply)
