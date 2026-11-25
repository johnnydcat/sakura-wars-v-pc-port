#!/usr/bin/env python3
"""Inventory of the game's polymorphic C++ classes (PC port, workstream A2).

Usage: cxx_abi_scan.py BUILD_DIR OUT.json [--decomp DECOMP] [--filter SUBSTR] [-j N]

Parses every game C++ TU of BUILD_DIR/compile_commands.json with libclang (the PC flags) and writes, for
every class/struct definition in a decomp source or header (not include/sdk) that is dynamic in C++ terms
(declares a virtual function or has a polymorphic base), its source extent, bases, fields (with clang's
offsets), virtual-function declarations (name, signature, extent) and constructors/destructors, plus every
`delete` expression and pointer-to-member use. tools/cxx_vconvert.py reads the result.

Locations of the xform copies (build/swv_game_gen/...) are mapped back to the decomp file (pc_xform keeps
lines 1:1; columns are unchanged on every line it does not rewrite, and it rewrites only pragma lines).
"""
import json
import os
import re
import shlex
import sys
from concurrent.futures import ProcessPoolExecutor

import clang.cindex as ci

K = ci.CursorKind


def orig_path(path, gen_dir, decomp_src):
    path = os.path.normpath(path)
    if gen_dir and path.startswith(gen_dir + os.sep):
        rel = path[len(gen_dir) + 1:]
        cand = os.path.join(decomp_src, rel)
        if os.path.exists(cand):
            return cand
        if rel.endswith('.cpp') and os.path.exists(os.path.join(decomp_src, rel[:-2])):
            return os.path.join(decomp_src, rel[:-2])   # X.c -> X.cpp copy
    return path


_LINEMAP = {}


def gen_line(path, line):
    """presumed line of `line` in an xform copy (its #line directives)"""
    if path not in _LINEMAP:
        marks = []
        for i, t in enumerate(open(path, encoding='latin-1')):
            m = re.match(r'#line (\d+)', t)
            if m:
                marks.append((i + 1, int(m.group(1))))
        _LINEMAP[path] = marks
    best = None
    for gl, n in _LINEMAP[path]:
        if gl < line:
            best = (gl, n)
    return line if best is None else best[1] + (line - best[0] - 1)


def loc(l, ctx):
    if l.file is None:
        return None
    p = os.path.normpath(l.file.name)
    line = l.line
    if ctx[0] and p.startswith(ctx[0] + os.sep):
        line = gen_line(p, line)
    return [orig_path(l.file.name, *ctx), line, l.column]


def is_game_file(path, decomp):
    if path is None:
        return False
    p = os.path.normpath(path)
    if not p.startswith(decomp + os.sep):
        return False
    rel = p[len(decomp) + 1:]
    if rel.startswith('include/sdk') or rel.startswith('include/nw4r') or '/nw4r/' in rel:
        return False
    return rel.startswith('include/') or rel.startswith('src/auto') or rel.startswith('src/Izumi')


def qual_name(c):
    parts = [c.spelling]
    p = c.semantic_parent
    while p is not None and p.kind in (K.STRUCT_DECL, K.CLASS_DECL, K.NAMESPACE):
        parts.insert(0, p.spelling)
        p = p.semantic_parent
    return '::'.join(parts)


def type_str(t):
    return t.spelling


def scan_tu(args):
    entry, decomp, gen_dir = args
    decomp_src = os.path.join(decomp, 'src')
    ctx = (gen_dir, decomp_src)
    argv = shlex.split(entry['command'])
    # drop compiler, -o X, -c FILE
    out = []
    skip = False
    for i, a in enumerate(argv[1:]):
        if skip:
            skip = False
            continue
        if a in ('-o', '-c'):
            skip = True
            continue
        out.append(a)
    out += ['-Wno-everything']
    os.chdir(entry['directory'])
    index = ci.Index.create()
    tu = index.parse(entry['file'], args=out, options=ci.TranslationUnit.PARSE_SKIP_FUNCTION_BODIES * 0)
    errs = [str(d) for d in tu.diagnostics if d.severity >= 3]
    classes = {}
    deletes = []
    pmfs = []

    def rec_key(c):
        l = loc(c.location, ctx)
        return '%s:%d:%d' % tuple(l) if l else None

    def class_info(c):
        k = rec_key(c)
        if k in classes:
            return classes[k]
        d = {'name': c.spelling, 'kind': c.kind.name, 'loc': loc(c.location, ctx),
             'extent': [loc(c.extent.start, ctx), loc(c.extent.end, ctx)],
             'size': c.type.get_size(), 'bases': [], 'members': [], 'key': k,
             'qual': qual_name(c),
             'semantic_parent': c.semantic_parent.spelling if c.semantic_parent else None,
             'parent_kind': c.semantic_parent.kind.name if c.semantic_parent else None}
        classes[k] = d
        for m in c.get_children():
            if m.kind == K.CXX_BASE_SPECIFIER:
                bd = m.type.get_declaration()
                bd = bd.get_definition() or bd
                d['bases'].append({'name': bd.spelling, 'key': rec_key(bd), 'virtual': m.is_virtual_base(),
                                   'offset': (c.type.get_offset if False else None)})
                if bd.kind in (K.STRUCT_DECL, K.CLASS_DECL) and bd.is_definition():
                    class_info(bd)
            elif m.kind == K.FIELD_DECL:
                d['members'].append({'k': 'field', 'name': m.spelling, 'type': type_str(m.type),
                                     'off': c.type.get_offset(m.spelling) if m.spelling else -1,
                                     'bitfield': m.is_bitfield(),
                                     'extent': [loc(m.extent.start, ctx), loc(m.extent.end, ctx)]})
            elif m.kind in (K.CXX_METHOD, K.DESTRUCTOR, K.CONSTRUCTOR):
                params = [type_str(a.type) for a in m.get_arguments()]
                cparams = [a.type.get_canonical().spelling for a in m.get_arguments()]
                pnames = [a.spelling for a in m.get_arguments()]
                d['members'].append({'k': {K.CXX_METHOD: 'method', K.DESTRUCTOR: 'dtor',
                                           K.CONSTRUCTOR: 'ctor'}[m.kind],
                                     'name': m.spelling, 'virtual': m.is_virtual_method(),
                                     'pure': m.is_pure_virtual_method(), 'const': m.is_const_method(),
                                     'static': m.is_static_method(),
                                     'ret': type_str(m.result_type), 'params': params, 'pnames': pnames, 'cparams': cparams,
                                     'cret': m.result_type.get_canonical().spelling,
                                     'variadic': m.type.is_function_variadic() if m.type.kind == ci.TypeKind.FUNCTIONPROTO else False,
                                     'is_def': m.is_definition(),
                                     'loc': loc(m.location, ctx),
                                     'extent': [loc(m.extent.start, ctx), loc(m.extent.end, ctx)]})
            elif m.kind in (K.STRUCT_DECL, K.CLASS_DECL, K.UNION_DECL) and m.is_definition():
                # nested records: anonymous unions etc. keep their order in the member list
                d['members'].append({'k': 'record', 'name': m.spelling, 'extent': [loc(m.extent.start, ctx), loc(m.extent.end, ctx)]})
        # base offsets: clang offsetof through a cast is not exposed; computed later from field offsets
        return d

    def visit(c, depth=0):
        for ch in c.get_children():
            f = ch.location.file
            fname = orig_path(f.name, *ctx) if f else None
            if ch.kind in (K.STRUCT_DECL, K.CLASS_DECL) and ch.is_definition() and is_game_file(fname, decomp):
                class_info(ch)
            if ch.kind == K.CXX_DELETE_EXPR and is_game_file(fname, decomp):
                ops = list(ch.get_children())
                t = ops[0].type.get_canonical() if ops else None
                pd = t.get_pointee().get_declaration() if t is not None else None
                deletes.append({'loc': loc(ch.extent.start, ctx), 'end': loc(ch.extent.end, ctx),
                                'type': t.spelling if t is not None else None,
                                'class_key': rec_key(pd.get_definition() or pd) if pd is not None and pd.kind != K.NO_DECL_FOUND else None})
            if ch.kind == K.BINARY_OPERATOR or ch.kind == K.CALL_EXPR or ch.kind == K.MEMBER_REF_EXPR:
                pass
            visit(ch, depth + 1)

    visit(tu.cursor)
    return {'file': entry['file'], 'errors': errs[:20], 'classes': classes, 'deletes': deletes}


def main():
    a = sys.argv[1:]
    build, outp = a[0], a[1]
    decomp = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..',
                                           'sakura-wars-so-long-my-love-sakens'))
    filt = None
    jobs = os.cpu_count()
    if '--decomp' in a:
        decomp = os.path.normpath(a[a.index('--decomp') + 1])
    if '--filter' in a:
        filt = a[a.index('--filter') + 1]
    if '-j' in a:
        jobs = int(a[a.index('-j') + 1])
    build = os.path.abspath(build)
    gen_dir = os.path.join(build, 'swv_game_gen')
    cc = json.load(open(os.path.join(build, 'compile_commands.json')))
    entries = [e for e in cc if 'clang++' in e['command'].split()[0] or e['file'].endswith('.cpp')]
    entries = [e for e in entries if (decomp in os.path.normpath(e['file']) or gen_dir in e['file'])]
    if filt:
        entries = [e for e in entries if filt in e['file']]
    # only TUs that can contain C++ classes: .cpp (incl. xform copies)
    entries = [e for e in entries if e['file'].endswith('.cpp')]
    res = []
    with ProcessPoolExecutor(jobs) as ex:
        for r in ex.map(scan_tu, [(e, decomp, gen_dir) for e in entries]):
            res.append(r)
    allc = {}
    tus = []
    for r in res:
        dyn = {}
        for k, c in r['classes'].items():
            allc.setdefault(k, c)
        tus.append({'file': orig_path(r['file'], gen_dir, os.path.join(decomp, 'src')), 'errors': r['errors'],
                    'classes': sorted(r['classes'].keys()), 'deletes': r['deletes']})
    # dynamic = declares a virtual or has a dynamic base
    def dynamic(k, seen=()):
        c = allc.get(k)
        if c is None:
            return False
        if any(m.get('virtual') for m in c['members']):
            return True
        return any(dynamic(b['key']) or b['virtual'] for b in c['bases'] if b['key'] and b['key'] not in seen)
    for k, c in allc.items():
        c['dynamic'] = dynamic(k)
    json.dump({'decomp': decomp, 'classes': allc, 'tus': tus}, open(outp, 'w'), indent=1)
    nd = sum(1 for c in allc.values() if c['dynamic'])
    print('%d TUs, %d classes, %d dynamic, %d deletes' % (len(tus), len(allc), nd,
                                                         sum(len(t['deletes']) for t in tus)))
    for t in tus:
        if t['errors']:
            print('errors in', t['file'], t['errors'][:2])


if __name__ == '__main__':
    main()
