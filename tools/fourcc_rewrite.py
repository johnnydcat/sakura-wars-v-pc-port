#!/usr/bin/env python3
"""Wrap FourCC constants compared with natively loaded words in SWV_FOURCC(...) (DECOMP/include/common.h).

Usage: fourcc_rewrite.py [--apply] [--list] FILE...

A FourCC is a 32-bit constant whose four bytes are ASCII [A-Z0-9 _] with at least two letters, written as hex
(0x41425253) or as a multi-character literal ('ABRS'). Only `==` / `!=` operands and `case` labels are rewritten:
there the other side is a word loaded natively from the little-endian data, which on the big-endian Wii equals the
constant as written and on the PC equals it byte-reversed. SWV_FOURCC(c) expands to exactly `c` for mwcc.
Also rewritten: constants on a line that byte-reverses them with `__lwbrx` or a `Swap*()` helper (`t = 'SLHB';
k = __lwbrx(&t, 0);`, `SwapTag('SLHB')`): on the Wii that yields the little-endian view of the tag, which the PC
(where __lwbrx is a plain load) gets from SWV_FOURCC. Constants passed as arguments or stored into tables (compared later inside a helper) are listed with --list for
review but not rewritten. Comments, already wrapped constants and the mwcc-only #else branches are skipped.
"""
import re
import sys

TOK = re.compile(r"(?<![\w'])(0x[0-9A-Fa-f]{8})(?!\w)|('[A-Za-z0-9 _]{4}')")


def magic(tok):
    if tok.startswith("'"):
        return tok[1:5]
    b = int(tok, 16).to_bytes(4, 'big')
    if all(0x30 <= c <= 0x39 or 0x41 <= c <= 0x5A or c in (0x20, 0x5F) for c in b) and \
            sum(0x41 <= c <= 0x5A for c in b) >= 2:
        return b.decode()
    return None


def process(text):
    lines = text.split('\n')
    stack = []
    out, edits, others = [], [], []
    in_comment = False
    for n, line in enumerate(lines, 1):
        t = line.strip()
        if re.match(r'#\s*if(def)?\s+(defined\s*\(?\s*)?TARGET_PC\b', t):
            stack.append('pc')
        elif re.match(r'#\s*ifndef\s+TARGET_PC\b', t):
            stack.append('cw')
        elif re.match(r'#\s*if', t):
            stack.append('other')
        elif re.match(r'#\s*else', t) and stack and stack[-1] in ('pc', 'cw'):
            stack[-1] = 'cw' if stack[-1] == 'pc' else 'pc'
        elif re.match(r'#\s*endif', t) and stack:
            stack.pop()
        # blank out comments (keeping positions) to find code tokens
        code = list(line)
        i = 0
        while i < len(line):
            if in_comment:
                if line.startswith('*/', i):
                    code[i] = code[i + 1] = ' '
                    in_comment = False
                    i += 2
                    continue
                code[i] = ' '
                i += 1
                continue
            if line.startswith('/*', i):
                in_comment = True
                code[i] = code[i + 1] = ' '
                i += 2
                continue
            if line.startswith('//', i):
                for k in range(i, len(line)):
                    code[k] = ' '
                break
            if line[i] == '"':
                k = i + 1
                while k < len(line) and line[k] != '"':
                    k += 2 if line[k] == '\\' else 1
                for j in range(i, min(k + 1, len(line))):
                    code[j] = ' '
                i = k + 1
                continue
            i += 1
        code = ''.join(code)
        reps = []
        if 'cw' not in stack and not t.startswith('#'):
            for m in TOK.finditer(code):
                tok = m.group(1) or m.group(2)
                if not magic(tok) or re.search(r'SWV_FOURCC\s*\(\s*$', code[:m.start()]):
                    continue
                pre, post = code[:m.start()].rstrip(), code[m.end():].lstrip()
                if re.search(r'(==|!=)$', pre) or post.startswith(('==', '!=')) or re.search(r'\bcase$', pre) or \
                        re.search(r'__lwbrx|\bSwap\w*\s*\(', code):
                    reps.append((m.start(), m.end(), tok))
                else:
                    others.append((n, tok, line.strip()))
        for a, b, tok in reversed(reps):
            line = line[:a] + 'SWV_FOURCC(%s)' % tok + line[b:]
            edits.append((n, tok))
        out.append(line)
    return '\n'.join(out), edits, others


def main():
    apply = '--apply' in sys.argv
    lst = '--list' in sys.argv
    total = total_other = 0
    for f in [a for a in sys.argv[1:] if not a.startswith('--')]:
        text = open(f, encoding='utf-8', errors='surrogateescape').read()
        new, edits, others = process(text)
        total += len(edits)
        total_other += len(others)
        if edits:
            print('%s: %d' % (f, len(edits)))
        if lst:
            for n, tok, l in others:
                print('  review %s:%d %s | %s' % (f, n, tok, l[:140]))
        if apply and edits:
            open(f, 'w', encoding='utf-8', errors='surrogateescape').write(new)
    print('total wrapped', total, '; not rewritten (args/stores, review)', total_other)


if __name__ == '__main__':
    main()
