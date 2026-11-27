#!/usr/bin/env python3
"""Whole-game ABI check of call sites against definitions, on the clang IR of the PC build.

Usage: abi_check.py BUILD_DIR [--O0] [--platform] [--defs SDK_SIGS.json]
       (BUILD_DIR: a configured tree with compile_commands.json, e.g. cmake -DCMAKE_EXPORT_COMPILE_COMMANDS=ON;
       the i686 Linux build or the clang-cl i686-pc-windows-msvc build: there small structs come back in
       eax:edx instead of through sret, and C++ names are MSVC-mangled; both are handled)

  --O0        compile at -O0 instead of the build's level. At -O2/-O3 a call to a function defined in the same TU is
              often inlined and vanishes from the IR (then reading an undefined argument), so the -O0 run sees calls
              the optimised run cannot. Both modes are expected to report 0.
  --platform  also take definitions from the PC platform layer's TUs in the same compile_commands.json (swv_rvl,
              swv_rvl_mem, swv_cri, swv_snd, ...; not tests): the game's calls into the replaced SDK/middleware are
              checked against the PC implementations.
  --defs F    also check calls against the decomp's real library definitions (tools/sdk_sigs.py output: RVL_SDK,
              MSL_C, CRI, HBM, the CW runtime); used for names neither the game nor (with --platform) the PC layer
              defines, and reported separately where they disagree with a PC definition.
  --skip RE   with --defs: ignore SDK definitions whose name matches RE (e.g. '^(GX|VI|TPL|PSMTX|KPAD|WPAD)':
              the graphics/input bridge adapts those to the game's own prototypes and is checked by
              tools/gfx_test/sdk_abi_check.py against the bridge's definitions).

mwcc/PPC passes ints in r3..r10 and floats in f1..f8 independently, so the decomp's calls can disagree with the
definitions (argument order across register classes, a stale leading `this`, float vs double, dropped
register-passed arguments, struct returns through a hidden r3) and still match on the Wii. On i386 every
argument is a stack slot in order. This compiles every game TU to LLVM IR with the exact PC flags and lists
each call to an externally defined game function whose argument classes (w = 4-byte int/pointer, f = float,
d = double, q = 64-bit; empty = none) differ from the definition's, and calls that disagree on sret.
Also reported: a call that reads a float/double/64-bit result where the definition returns another class
(x87 st0 vs eax/edx), including a float read from a function defined void. (int results of void functions are
not reported: the decomp's `M2C_UNK` declarations make them very common and they are mostly discarded.) Extra trailing arguments are not
reported (harmless under cdecl).
  --void-results  also report calls whose int/pointer result is actually used (the SSA value has a use) while the
              definition returns void (on the PPC that value was whatever r3 held, typically `this`; on i386 eax is
              garbage). Workstream G uses this to find `p = X_ctor(p)` style bugs.
"""
import collections, concurrent.futures, json, os, re, shlex, subprocess, sys, tempfile

ATTR = re.compile(r'\b(noundef|signext|zeroext|nonnull|align \d+|dereferenceable(_or_null)?\(\d+\)|byval\([^)]*\)|'
                  r'inreg|readonly|writeonly|nocapture|noalias|dead_on_unwind|writable|returned|immarg|nofree|'
                  r'captures\([^)]*\)|initializes\([^)]*\))')
# symbol names: plain, or quoted (MSVC-mangled C++ names such as @"?f@@YAXH@Z" in the Windows build)
DEF = re.compile(r'^define\s+(.*?)@([\w.$]+|"[^"]+")\((.*)\)')
DECL = re.compile(r'^declare\s+.*?@([\w.$]+|"[^"]+")\((.*)\)')
CALL = re.compile(r'(?:(%[\w.]+)\s*=\s*)?(?:tail\s+|musttail\s+|notail\s+)?call\s+(?:[\w]+\s+)*?(void|i\d+|ptr|float|double|x86_fp80|%[\w.]+|\{[^}]*\})\s+(?:\([^)]*\)\s*)?@([\w.$]+|"[^"]+")\((.*)\)')


def rcls(t):
    t = t.strip()
    if t == 'void':
        return 'v'
    return cls(t)


def split_top(s):
    out, d, cur = [], 0, ''
    for c in s:
        if c in '([{<':
            d += 1
        elif c in ')]}>':
            d -= 1
        if c == ',' and d == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += c
    if cur.strip():
        out.append(cur.strip())
    return out


def cls(t):
    t = ATTR.sub('', t).strip()
    tok = t.split()[0] if t.split() else ''
    if tok in ('ptr', 'i32', 'i16', 'i8', 'i1'):
        return 'w'
    return {'float': 'f', 'double': 'd', 'i64': 'q'}.get(tok, 'agg')


def emit_ir(entry, outdir, o0=False):
    args = shlex.split(entry['command']) if 'command' in entry else list(entry['arguments'])
    # clang-cl command lines (the Windows build, i686-pc-windows-msvc) use /Fo, /Fd, -clang:-MD, `--`
    cl = os.path.basename(args[0]).startswith('clang-cl')
    out, skip = [], False
    for a in args:
        if skip:
            skip = False
        elif a in ('-o', '-MF', '-MT'):
            skip = True
        elif o0 and re.match(r'^[-/]O([0-9sz]|b[0-9])?$', a):
            continue
        elif cl and a.startswith(('/Fo', '/Fd', '-Fo', '-Fd', '-clang:-M', '/clang:-M')):
            continue
        elif a not in ('-MD', '-c', '/c', '--') and a != entry['file']:
            out.append(a)
    if o0:
        out.append('/Od' if cl else '-O0')
    ll = os.path.join(outdir, '%x.ll' % (abs(hash(entry['file'])) & 0xFFFFFFFFFFFF))
    if cl:
        out += ['-w', '/clang:-S', '/clang:-emit-llvm', '/Fo' + ll, '--', entry['file']]
    else:
        out += ['-w', '-S', '-emit-llvm', '-o', ll, entry['file']]
    subprocess.run(out, cwd=entry['directory'], capture_output=True)
    return entry['file'], ll


def analyse(units, extern_defs=(), sdk=None):
    """extern_defs: (src, IR text) of non-game TUs whose definitions count; sdk: {name: [params, va, ret, file]}"""
    defs, calls, decls = {}, [], []
    calltypes = collections.defaultdict(set)   # (src, callee) -> IR argument type tuples of its non-sret calls
    for src, text in extern_defs:
        for l in text.split('\n'):
            if l.startswith('define'):
                m = DEF.match(l)
                if m and 'internal' not in m.group(1) and 'linkonce' not in m.group(1):
                    pre, fn, params = m.groups()
                    ps = split_top(params)
                    ret = rcls(ATTR.sub('', pre).split()[-1]) if pre.split() else 'v'
                    defs[fn] = ([cls(p) for p in ps if p != '...'], '...' in ps, 'sret' in params, 'PC:' + src, ret)
    if sdk:
        for fn, (ps, va, ret, f) in sdk.items():
            if SKIP and SKIP.match(fn):
                continue
            if not ps and ret == 'v':
                continue    # m2c's `void f(void) { g(); }` tail-call wrappers: the real signature is unknown
            if fn not in defs:
                defs[fn] = (ps, va, ret == 'agg', 'SDK:' + f, 'w' if ret == 'agg' else ret)
    for src, text in units:
        fn = None
        body_uses = None
        lines = text.split('\n')
        if VOID_RESULTS:
            # per-function use counts of SSA names (for --void-results)
            body_uses, cur = {}, None
            for l in lines:
                if l.startswith('define'):
                    cur = collections.Counter()
                elif l.startswith('}'):
                    cur = None
                elif cur is not None:
                    for nm in re.findall(r'%[\w.]+', l):
                        cur[nm] += 1
                    body_uses[id(l)] = cur
        for l in lines:
            if l.startswith('define'):
                m = DEF.match(l)
                if not m:
                    continue
                pre, fn, params = m.groups()
                if 'internal' in pre or 'linkonce' in pre:
                    continue
                ps = split_top(params)
                ret = rcls(ATTR.sub('', pre).split()[-1]) if pre.split() else 'v'
                defs[fn] = ([cls(p) for p in ps if p != '...'], '...' in ps, 'sret' in params, src, ret)
            elif l.startswith('declare'):
                m = DECL.match(l)
                if m:
                    decls.append((m.group(1), 'sret' in m.group(2), src, [x.split()[0] for x in split_top(m.group(2)) if x.strip()]))
            elif ' call ' in l:
                m = CALL.search(l)
                if m:
                    used = m.group(1) is not None
                    if used and VOID_RESULTS and body_uses is not None:
                        c = body_uses.get(id(l))
                        used = c is not None and c[m.group(1)] > 1
                    calls.append((m.group(3), [cls(a) for a in split_top(m.group(4))], 'sret' in m.group(4), src, fn,
                                  rcls(m.group(2)), used))
                    if 'sret' not in m.group(4):
                        calltypes[(src, m.group(3))].add(tuple(x.split()[0] for x in split_top(m.group(4)) if x.strip()))
    bad = collections.defaultdict(list)
    for name, args, sret, src, fn, ret, used in calls:
        if name not in defs:
            continue
        ps, va, dsret, dsrc, dret = defs[name]
        # return value: a used result of a void function is garbage; float/int disagree (x87 st0 vs eax)
        # A float/double result comes back in x87 st0 on i386: a caller that declares the function int/void never
        # pops it, so the x87 stack leaks (8 deep) even if the value is unused.
        if dret in ('f', 'd') and ret not in ('f', 'd'):
            bad[name].append((src, fn, args, ps, dsrc, 'return: caller expects %s, definition returns %s in st0 '
                              '(x87 stack leak)' % (ret, dret)))
            continue
        if VOID_RESULTS and used and dret == 'v' and ret == 'w':
            bad[name].append((src, fn, args, ps, dsrc, 'return: caller uses an int result, definition returns void'))
            continue
        if used and ret != dret and not (ret == 'w' and dret == 'w'):
            if 'f' in (ret, dret) or 'd' in (ret, dret) or 'q' in (ret, dret):
                bad[name].append((src, fn, args, ps, dsrc, 'return: caller reads %s, definition returns %s' % (ret, dret)))
                continue
        if sret != dsret:
            bad[name].append((src, fn, args, ps, dsrc, 'sret mismatch'))
            continue
        if va or args == ps:
            continue
        k = min(len(args), len(ps))
        if args[:k] == ps[:k] and len(args) >= len(ps):
            continue
        bad[name].append((src, fn, args, ps, dsrc, ''))
    # A TU-local declaration `struct S f(a, b)` of a function defined `void f(out, a, b)` poisons a call made
    # through a correctly typed function-pointer cast when the cast's IR type equals the declaration's (pointers
    # are opaque, so `void (ptr sret, ptr, i32)` == `void (ptr, ptr, i32)`): LLVM then takes the sret attribute
    # (callee pops the hidden pointer, `ret $4`) from the declared callee, and the caller's stack pointer is 4 off
    # after the call (found with fn_801BD908 / IzVec_Add, battle 2003). A cast to another IR type (e.g. all
    # pointers where the declaration has an s32) is safe.
    for name, sret, src, types in decls:
        if name in defs and sret and not defs[name][2] and tuple(types) in calltypes.get((src, name), ()):
            bad[name].append((src, '(declaration)', [], defs[name][0], defs[name][3],
                              'declared with sret, defined without, and called without sret through a cast of the '
                              'same IR type: the call site inherits sret from the declaration (stack 4 off)'))
    n = 0
    for name in sorted(bad):
        for src, fn, a, p, dsrc, note in bad[name]:
            n += 1
            print('%s in %s (%s): call %s  def %s [%s]%s' % (name, src, fn, ''.join(x[0] for x in a),
                                                           ''.join(x[0] for x in p), dsrc, ' ' + note if note else ''))
    print('# ABI-mismatched calls: %d, functions: %d' % (n, len(bad)), file=sys.stderr)


SKIP = None
VOID_RESULTS = False
PLATFORM_TARGETS = re.compile(r'CMakeFiles/(swv_rvl|swv_rvl_mem|swv_cri|swv_snd|swv_gfx)\.dir/')


def main():
    a = sys.argv[1:]
    build = a[0]
    o0 = '--O0' in a
    allcc = json.load(open(os.path.join(build, 'compile_commands.json')))
    cc = [e for e in allcc if 'swv_layout_check' not in e['file'] and 'swv_game.dir' in e.get('output', 'swv_game.dir')]
    plat = [e for e in allcc if PLATFORM_TARGETS.search(e.get('output', ''))] if '--platform' in a else []
    sdk = json.load(open(a[a.index('--defs') + 1])) if '--defs' in a else None
    global SKIP, VOID_RESULTS
    VOID_RESULTS = '--void-results' in a
    if '--skip' in a:
        SKIP = re.compile(a[a.index('--skip') + 1])
    with tempfile.TemporaryDirectory() as td:
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
            res = list(ex.map(lambda e: emit_ir(e, td, o0), cc))
            pres = list(ex.map(lambda e: emit_ir(e, td, o0), plat))
        units = []
        for src, ll in res:
            if os.path.exists(ll):
                name = src.split('/src/')[-1] if '/src/' in src else src.split('swv_game_gen/')[-1]
                units.append((name, open(ll, errors='replace').read()))
        ext = [(src.split('/platform/')[-1], open(ll, errors='replace').read()) for src, ll in pres if os.path.exists(ll)]
    analyse(units, ext, sdk)


if __name__ == '__main__':
    main()
