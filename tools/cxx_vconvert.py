#!/usr/bin/env python3
"""mwcc C++ object model for the PC build (PC port, workstream A2): vtable placement and virtual dispatch.

mwcc (CodeWarrior for Wii 1.0, -RTTI off) differs from the Itanium ABI clang uses:
  * vptr: a class without a polymorphic first base gets its vptr where its first virtual function is declared
    (after the data members declared before it, after all bases), not at offset 0. A class whose first base is
    polymorphic shares that base's vptr.
  * vtable: {0, 0, slot0, slot1, ...}; the vptr points at the array start, slot k at +8+4k. The vtable "block" of a
    class is its primary base's block (or the 8-byte header), then the blocks of its other polymorphic bases (the
    secondary vtables, reached through those bases' own vptrs), then one slot per virtual declared in the class
    that does not override a slot of the primary block, in declaration order. So an override of a secondary-base
    virtual gets a new primary slot, after the secondary blocks (calls through the derived class use it).
  * one destructor slot (the deleting destructor `dtor(this, s32 flag)`; `delete p` calls it with flag 1).
Verified with test compiles and, for every converted class, by `probe` below (layout and the vptr offset / slot /
this adjustment of every virtual call, read from mwcc's own code).

The PC build therefore uses no C++ `virtual` for the game's classes. Each run of virtual declarations becomes
    #ifdef TARGET_PC
        void *swv_vt_<Class>;                    (only in the class that introduces the vptr, at mwcc's place)
        R name(T0 a0) { return SWV_VFN(swv_vt_<Intro>, 0x<slot>, R (*)(void *, T0))((void *)this, a0); }
    #else
        <the original declarations>
    #endif
and `delete p` becomes `SWV_VDELETE(p)` (mwcc: `delete (p)`; PC: `p->swv_vdtor(1)` through the vtable). Inherited
methods dispatch through the base's inline member with C++'s static this-adjustment, as mwcc does.

Usage:
  cxx_vconvert.py model SCAN.json [--dump]          print the model (vptr offsets, slots) and problems
  cxx_vconvert.py probe SCAN.json OUT.json [-j N]   verify the model against mwcc (compiles probe TUs)
  cxx_vconvert.py asserts SCAN.json PROBE.json OUT.cpp [--extra FILE]
                                                    static_asserts for the classes in decomp headers (mwcc numbers);
                                                    --extra: a hand-written .inc next to OUT that it #includes
  cxx_vconvert.py apply SCAN.json [--dry-run]       rewrite the decomp sources (idempotent on converted files)
  cxx_vconvert.py pcprobe SCAN.json PROBE.json BUILD [--out PC.json]
                                                    compile the same layout probes with clang against the converted
                                                    sources (BUILD/compile_commands.json) and compare with mwcc
SCAN.json comes from tools/cxx_abi_scan.py.
"""
import json
import os
import re
import subprocess
import sys
import tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
# classes with a virtual base: kept out of the PC build entirely (include/VBase803B.h, see compat_notes)
EXCLUDE = {'VBase803B_T', 'VBase803B_U', 'VBase803B', 'Obj803B0058', 'Obj803B0DFC', 'Obj803B0BC0'}


def load(scan):
    d = json.load(open(scan))
    return d, d['classes']


class Model:
    def __init__(self, classes):
        self.C = classes
        self.m = {}
        self.problems = []

    def dyn(self, k):
        return k in self.C and self.C[k]['dynamic'] and self.C[k]['name'] not in EXCLUDE

    def sig(self, mem):
        if mem['k'] == 'dtor':
            return ('~',)
        return (mem['name'], tuple(mem.get('cparams', mem['params'])), mem['const'])

    def get(self, k):
        if k in self.m:
            return self.m[k]
        c = self.C[k]
        bases = c['bases']
        poly = [b for b in bases if self.dyn(b['key'])]
        if any(b['virtual'] for b in bases):
            self.problems.append('%s: virtual base' % c['qual'])
        primary = bases[0] if bases and self.dyn(bases[0]['key']) and not bases[0]['virtual'] else None
        r = {'key': k, 'qual': c['qual'], 'primary': primary['key'] if primary else None, 'secondary': {},
             'slots': {}, 'decl': []}
        if primary:
            pm = self.get(primary['key'])
            r['intro'] = pm['intro']
            r['vpname'] = pm['vpname']
            r['primary_slots'] = dict(pm['primary_slots'])
            size = pm['block']
        else:
            r['intro'] = k
            r['vpname'] = 'swv_vt_' + re.sub(r'\W', '_', c['name'])
            r['primary_slots'] = {}
            size = 8
        for b in poly:
            if primary and b is primary:
                continue
            r['secondary'][b['key']] = size
            size += self.get(b['key'])['block']
        for mem in c['members']:
            if not mem.get('virtual'):
                continue
            s = self.sig(mem)
            if s in r['primary_slots']:
                off = r['primary_slots'][s]
            else:
                off = size
                size += 4
                r['primary_slots'][s] = off
            r['decl'].append((mem, off))
        # an implicit virtual destructor: needed as a dispatcher when two bases bring one (C++ lookup would be
        # ambiguous); mwcc gives it the primary base's destructor slot (or a new slot: not supported here)
        r['implicit_dtor'] = None
        if not any(mem['k'] == 'dtor' for mem, _ in r['decl']):
            dt = [b['key'] for b in poly if self.has_vdtor(b['key'])]
            if len(dt) > 1:
                if ('~',) in r['primary_slots']:
                    r['implicit_dtor'] = r['primary_slots'][('~',)]
                else:
                    self.problems.append('%s: implicit virtual destructor without a primary slot' % c['qual'])
        r['block'] = size
        if not primary and not r['decl'] and self.dyn(k):
            self.problems.append('%s: own vptr but no virtual declaration' % c['qual'])
        self.m[k] = r
        return r

    def has_vdtor(self, k):
        r = self.get(k)
        return any(mem['k'] == 'dtor' for mem, _ in r['decl']) or any(
            self.has_vdtor(b['key']) for b in self.C[k]['bases'] if self.dyn(b['key']))

    def all(self):
        for k in self.C:
            if self.dyn(k):
                self.get(k)
        return self.m


# ---------------------------------------------------------------------------------------------------------
# source text helpers

class SrcFile:
    def __init__(self, path):
        self.path = path
        self.data = open(path, 'rb').read().decode('latin-1')
        self.line_starts = [0]
        for i, ch in enumerate(self.data):
            if ch == '\n':
                self.line_starts.append(i + 1)

    def off(self, line, col):
        return self.line_starts[line - 1] + col - 1


def skip_ws_comments(s, i):
    n = len(s)
    while i < n:
        if s[i] in ' \t\r\n':
            i += 1
        elif s.startswith('/*', i):
            j = s.find('*/', i + 2)
            i = j + 2
        elif s.startswith('//', i):
            j = s.find('\n', i)
            i = n if j < 0 else j
        else:
            break
    return i


def type_decl(t, name):
    t = t.strip()
    if '(' in t or '[' in t or 'unnamed' in t or 'anonymous' in t:
        if 'unnamed' in t or 'anonymous' in t:
            raise ValueError('unnamed type ' + t)
        return 'swv_id<%s> %s' % (t, name) if name else 'swv_id<%s>' % t
    if not name:
        return t
    return '%s %s' % (t, name) if not t.endswith('*') and not t.endswith('&') else '%s%s' % (t, name)


def dispatcher(model, mem, off):
    vp = model['vpname']
    if mem['k'] == 'dtor':
        return ('void swv_vdtor(s32 flag) { SWV_VFN(%s, 0x%X, void (*)(void *, s32))((void *)this, flag); }'
                % (vp, off))
    params = mem['params']
    names = ['a%d' % i for i in range(len(params))]
    plist = ', '.join(type_decl(t, n) for t, n in zip(params, names))
    ftypes = ', '.join(['void *'] + [type_decl(t, '') for t in params])
    ret = mem['ret']
    rdecl = type_decl(ret, '')
    call = 'SWV_VFN(%s, 0x%X, %s (*)(%s))(%s)' % (vp, off, rdecl, ftypes, ', '.join(['(void *)this'] + names))
    if '(' in ret or '[' in ret:
        head = 'swv_id<%s> %s(%s)' % (ret, mem['name'], plist)
    else:
        head = type_decl(ret, '%s(%s)' % (mem['name'], plist))
    if mem['const']:
        head += ' const'
    return '%s { return %s; }' % (head, call)


def build_edits(d, C, M):
    """-> {file: [(start_off, end_off, replacement)]}"""
    files = {}
    edits = defaultdict(list)

    def sf(p):
        if p not in files:
            files[p] = SrcFile(p)
        return files[p]

    for k, r in sorted(M.items()):
        c = C[k]
        mems = c['members']
        runs = []
        cur = []
        for mem in mems:
            if mem.get('virtual'):
                cur.append(mem)
            else:
                if cur:
                    runs.append(cur)
                cur = []
        if cur:
            runs.append(cur)
        offs = {id(m): o for m, o in r['decl']}
        f = sf(c['loc'][0])
        s = f.data
        for ri, run in enumerate(runs):
            st = f.off(*run[0]['extent'][0][1:])
            en = f.off(*run[-1]['extent'][1][1:])
            # include the terminating ';' of the last declaration and a comment that ends the line
            j = skip_ws_comments(s, en) if False else en
            while j < len(s) and s[j] in ' \t':
                j += 1
            if s[j] != ';':
                raise ValueError('%s: no ; after virtual decl at %s' % (c['qual'], run[-1]['extent']))
            en = j + 1
            j = en
            while j < len(s) and s[j] in ' \t':
                j += 1
            if s.startswith('/*', j) and '\n' not in s[j:s.find('*/', j)]:
                j2 = s.find('*/', j) + 2
                k2 = j2
                while k2 < len(s) and s[k2] in ' \t':
                    k2 += 1
                if k2 >= len(s) or s[k2] in '\r\n':
                    en = j2
            elif s.startswith('//', j):
                en = s.find('\n', j)
            orig = s[st:en]
            if not orig.lstrip().startswith('virtual'):
                raise ValueError('%s: run does not start with virtual: %r' % (c['qual'], orig[:60]))
            ls = s.rfind('\n', 0, st) + 1
            prefix = s[ls:st]
            le = s.find('\n', en)
            le = len(s) if le < 0 else le
            suffix = s[en:le]
            indent = re.match(r'[ \t]*', prefix).group(0)
            if not indent:
                indent = '    '
            pc = []
            if ri == 0 and r['intro'] == k:
                pc.append('%svoid *%s; /* mwcc vptr: vtable {0, 0, slot0, ...} */' % (indent, r['vpname']))
            if ri == 0 and r.get('implicit_dtor') is not None:
                pc.append(indent + dispatcher(r, {'k': 'dtor'}, r['implicit_dtor']) +
                          ' /* the implicit virtual destructor (two bases have one) */')
            for mem in run:
                pc.append(indent + dispatcher(r, mem, offs[id(mem)]))
            out = ''
            if prefix.strip():
                out += '\n'
            else:
                st = ls          # the run starts its line: replace from the line start (keeps its indent)
            out += '#ifdef TARGET_PC\n' + '\n'.join(pc) + '\n#else\n'
            out += indent + orig + '\n#endif'
            if suffix.strip():
                out += '\n' + indent
            edits[f.path].append((st, en, out, 'run'))
    return files, edits


def delete_edits(d, C, M, files, edits):
    seen = set()
    for t in d['tus']:
        for x in t['deletes']:
            key = tuple(x['loc'])
            if key in seen:
                continue
            seen.add(key)
            ck = x['class_key']
            if ck not in M:
                raise ValueError('delete of non-converted class at %s' % (x['loc'],))
            # does the class (or a base on the primary path) have a virtual destructor?
            r = M[ck]
            has = ('~',) in r['primary_slots']
            path = x['loc'][0]
            if path not in files:
                files[path] = SrcFile(path)
            f = files[path]
            st = f.off(*x['loc'][1:])
            en = f.off(*x['end'][1:])
            txt = f.data[st:en]
            m = re.match(r'delete\b\s*', txt)
            if not m:
                raise ValueError('delete text %r at %s' % (txt, x['loc']))
            operand = txt[m.end():]
            # clang's extent ends at the start of the last token of the operand: extend over that token
            k = en
            while k < len(f.data) and (f.data[k].isalnum() or f.data[k] == '_'):
                k += 1
            if k == en and f.data[en:en + 1] == ')':
                k = en + 1
            operand = f.data[st + m.end():k]
            macro = 'SWV_VDELETE' if has else 'SWV_NVDELETE'
            edits[path].append((st, k, '%s(%s)' % (macro, operand.strip()), 'delete'))


def apply_edits(files, edits, dry):
    changed = 0
    for path, es in edits.items():
        f = files[path]
        es = sorted(set(es), key=lambda e: e[0], reverse=True)
        s = f.data
        last = None
        for st, en, rep, kind in es:
            if last is not None and en > last:
                raise ValueError('overlapping edits in %s at %d' % (path, st))
            s = s[:st] + rep + s[en:]
            last = st
        if s != f.data:
            changed += 1
            if not dry:
                open(path, 'wb').write(s.encode('latin-1'))
    return changed


# ---------------------------------------------------------------------------------------------------------
# mwcc probes

def ninja_cflags(decomp):
    """{src relpath: cflags string} from the decomp's build.ninja"""
    txt = open(os.path.join(decomp, 'build.ninja')).read().replace('$\n', '')
    res = {}
    for m in re.finditer(r'^build (\S+\.o): (mwcc\w*)\s+(\S+)[^\n]*\n((?:  [^\n]*\n)*)', txt, re.M):
        src = m.group(3)
        vars_ = dict(re.findall(r'^  (\w+) = (.*)$', m.group(4), re.M))
        res[src] = (m.group(2), vars_.get('cflags', ''), vars_.get('mw_version', 'Wii/1.0'))
    return res


def probe_text(rel, classes, is_c, pc=False):
    out = ['#include "%s"' % rel]
    if is_c:
        out.append('#pragma cplusplus on')
    out.append('template<class T> struct swvp_id { typedef T type; };')
    expect = []
    for i, (c, r) in enumerate(classes):
        q = c['qual']
        vals = ['sizeof(%s)' % q]
        names = ['sizeof']
        for mem in c['members']:
            if mem['k'] == 'field' and mem['name'] and not mem['bitfield']:
                vals.append('(unsigned)&((%s *)0)->%s' % (q, mem['name']))
                names.append(mem['name'])
        for b in c['bases']:
            vals.append('(unsigned)(char *)(%s *)(%s *)0x1000 - 0x1000' % (C_[b['key']]['qual'], q))
            names.append('base:' + C_[b['key']]['qual'])
        if pc and r is not None:
            vals.append('(unsigned)&((%s *)0)->%s' % (q, r['vpname']))
            names.append('vptr')
        out.append('extern "C" unsigned swvp_l_%d[] = { %s };' % (i, ', '.join(vals)))
        calls = []
        if pc or r is None:
            expect.append({'key': c['key'], 'qual': q, 'names': names, 'calls': []})
            continue
        for j, (mem, off) in enumerate(r['decl']):
            if mem['k'] == 'dtor':
                out.append('extern "C" void swvp_c_%d_%d(%s *p) { delete p; }' % (i, j, q))
            else:
                ps = ', '.join('swvp_id<%s>::type a%d' % (t, n) for n, t in enumerate(mem['params']))
                out.append('extern "C" void swvp_c_%d_%d(%s *p%s) { p->%s(%s); }' % (
                    i, j, q, (', ' + ps) if ps else '', mem['name'],
                    ', '.join('a%d' % n for n in range(len(mem['params'])))))
            calls.append(off)
        expect.append({'key': c['key'], 'qual': q, 'names': names, 'calls': calls})
    return '\n'.join(out) + '\n', expect


C_ = None


def parse_probe_obj(path, expect, endian='>'):
    from elftools.elf.elffile import ELFFile
    import struct
    res = {}
    with open(path, 'rb') as fh:
        e = ELFFile(fh)
        symtab = e.get_section_by_name('.symtab')
        secs = {i: e.get_section(i) for i in range(e.num_sections())}
        syms = {s.name: s for s in symtab.iter_symbols()}
        relocs = {}
        for i, sec in secs.items():
            if sec.name.startswith('.rela'):
                relocs[sec['sh_info']] = sec
        for i, ex in enumerate(expect):
            s = syms.get('swvp_l_%d' % i)
            vals = None
            if s is not None:
                sec = secs[s['st_shndx']]
                raw = sec.data()[s['st_value']:s['st_value'] + s['st_size']]
                vals = list(struct.unpack('%s%dI' % (endian, len(raw) // 4), raw))
            calls = []
            for j in range(len(ex['calls'])):
                s = syms.get('swvp_c_%d_%d' % (i, j))
                if s is None:
                    calls.append(None)
                    continue
                sec = secs[s['st_shndx']]
                code = sec.data()[s['st_value']:s['st_value'] + s['st_size']]
                calls.append(decode_call(code))
            res[ex['key']] = {'layout': vals, 'calls': calls}
    return res


def decode_call(code):
    """(vptr offset, slot offset, this adjust) of the virtual call in a probe function, from its PPC code."""
    import struct
    adj = 0
    vp = slot = None
    vpreg = None
    regs = {3: 0}   # register -> this + value
    for i in range(0, len(code), 4):
        w = struct.unpack('>I', code[i:i + 4])[0]
        op = w >> 26
        rd = (w >> 21) & 31
        ra = (w >> 16) & 31
        simm = w & 0xFFFF
        if simm & 0x8000:
            simm -= 0x10000
        if op == 14:   # addi rd, ra, simm
            if ra in regs:
                regs[rd] = regs[ra] + simm
        elif op == 32:  # lwz rd, simm(ra)
            if ra in regs and vp is None:
                vp = regs[ra] + simm
                vpreg = rd
            elif ra == vpreg and slot is None:
                slot = simm
            if rd in regs:
                del regs[rd]
        elif op == 31 and ((w >> 1) & 0x3FF) == 444 and rd == (w >> 11) & 31:  # mr ra, rs (or rs,rs)
            if rd in regs:
                regs[ra] = regs[rd]
        elif op == 18:  # b / bl (delete: bl to the dtor? no, virtual)
            pass
    return [vp, slot, regs.get(3, None)]


PMF_TYPES = {'Pmf', 'PmfFn', 'PmfFn3', 'StreamMethod', 'State'}


def pmf_classes(C):
    """non-polymorphic records with a pointer-to-member-function field (their size differs on the PC unless the
    PMF is mwcc's 12-byte one)"""
    return {k for k, c in C.items() if c['parent_kind'] != 'FUNCTION_DECL' and any(
        m['k'] == 'field' and ('::*' in m['type'] or m['type'] in PMF_TYPES) for m in c['members'])}


def probe_sets(d, C, M, key_of_tu):
    by_tu = defaultdict(list)
    done = set()
    extra = pmf_classes(C)
    for t in d['tus']:
        for k in t['classes']:
            if k in done or (k not in M and k not in extra) or C[k]['parent_kind'] == 'FUNCTION_DECL':
                continue
            done.add(k)
            by_tu[key_of_tu(t)].append(k)
    return by_tu


def run_probe(scan, outp, jobs):
    global C_
    d, C = load(scan)
    C_ = C
    mo = Model(C)
    M = mo.all()
    decomp = d['decomp']
    flags = ninja_cflags(decomp)
    # assign each class to one TU: its own file, or the first TU including its header
    by_tu = probe_sets(d, C, M, lambda t: os.path.relpath(t['file'], decomp))
    tmp = tempfile.mkdtemp(prefix='swvprobe', dir=os.environ.get('SWV_TMP'))
    results = {}
    errors = {}

    def one(rel):
        ks = by_tu[rel]
        is_c = rel.endswith('.c')
        txt, expect = probe_text(rel, [(C[k], M.get(k)) for k in ks], is_c)
        base = os.path.join(tmp, re.sub(r'\W', '_', rel))
        src = base + ('.c' if is_c else '.cpp')
        open(src, 'w').write(txt)
        rule, cflags, ver = flags[rel]
        cflags = cflags.replace('-maxerrors 1', '-maxerrors 5')
        exe = [os.path.join(decomp, 'build/tools/wibo')]
        if 'sjis' in rule:
            exe.append(os.path.join(decomp, 'build/tools/sjiswrap.exe'))
        cmd = '%s %s %s -i . -c %s -o %s.o' % (' '.join(exe), os.path.join(decomp, 'build/compilers', ver,
                                                                         'mwcceppc.exe'), cflags, src, base)
        p = subprocess.run(cmd, shell=True, cwd=decomp, capture_output=True, text=True, errors='replace')
        if p.returncode != 0:
            return rel, None, p.stdout + p.stderr
        return rel, parse_probe_obj(base + '.o', expect), expect

    with ThreadPoolExecutor(jobs) as ex:
        for rel, res, extra in ex.map(one, sorted(by_tu)):
            if res is None:
                errors[rel] = extra[-3000:]
            else:
                for ex_ in extra:
                    res[ex_['key']]['names'] = ex_['names']
                    res[ex_['key']]['expect_calls'] = ex_['calls']
                results.update(res)
    json.dump({'results': results, 'errors': errors}, open(outp, 'w'), indent=1)
    # compare with the model: every call of a class goes through its intro class's vptr (the same offset as the
    # intro class's own calls), at the model's slot, without this adjustment
    for k, res in results.items():
        cs = [x for x in res['calls'] if x]
        if k in M and M[k]['intro'] == k and cs:
            PROBE_VP[k] = cs[0][0]
    bad = 0
    ncalls = 0
    for k, res in results.items():
        if k not in M:
            continue
        r = M[k]
        c = C[k]
        intro_vp = vptr_offset(C, M, k)
        for (mem, off), got in zip(r['decl'], res['calls']):
            ncalls += 1
            exp = [intro_vp, off, 0]
            if got != exp:
                bad += 1
                print('CALL MISMATCH %s::%s model vp=%s slot=0x%X adj=0, mwcc %s' % (
                    c['qual'], mem['name'], intro_vp, off, got))
    print('%d classes probed in %d TUs, %d calls, %d mismatches, %d TU errors' % (
        len(results), len(by_tu), ncalls, bad, len(errors)))
    for rel, e in errors.items():
        print('ERROR', rel, e[-800:])


def run_pcprobe(scan, mwprobe, build, jobs):
    """compile the same layout probes with clang against the converted sources and compare with mwcc's numbers"""
    import shlex
    global C_
    d, C = load(scan)
    C_ = C
    M = Model(C).all()
    mw = json.load(open(mwprobe))['results']
    decomp = d['decomp']
    cc = {os.path.normpath(e['file']): e for e in json.load(open(os.path.join(build, 'compile_commands.json')))}
    gen = os.path.join(os.path.abspath(build), 'swv_game_gen')
    by_tu = probe_sets(d, C, M, lambda t: t['file'])
    tmp = tempfile.mkdtemp(prefix='swvpcprobe', dir=os.environ.get('SWV_TMP'))
    results = {}
    errors = {}

    def one(path):
        rel = os.path.relpath(path, os.path.join(decomp, 'src'))
        e = cc.get(os.path.normpath(path))
        if e is None:   # xform copy
            cand = os.path.join(gen, rel + ('pp' if rel.endswith('.c') else ''))
            e = cc.get(os.path.normpath(cand))
        if e is None:
            return path, 'skip', None   # not part of swv_game (e.g. a TU replaced by a platform library)
        ks = by_tu[path]
        txt, expect = probe_text(e['file'], [(C[k], M.get(k)) for k in ks], False, pc=True)
        base = os.path.join(tmp, re.sub(r'\W', '_', rel))
        open(base + '.cpp', 'w').write(txt)
        argv = shlex.split(e['command'])
        out = []
        skip = False
        for x in argv:
            if skip:
                skip = False
                continue
            if x in ('-o', '-c'):
                skip = True
                continue
            out.append(x)
        out += ['-w', '-c', base + '.cpp', '-o', base + '.o']
        p = subprocess.run(out, cwd=e['directory'], capture_output=True, text=True, errors='replace')
        if p.returncode != 0:
            return path, None, p.stderr[-3000:]
        return path, parse_probe_obj(base + '.o', expect, '<'), expect

    with ThreadPoolExecutor(jobs) as ex:
        skipped = []
        for path, res, extra in ex.map(one, sorted(by_tu)):
            if res == 'skip':
                skipped += by_tu[path]
            elif res is None:
                errors[path] = extra
            else:
                for ex_ in extra:
                    res[ex_['key']]['names'] = ex_['names']
                results.update(res)
    for k, res in mw.items():
        cs = [x for x in res['calls'] if x]
        if k in M and M[k]['intro'] == k and cs:
            PROBE_VP[k] = cs[0][0]
    bad = 0
    nval = 0
    if skipped:
        print('%d classes in TUs outside swv_game not checked' % len(skipped))
    for k, r in results.items():
        m = mw.get(k)
        if m is None or m['layout'] is None or r['layout'] is None:
            print('NO DATA', C[k]['qual'])
            bad += 1
            continue
        dyn = k in M
        pcv = r['layout'][:-1] if dyn else r['layout']
        vp = r['layout'][-1] if dyn else None
        nval += len(pcv) + dyn
        if pcv != m['layout']:
            bad += 1
            diffs = [(n, a, b) for n, a, b in zip(m['names'], m['layout'], pcv) if a != b]
            print('LAYOUT MISMATCH %s (%s): %s' % (C[k]['qual'], k, diffs[:6]))
        if dyn and vp != PROBE_VP.get(M[k]['intro']):
            bad += 1
            print('VPTR MISMATCH %s: PC %s mwcc %s' % (C[k]['qual'], vp, PROBE_VP.get(M[k]['intro'])))
    print('PC layout: %d classes (%d with pointer-to-member fields), %d values (sizes, field and base offsets, vptr offset) compared with mwcc, '
          '%d mismatches, %d TU errors' % (len(results), sum(1 for k in results if k not in M), nval, bad, len(errors)))
    for p_, e in errors.items():
        print('ERROR', p_, e[-1500:])
    return results


ASSERT_HEADER = '''// GENERATED by tools/cxx_vconvert.py asserts (from mwcc probe results) -- do not edit by hand.
//
// Layout proof for the game's C++ classes declared in decomp headers, PC build vs mwcc (docs/compat_notes.md
// "C++ ABI"). Every number below was read from an object file mwcc (CodeWarrior for Wii 1.0, the decomp's
// flags) compiled: sizeof, each named member's offset, and the vptr offset taken from mwcc's own virtual-call
// code (lwz r12, VPTR(r3)). The PC classes carry the vptr as the explicit member swv_vt_<Class>.
// The whole-game check (all converted classes, also the TU-local ones) is `cxx_vconvert.py pcprobe`.
#include "common.h"
%s
#define SWV_OFF(T, m) __builtin_offsetof(T, m)
#pragma clang diagnostic ignored "-Winvalid-offsetof"
'''


def gen_asserts(scan, mwprobe, outp, extra):
    d, C = load(scan)
    M = Model(C).all()
    mw = json.load(open(mwprobe))['results']
    for k, res in mw.items():
        cs = [x for x in res['calls'] if x]
        if M[k]['intro'] == k and cs:
            PROBE_VP[k] = cs[0][0]
    keys = sorted((k for k in mw if '/include/' in k), key=lambda k: (k.split('/include/')[1], C[k]['qual']))
    incs = sorted(set(k.split('/include/')[1].rsplit(':', 2)[0] for k in keys))
    out = [ASSERT_HEADER % '\n'.join('#include "%s"' % i for i in incs)]
    n = 0
    for k in keys:
        c, r, res = C[k], M[k], mw[k]
        q = c['qual']
        out.append('// %s (%s)' % (q, k.split('/include/')[1]))
        out.append('static_assert(sizeof(%s) == 0x%X, "%s: mwcc size");' % (q, res['layout'][0], q))
        n += 1
        vp = PROBE_VP.get(r['intro'])
        out.append('static_assert(SWV_OFF(%s, %s) == 0x%X, "%s: mwcc vptr offset");' % (q, r['vpname'], vp, q))
        n += 1
        for b, off in r['secondary'].items():
            bvp = PROBE_VP.get(M[b]['intro'])
            bo = [v for nm, v in zip(res['names'], res['layout']) if nm == 'base:' + C[b]['qual']]
            if bo and bvp is not None:
                out.append('static_assert(SWV_OFF(%s, %s) == 0x%X, "%s: mwcc secondary vptr (%s at 0x%X)");' % (
                    q, M[b]['vpname'], bo[0] + bvp, q, C[b]['qual'], bo[0]))
                n += 1
        fields = [(nm, v) for nm, v in zip(res['names'][1:], res['layout'][1:]) if not nm.startswith('base:')]
        if len(fields) > 12:
            fields = fields[:6] + fields[-6:]
        for nm, v in fields:
            out.append('static_assert(SWV_OFF(%s, %s) == 0x%X, "%s::%s: mwcc offset");' % (q, nm, v, q, nm))
            n += 1
    out.append('')
    if extra:
        out.append('#include "%s"' % os.path.basename(extra))
    out.append('')
    open(outp, 'w').write('\n'.join(out))
    print('%d static_asserts for %d classes -> %s' % (n, len(keys), outp))


def vptr_offset(C, M, k):
    """offset of the (primary) vptr in class k by the mwcc rule, from clang's field offsets of the scanned
    (unconverted or converted) source is not possible directly; returned from the probe of the intro class."""
    return PROBE_VP.get(M[k]['intro']) if PROBE_VP else None


PROBE_VP = {}


def main():
    a = sys.argv[1:]
    cmd = a[0]
    if cmd == 'model':
        d, C = load(a[1])
        mo = Model(C)
        M = mo.all()
        for p in mo.problems:
            print('PROBLEM', p)
        if '--dump' in a:
            for k, r in sorted(M.items(), key=lambda x: x[1]['qual']):
                print(r['qual'], 'intro=%s' % C[r['intro']]['qual'], 'block=0x%X' % r['block'],
                      ' '.join('%s@0x%X' % (m['name'], o) for m, o in r['decl']),
                      'sec=' + ','.join('%s@0x%X' % (C[b]['qual'], o) for b, o in r['secondary'].items()))
        print(len(M), 'classes')
    elif cmd == 'probe':
        jobs = int(a[a.index('-j') + 1]) if '-j' in a else os.cpu_count()
        run_probe(a[1], a[2], jobs)
    elif cmd == 'pcprobe':
        jobs = int(a[a.index('-j') + 1]) if '-j' in a else os.cpu_count()
        res = run_pcprobe(a[1], a[2], a[3], jobs)
        if '--out' in a:
            json.dump(res, open(a[a.index('--out') + 1], 'w'), indent=1)
    elif cmd == 'asserts':
        gen_asserts(a[1], a[2], a[3], a[a.index('--extra') + 1] if '--extra' in a else None)
    elif cmd == 'apply':
        d, C = load(a[1])
        mo = Model(C)
        M = mo.all()
        files, edits = build_edits(d, C, M)
        delete_edits(d, C, M, files, edits)
        n = apply_edits(files, edits, '--dry-run' in a)
        print('%d files changed, %d runs, %d deletes' % (
            n, sum(1 for es in edits.values() for e in es if e[3] == 'run'),
            sum(1 for es in edits.values() for e in es if e[3] == 'delete')))
    else:
        print(__doc__)
        sys.exit(2)


if __name__ == '__main__':
    main()
