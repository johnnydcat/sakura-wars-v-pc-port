#!/usr/bin/env python3
"""Find declarations in the game TUs that give a function fewer (or more) parameters than its definition.

Usage: proto_mismatch.py DECOMP_DIR [--all | --calls]

--calls: list call sites (as the PC build sees them) that pass fewer arguments than the definition takes.

mwcc let a local prototype (`void mwPlyPause(s32);` inside a function body) disagree with the real definition in
another TU; on PPC a dropped argument still arrived in its register (r3..r10 / f1..f8), on x86 the callee reads
stack garbage. This scans every definition `T name(params) {` in DECOMP/src (game, SDK, CRI, ... sources: the
authority for parameter counts) and every declaration `T name(params);` in the game TUs (src/auto, src/auto_data,
src/Izumi), and reports declarations whose parameter count differs from the definition's. Declarations inside
`#ifdef TARGET_PC ... #else` branches already fixed for the PC are skipped when an equal PC declaration exists.
Unprototyped `()` declarations are reported separately with --all (they are not checked by the compiler either).
"""
import collections
import glob
import os
import re
import sys

IDENT = r'[A-Za-z_]\w*'
# return type + name + (params), definitions end with `{`, declarations with `;`
SIG = re.compile(r'(?<![\w.>])(' + IDENT + r')\s*\(([^()]*(?:\([^()]*\)[^()]*)*)\)\s*(\{|;)')
KEYWORDS = {'if', 'while', 'for', 'switch', 'return', 'sizeof', 'case', 'do', 'else', 'goto', 'defined',
            'M2C_FIELD', 'M2C_ERROR', 'PC_CAST', '__attribute__', '__declspec', 'asm', '__asm', 'static_assert',
            '_Static_assert', 'offsetof', 'operator'}


def strip_comments(s):
    s = re.sub(r'/\*.*?\*/', lambda m: ' ' * len(m.group()) if '\n' not in m.group()
               else '\n' * m.group().count('\n'), s, flags=re.S)
    s = re.sub(r'//[^\n]*', '', s)
    s = re.sub(r'"(?:\\.|[^"\\\n])*"', '""', s)
    return s


def pc_view(s):
    """Drop the mwcc-only `#else` branches of `#ifdef TARGET_PC` blocks (keep what the PC build sees)."""
    out = []
    stack = []  # entries: 'pc' (inside #ifdef TARGET_PC), 'cw' (inside its #else), 'other'
    for line in s.split('\n'):
        t = line.strip()
        if re.match(r'#\s*if(def)?\s+(defined\s*\(?\s*)?TARGET_PC\b', t):
            stack.append('pc'); out.append(''); continue
        if re.match(r'#\s*ifndef\s+TARGET_PC\b', t):
            stack.append('cw'); out.append(''); continue
        if re.match(r'#\s*if', t):
            stack.append('other'); out.append(line); continue
        if re.match(r'#\s*else', t) and stack:
            if stack[-1] in ('pc', 'cw'):
                stack[-1] = 'cw' if stack[-1] == 'pc' else 'pc'
                out.append(''); continue
            out.append(line); continue
        if re.match(r'#\s*endif', t) and stack:
            k = stack.pop()
            out.append('' if k in ('pc', 'cw') else line); continue
        out.append('' if 'cw' in stack else line)
    return '\n'.join(out)


def nparams(p):
    p = p.strip()
    if p == '' or p == 'void':
        return None if p == '' else 0
    if '...' in p:
        return '...'
    depth = 0
    n = 1
    for c in p:
        if c in '(<[':
            depth += 1
        elif c in ')>]':
            depth -= 1
        elif c == ',' and depth == 0:
            n += 1
    return n


def scan(path):
    s = pc_view(strip_comments(open(path, encoding='utf-8', errors='replace').read()))
    for m in SIG.finditer(s):
        name, params, end = m.groups()
        if name in KEYWORDS:
            continue
        # must look like a declaration: preceded by a type token on the same statement
        pre = s[max(0, m.start() - 120):m.start()]
        pre = pre.split(';')[-1].split('{')[-1].split('}')[-1]
        toks = pre.strip()
        if not re.search(r'[\w*]$', toks):
            continue
        if not toks or toks.endswith(('=', '(', ',', 'return', '?', ':', '&&', '||', '+', '-', '!', '|', '&')):
            continue
        if re.search(r'\b(return|case|goto|else|do)\s*$', toks):
            continue
        line = s.count('\n', 0, m.start()) + 1
        yield name, nparams(params), end, line, params.strip()


def main():
    decomp = sys.argv[1]
    show_unproto = '--all' in sys.argv
    src = os.path.join(decomp, 'src')
    defs = collections.defaultdict(set)
    def_loc = {}
    for f in glob.glob(src + '/**/*.c', recursive=True) + glob.glob(src + '/**/*.cpp', recursive=True):
        for name, n, end, line, params in scan(f):
            if end == '{' and n is not None:
                defs[name].add(n)
                def_loc.setdefault(name, '%s:%d' % (os.path.relpath(f, decomp), line))
    bad = []
    unproto = []
    for d in ('auto', 'auto_data', 'Izumi'):
        for f in sorted(glob.glob('%s/%s/*.c*' % (src, d))):
            for name, n, end, line, params in scan(f):
                if end != ';' or name not in defs or len(defs[name]) != 1:
                    continue
                want = next(iter(defs[name]))
                rel = os.path.relpath(f, decomp)
                if n is None:
                    if show_unproto:
                        unproto.append((rel, line, name, want))
                    continue
                if n != want and '...' not in (n, want):
                    bad.append((rel, line, name, n, want, params, def_loc[name]))
    fewer = [b for b in bad if b[3] < b[4]]
    more = [b for b in bad if b[3] > b[4]]
    print('# declarations with FEWER parameters than the definition (dropped register-passed args): %d' % len(fewer))
    for b in fewer:
        print('%s:%d  %s(%s)  declares %d, defined with %d at %s' % (b[0], b[1], b[2], b[5], b[3], b[4], b[6]))
    print('\n# declarations with MORE parameters than the definition: %d' % len(more))
    for b in more:
        print('%s:%d  %s(%s)  declares %d, defined with %d at %s' % (b[0], b[1], b[2], b[5], b[3], b[4], b[6]))
    if show_unproto:
        print('\n# unprototyped () declarations of functions that take parameters: %d' % len(unproto))
        for u in unproto:
            print('%s:%d  %s()  defined with %d' % u)




# ---- call-site check -------------------------------------------------------------------------------------------
def split_args(s, i):
    """s[i] == '(' -> (list of top-level args, index after ')')"""
    depth, start, args = 0, i + 1, []
    k = i
    while k < len(s):
        c = s[k]
        if c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
            if depth == 0:
                a = s[start:k].strip()
                if a or args:
                    args.append(a)
                return args, k + 1
        elif c == ',' and depth == 1:
            args.append(s[start:k].strip())
            start = k + 1
        k += 1
    return None, len(s)


def calls_main(decomp):
    src = os.path.join(decomp, 'src')
    defs = collections.defaultdict(set)
    for f in glob.glob(src + '/**/*.c', recursive=True) + glob.glob(src + '/**/*.cpp', recursive=True):
        for name, n, end, line, params in scan(f):
            if end == '{' and n is not None:
                defs[name].add(n)
    call = re.compile(r'(?<![\w.>])(' + IDENT + r')\s*\(')
    rows = []
    for d in ('auto', 'auto_data', 'Izumi'):
        for f in sorted(glob.glob('%s/%s/*.c*' % (src, d))):
            s = pc_view(strip_comments(open(f, encoding='utf-8', errors='replace').read()))
            for m in call.finditer(s):
                name = m.group(1)
                if name in KEYWORDS or name not in defs or len(defs[name]) != 1:
                    continue
                want = next(iter(defs[name]))
                if want == '...':
                    continue
                pre = s[max(0, m.start() - 80):m.start()].split(';')[-1].split('{')[-1].split('}')[-1].strip()
                # skip declarations / definitions: preceded by a type-ish token
                if re.search(r'[A-Za-z_]\w*[\s*]*$', pre) and not re.search(r'\b(return|else|case|do)[\s*]*$', pre):
                    continue        # a declaration `T name(` / `T *name(` (or `a * f(x)`, rare)
                args, end = split_args(s, m.end() - 1)
                if args is None:
                    continue
                if len(args) < want:
                    line = s.count('\n', 0, m.start()) + 1
                    rows.append((os.path.relpath(f, decomp), line, name, len(args), want))
    for r in rows:
        print('%s:%d  %s() called with %d args, defined with %d' % r)
    print('# calls with fewer arguments than the definition: %d (in %d files, %d functions)' % (
        len(rows), len(set(r[0] for r in rows)), len(set(r[2] for r in rows))))


if __name__ == '__main__':
    if '--calls' in sys.argv:
        calls_main(sys.argv[1])
    else:
        main()
