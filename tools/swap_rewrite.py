#!/usr/bin/env python3
"""Wrap the open-coded 32-bit byte swaps of the decomp's game TUs in SWV_SWAP32(x, expr).

Usage: swap_rewrite.py [--apply] FILE...

The Wii code byte-reverses the little-endian (PS2) disc data with shift idioms such as
    ((x >> 24) | ((x >> 8) & 0xFF00)) | ((x << 24) | ((x << 8) & 0xFF0000))
On the little-endian PC the data is already native, so each such swap must be the identity.
`SWV_SWAP32(x, expr)` (DECOMP/include/common.h) expands to `(x)` on PC and to exactly `expr` -- the original
tokens -- for mwcc, so the matching build is unchanged.

Recognised: any `|`-combination (any grouping/parentheses) of the four terms
    x>>24 [&0xFF]   (x>>8)&0xFF00   x<<24 [&0xFF000000]   (x<<8)&0xFF0000
with the same operand x (an identifier / member / index chain, optionally cast, or `(x)` in a macro body).
Matching is done on a whitespace-free copy of the text and mapped back to the original span.
Without --apply only reports. Already wrapped swaps and the #else branches of TARGET_PC blocks are skipped.
"""
import re
import sys

CAST = r'(?:\((?:u32|s32|unsignedint|unsignedlong|int|long|u16)\))?'
OPERAND = (r'(?:' + CAST + r'(?:[A-Za-z_]\w*(?:(?:->|\.)\w+|\[[^\[\]]*\])*|\([A-Za-z_]\w*\)|\(\*[A-Za-z_]\w*\)))')
# one term: opening parens, operand (backref), shift, closing parens, optional mask
PRE = r'(?:&0x[0-9A-Fa-f]+\)*)?'
TERM_FIRST = r'(?P<t1>\(*(?P<o>' + OPERAND + r')' + PRE + r'(?:>>|<<)(?:24|8)\)*(?:&0x[0-9A-Fa-f]+\)*)?)'
TERM = r'(\(*(?P=o)' + PRE + r'(?:>>|<<)(?:24|8)\)*(?:&0x[0-9A-Fa-f]+\)*)?)'
SWAP = re.compile(r'\(*' + TERM_FIRST + r'\|' + TERM + r'\|' + TERM + r'\|' + TERM + r'\)*')
TERM_PARTS = re.compile(r'(?:&0x([0-9A-Fa-f]+)\)*)?(>>|<<)(24|8)\)*(?:&0x([0-9A-Fa-f]+))?')

# (shift, amount) -> allowed (pre-shift mask, post-shift mask)
WANT = {('>>', 24): {(None, None), (None, 0xFF), (0xFF000000, None)},
        ('>>', 8): {(None, 0xFF00), (0xFF0000, None)},
        ('<<', 24): {(None, None), (None, 0xFF000000), (0xFF, None)},
        ('<<', 8): {(None, 0xFF0000), (0xFF00, None)}}


def compact(text):
    chars, index = [], []
    for i, c in enumerate(text):
        if not c.isspace():
            chars.append(c)
            index.append(i)
    return ''.join(chars), index


def valid(terms):
    seen = set()
    for t in terms:
        m = TERM_PARTS.search(t)
        if not m:
            return False
        key = (m.group(2), int(m.group(3)))
        masks = (int(m.group(1), 16) if m.group(1) else None, int(m.group(4), 16) if m.group(4) else None)
        if key not in WANT or masks not in WANT[key] or key in seen:
            return False
        seen.add(key)
    return len(seen) == 4


def balance(s, a, b):
    """Shrink [a,b) of compact string s to a balanced parenthesised expression."""
    while True:
        seg = s[a:b]
        depth, mind = 0, 0
        for c in seg:
            if c == '(':
                depth += 1
            elif c == ')':
                depth -= 1
                mind = min(mind, depth)
        if mind < 0:              # unmatched ')' -> drop from the end
            if s[b - 1] == ')':
                b -= 1
                continue
            return None
        if depth > 0:             # unmatched '(' -> drop from the start
            if s[a] == '(':
                a += 1
                continue
            return None
        return a, b


def strip_parens(x):
    while x.startswith('(') and x.endswith(')'):
        inner = x[1:-1]
        d = 0
        ok = True
        for c in inner:
            d += c == '('
            d -= c == ')'
            if d < 0:
                ok = False
                break
        if not ok or d:
            break
        x = inner
    return x


def masked_regions(text):
    """Character ranges that must not be rewritten: CW-only branches, comments, already wrapped swaps."""
    regions = []
    for m in re.finditer(r'/\*.*?\*/|//[^\n]*', text, re.S):
        regions.append((m.start(), m.end()))
    for m in re.finditer(r'SWV_SWAP32\s*\(', text):
        k, d = m.end(), 1
        while k < len(text) and d:
            d += {'(': 1, ')': -1}.get(text[k], 0)
            k += 1
        regions.append((m.start(), k))
    # #else branch of #ifdef TARGET_PC, and #ifndef TARGET_PC blocks
    lines = text.split('\n')
    pos = 0
    stack = []
    start = None
    for line in lines:
        t = line.strip()
        if re.match(r'#\s*if(def)?\s+(defined\s*\(?\s*)?TARGET_PC\b', t):
            stack.append(['pc', None])
        elif re.match(r'#\s*ifndef\s+TARGET_PC\b', t):
            stack.append(['cw', pos])
        elif re.match(r'#\s*if', t):
            stack.append(['other', None])
        elif re.match(r'#\s*else', t) and stack and stack[-1][0] == 'pc':
            stack[-1] = ['cw', pos]
        elif re.match(r'#\s*endif', t) and stack:
            k, s0 = stack.pop()
            if k == 'cw':
                regions.append((s0, pos))
        pos += len(line) + 1
    return regions


def rewrite(text):
    s, index = compact(text)
    masked = masked_regions(text)

    def is_masked(i):
        return any(a <= i < b for a, b in masked)

    edits = []
    pos = 0
    while True:
        m = SWAP.search(s, pos)
        if not m:
            break
        terms = [m.group('t1')] + [m.group(k) for k in (3, 4, 5)]
        r = balance(s, m.start(), m.end())
        if not valid(terms) or r is None:
            pos = m.start() + 1
            continue
        a, b = r
        # a '(' right after an identifier is a call's (or macro's) parenthesis, not part of the swap
        while a > 0 and s[a] == '(' and re.match(r'\w', s[a - 1]) and \
                not re.search(r'\b(return|case|sizeof)$', s[max(0, a - 7):a]):
            r = balance(s, a + 1, b - 1) if s[b - 1] == ')' else None
            if r is None:
                break
            a, b = r
        if a > 0 and s[a] == '(' and re.match(r'\w', s[a - 1]) and \
                not re.search(r'\b(return|case|sizeof)$', s[max(0, a - 7):a]):
            pos = m.start() + 1
            continue
        start, end = index[a], index[b - 1] + 1
        if is_masked(start):
            pos = b
            continue
        operand = strip_parens(m.group('o'))
        # take the operand's original spelling from the text of the first term
        orig = text[start:end]
        if operand.count('(') != operand.count(')'):
            pos = m.start() + 1
            continue
        edits.append((start, end, operand, orig))
        pos = b
    out = text
    for start, end, operand, orig in reversed(edits):
        # re-derive the operand's original spelling (with its whitespace) from the swap text
        op_txt = operand_text(orig, operand)
        sep = ' ' if start > 0 and re.match(r'\w', out[start - 1]) else ''
        out = out[:start] + sep + 'SWV_SWAP32(%s, %s)' % (op_txt, orig) + out[end:]
    return out, edits


def operand_text(orig, operand_compact):
    """Find the operand inside the original swap text, allowing arbitrary whitespace between its characters."""
    pat = r'\s*'.join(re.escape(c) for c in operand_compact)
    m = re.search(pat, orig)
    return m.group(0) if m else operand_compact


def main():
    apply = '--apply' in sys.argv
    total = 0
    for f in [a for a in sys.argv[1:] if not a.startswith('--')]:
        text = open(f, encoding='utf-8', errors='surrogateescape').read()
        new, edits = rewrite(text)
        if edits:
            total += len(edits)
            print('%s: %d' % (f, len(edits)))
            if apply:
                open(f, 'w', encoding='utf-8', errors='surrogateescape').write(new)
    print('total', total)


if __name__ == '__main__':
    main()
