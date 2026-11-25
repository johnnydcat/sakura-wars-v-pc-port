#!/usr/bin/env python3
"""Signatures (i386 argument classes) of the functions the decomp's library sources define (PC port, A2).

Usage: sdk_sigs.py DECOMP OUT.json [-j N]

Parses src/RVL_SDK, src/MSL_C, src/CRI, src/HBM, src/Runtime.PPCEABI.H and src/MetroTRK with libclang (tolerant of
the CodeWarrior asm/pragma constructs it cannot compile) and writes {name: [param classes, variadic, return class,
file]} for every C function definition. The classes are tools/abi_check.py's: w (4-byte int/pointer), f (float),
d (double), q (64-bit int), agg (struct by value), v (void return). abi_check.py --defs OUT.json then checks the
game's calls into the SDK/runtime/middleware against these real (Wii) definitions, in addition to the PC platform
layer's definitions (--platform).
"""
import json
import os
import re
import shlex
import sys
from concurrent.futures import ProcessPoolExecutor

import clang.cindex as ci

DIRS = ['RVL_SDK', 'MSL_C', 'CRI', 'HBM', 'Runtime.PPCEABI.H', 'MetroTRK']
K = ci.CursorKind
T = ci.TypeKind


def tcls(t, ret=False):
    t = t.get_canonical()
    k = t.kind
    if k == T.VOID:
        return 'v'
    if k == T.FLOAT:
        return 'f'
    if k in (T.DOUBLE, T.LONGDOUBLE):
        return 'd'
    if k in (T.LONGLONG, T.ULONGLONG):
        return 'q'
    if k in (T.RECORD, T.ELABORATED):
        return 'agg'
    return 'w'


def ninja_flags(decomp):
    """{src path: (include dirs, defines)} from the decomp's build.ninja (its mwcc -i / -D flags)"""
    txt = open(os.path.join(decomp, 'build.ninja')).read().replace('$\n', '')
    res = {}
    for m in re.finditer(r'^build (\S+\.o): (mwcc\w*)\s+(\S+)[^\n]*\n((?:  [^\n]*\n)*)', txt, re.M):
        cf = dict(re.findall(r'^  (\w+) = (.*)$', m.group(4), re.M)).get('cflags', '')
        toks = shlex.split(cf)
        inc = [os.path.join(decomp, toks[i + 1]) for i, t in enumerate(toks) if t in ('-i', '-I', '-ir') and i + 1 < len(toks)]
        dfs = [t for t in toks if t.startswith('-D')]
        res[os.path.join(decomp, m.group(3))] = (inc, dfs)
    return res


def scan(args):
    path, decomp, flags = args
    idx = ci.Index.create()
    inc, dfs = flags
    opts = ['-m32', '-xc++' if path.endswith('.cpp') else '-xc', '-std=gnu99' if path.endswith('.c') else '-std=gnu++17',
            '-I', os.path.dirname(path)] + ['-I' + i for i in inc] + dfs + [
            '-D__MWERKS__=0x4302', '-Dasm=__asm__', '-w', '-ferror-limit=0', '-nostdinc']
    try:
        tu = idx.parse(path, args=opts)
    except ci.TranslationUnitLoadError:
        return {}
    out = {}
    for c in tu.cursor.walk_preorder():
        if c.kind == K.FUNCTION_DECL and c.is_definition() and c.location.file and \
                os.path.samefile(c.location.file.name, path):
            ft = c.type
            if ft.kind == T.FUNCTIONPROTO:
                ps = [tcls(a) for a in ft.argument_types()]
                va = ft.is_function_variadic()
            else:
                ps, va = [], True   # unprototyped (K&R): unknown
            name = c.mangled_name if path.endswith('.cpp') and c.linkage == ci.LinkageKind.EXTERNAL else c.spelling
            out[c.spelling] = [ps, va, tcls(c.result_type), os.path.relpath(path, decomp)]
    return out


def main():
    decomp, outp = sys.argv[1], sys.argv[2]
    jobs = int(sys.argv[sys.argv.index('-j') + 1]) if '-j' in sys.argv else os.cpu_count()
    files = []
    for d in DIRS:
        for root, _, fs in os.walk(os.path.join(decomp, 'src', d)):
            files += [os.path.join(root, f) for f in fs if f.endswith(('.c', '.cpp'))]
    res = {}
    nf = ninja_flags(decomp)
    with ProcessPoolExecutor(jobs) as ex:
        for r in ex.map(scan, [(f, decomp, nf.get(f, ([os.path.join(decomp, 'include')], []))) for f in sorted(files)]):
            res.update(r)
    json.dump(res, open(outp, 'w'), indent=0)
    print('%d functions from %d files' % (len(res), len(files)))


if __name__ == '__main__':
    main()
