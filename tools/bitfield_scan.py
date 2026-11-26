#!/usr/bin/env python3
"""Bitfield-order scan: bitfield declarations in the game sources that are not inside a TARGET_PC conditional.

mwcc allocates bitfields from the most significant bit of their storage unit, i386 clang from the least
significant one; the game mixes bitfield and mask access on the same word, so every bitfield group needs a
reversed PC declaration (tools/bitfield_reverse.py). An earlier check only looked at files without any TARGET_PC
block and missed three one-line groups in files that had one (session 8: the SLG grid cell's `visited` bit made
SlgGrid_FindFreeArea fail for every AreaMove; HyEnv state `mode`; the script-process save header).

Usage: bitfield_scan.py DECOMP_DIR      (scans src/ and include/ except the SDK / HBM trees, which the PC build
replaces). Expected: 0 findings.
"""
import glob, os, re, sys

PAT = re.compile(r'\b(?:u32|s32|u16|s16|u8|s8|unsigned int|unsigned short|unsigned char|unsigned long|unsigned|'
                 r'int|long|short|char|BOOL)\s+\w*\s*:\s*\d+\s*;')
SKIP = ('/RVL_SDK/', '/HBM/', '/include/sdk/')


def main():
    root = sys.argv[1]
    n = 0
    for base in ('src', 'include'):
        for f in sorted(glob.glob(os.path.join(root, base, '**', '*'), recursive=True)):
            if not f.endswith(('.c', '.cpp', '.h', '.hpp', '.inc')) or any(s in f for s in SKIP):
                continue
            stack = []
            for i, line in enumerate(open(f, errors='replace'), 1):
                s = line.strip()
                if s.startswith('#if'):
                    stack.append('TARGET_PC' in s)
                elif s.startswith('#endif'):
                    if stack:
                        stack.pop()
                if PAT.search(line) and not any(stack):
                    n += 1
                    print(f'{os.path.relpath(f, root)}:{i}: {s[:160]}')
    print(f'# bitfields outside TARGET_PC conditionals: {n}', file=sys.stderr)
    return 1 if n else 0


if __name__ == '__main__':
    sys.exit(main())
