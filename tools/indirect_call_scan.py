#!/usr/bin/env python3
"""Indirect-call ABI scan: calls through function pointers against the functions whose address is taken.

Usage: indirect_call_scan.py BUILD_DIR [--list]

tools/abi_check.py compares every *direct* call with the definition. A call through a pointer (a callback field, a
table, a vtable slot dispatched with SWV_VFN) names no callee, so a pointer type that disagrees with the function
stored in it is invisible there. On the PPC it still worked: ints travel in r3..r10 and floats in f1..f8
independently, and a float left in f1 "rides along" a call that never names it. On i386 every argument is a stack
slot in order.

Found this way (session 7): the Abk player callback (AbkPlayer +0x84, reached from scenes and actions as
`->f74` of the player's sub-object) is AbsMessageCallback(s32, s32, s32, f32) on the event path. Two of its five
call sites passed the float first (`void (*)(f32, s32, s32, s32)`), one passed it third, one dropped it.

The scan compiles every game TU to LLVM IR at -O0 with the PC flags (the abi_check.py machinery; -O0 keeps each
SWV_VFN dispatch wrapper as its own function) and collects
  * every indirect call site, as its argument classes (w = 4-byte int/pointer, f = float, d = double, q = 64-bit),
    whether it passes sret, and the class of the result it reads;
  * every defined function whose address is taken (it appears as an operand other than the callee of a direct
    call: stored, passed, or in a global initialiser such as a vtable or a command table).
With opaque pointers the IR does not say which pointer reaches which call, so sites and functions are matched by
signature inside two domains:
  vt   sites inside C++ member functions (the SWV_VFN vtable dispatch wrappers) and functions whose address
       appears in a global initialiser (vtables, tables);
  raw  all other sites, and functions whose address is taken in code (callbacks installed at run time).

  A  address-taken function with a float/double/64-bit parameter (or sret, or a float result) for which no site
     of its domain passes all its parameters with the same classes: it can only be reached through a pointer
     type that disagrees with it.
  B  indirect call site that passes a float/double/64-bit argument (or sret, or reads a float result) for which
     no function of its domain reads every argument up to and including that float from the same slots: nobody
     the call can reach takes the float where the call puts it.
  C  review list (--list prints it): the raw-domain functions with a float parameter. A call that *drops* the
     float (the "rides along in f1" shape) matches by signature and cannot be told apart mechanically, so each
     of these few callbacks has to be checked by reading the call sites of the pointer it is stored in. The
     reviewed ones are in REVIEWED_C with the evidence; C counts the unreviewed.

Expected: A = 0, B = 0, C = 0.
"""
import collections, concurrent.futures, json, os, re, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import abi_check as ac

ICALL = re.compile(r'(?:(%[\w.]+)\s*=\s*)?(?:tail\s+|musttail\s+|notail\s+)?call\s+(?:[\w]+\s+)*?'
                   r'(void|i\d+|ptr|float|double|x86_fp80|%[\w.]+|\{[^}]*\})\s+(?:\([^)]*\)\s*)?(%[\w.]+)\((.*)\)')
DCALLEE = re.compile(r'\bcall\b[^@%(]*(?:\([^)]*\)\s*)?@([\w.$]+|"[^"]+")\(')
SYM = re.compile(r'@([\w.$]+)')

# Reviewed exceptions: name -> reason.
ALLOW_A = {}
ALLOW_B = {}
# Raw-domain float callbacks whose every call site has been read (session 7).
REVIEWED_C = {
    'AbsMessageCallback': 'stored in AbkPlayer +0x84 by AbsPlayer_Start; the 5 call sites of that field '
                          '(AbkPlayer_CreateScene, AbkPlayer_Update, AbkScene_CreateObjectTree, AbkAction603/606_CalcUpdate) '
                          'pass (s32, s32, s32, f32) on PC; direct call in fn_800C6EC8 checked by abi_check',
    'SlgEvent_SimpleNoticeCallback': 'stored in gAbsMessageCallback; its one call site (AbsMessageCallback) passes '
                                     '(s32, s32, s32, f32)',
    'IzVu_Fixed23ToF32': 'IzVu_CalcWeights converter pointer f32 (*)(s32): one site, same type',
    'IzVu_Fixed15ToF32': 'as IzVu_Fixed23ToF32',
    'IzVu_BitsToF32': 'as IzVu_Fixed23ToF32',
}


def sig(ps):
    return ''.join(p[0] for p in ps) or '-'


def compatible(args, asret, aret, ps, psret, pret):
    """Can a call (args, sret, result class read) reach a definition (params, sret, result) on i386 cdecl?"""
    if asret != psret:
        return False
    if len(args) < len(ps) or args[:len(ps)] != ps:
        return False
    if pret in ('f', 'd') and aret not in ('f', 'd'):
        return False       # x87 st0 never popped
    if aret in ('f', 'd', 'q') and pret != aret:
        return False
    return True


def main():
    a = sys.argv[1:]
    build = a[0]
    allcc = json.load(open(os.path.join(build, 'compile_commands.json')))
    cc = [e for e in allcc if 'swv_layout_check' not in e['file'] and 'swv_game.dir' in e.get('output', 'swv_game.dir')]
    with tempfile.TemporaryDirectory() as td:
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
            res = list(ex.map(lambda e: ac.emit_ir(e, td, True), cc))
        units = []
        for src, ll in res:
            if os.path.exists(ll):
                name = src.split('/src/')[-1] if '/src/' in src else src.split('swv_game_gen/')[-1]
                units.append((name, open(ll, errors='replace').read()))

    defs = {}                              # name -> (params, sret, ret, src)
    taken = collections.defaultdict(set)   # name -> {'vt', 'raw'}
    icalls = []                            # (args, sret, ret, src, fn, domain)
    for src, text in units:
        fn = None
        for l in text.split('\n'):
            if l.startswith('define'):
                m = ac.DEF.match(l)
                if not m:
                    fn = None
                    continue
                pre, fn, params = m.groups()
                ps = ac.split_top(params)
                if '...' in ps:
                    continue
                ret = ac.rcls(ac.ATTR.sub('', pre).split()[-1]) if pre.split() else 'v'
                defs[fn] = ([ac.cls(p) for p in ps], 'sret' in params, ret, src)
                continue
            if l.startswith(('declare', '!', ';')):
                continue
            callee = None
            if ' call ' in l:
                d = DCALLEE.search(l)
                m = None if d else ICALL.search(l)
                if m:
                    args = ac.split_top(m.group(4))
                    icalls.append(([ac.cls(x) for x in args], 'sret' in m.group(4), ac.rcls(m.group(2)), src, fn,
                                   'vt' if fn and fn.startswith('_ZN') else 'raw'))
                elif d:
                    callee = d.group(1)
            names = SYM.findall(l)
            if callee is not None and callee in names:
                names.remove(callee)       # the callee itself is not an address-taking use (once)
            dom = 'vt' if l.startswith('@') else 'raw'
            for n in names:
                taken[n].add(dom)

    def floaty(ps, sret, ret):
        return sret or ret in ('f', 'd') or any(p in ('f', 'd', 'q', 'agg') for p in ps)

    cand = {n: d for n, d in defs.items() if taken.get(n)}
    na = nb = nc = 0
    # A
    for n in sorted(cand):
        ps, sret, ret, src = cand[n]
        if not floaty(ps, sret, ret) or n in ALLOW_A:
            continue
        ok = any(dom in taken[n] and compatible(ca, cs, cr, ps, sret, ret) for ca, cs, cr, _, _, dom in icalls)
        if not ok:
            na += 1
            print('A %s (%s) [%s]: def %s%s ret %s: no indirect call site of its domain passes these classes'
                  % (n, src, '+'.join(sorted(taken[n])), sig(ps), ' sret' if sret else '', ret))
    # B
    for ca, cs, cr, src, fn, dom in icalls:
        if not floaty(ca, cs, cr if cr in ('f', 'd') else 'v') and cr != 'q' or fn in ALLOW_B:
            continue
        fl = [i for i, c in enumerate(ca) if c in ('f', 'd', 'q', 'agg')]
        need = (max(fl) + 1) if fl else 0
        ok = False
        for n, (ps, sret, ret, _) in cand.items():
            if dom in taken[n] and len(ps) >= need and compatible(ca, cs, cr, ps, sret, ret):
                ok = True
                break
        if not ok:
            nb += 1
            print('B %s (%s) [%s]: indirect call %s%s reads %s: no address-taken function of its domain reads '
                  'these slots' % (fn, src, dom, sig(ca), ' sret' if cs else '', cr))
    # C
    for n in sorted(cand):
        ps, sret, ret, src = cand[n]
        if 'raw' in taken[n] and floaty(ps, sret, ret):
            if n in REVIEWED_C:
                if '--list' in a:
                    print('C (reviewed) %s (%s): def %s ret %s: %s' % (n, src, sig(ps), ret, REVIEWED_C[n]))
            else:
                nc += 1
                print('C %s (%s): def %s%s ret %s: raw callback with a float, not reviewed' % (n, src, sig(ps),
                                                                                           ' sret' if sret else '', ret))
    nf = sum(1 for ca, cs, cr, _, _, _ in icalls if floaty(ca, cs, cr if cr in ('f', 'd') else 'v'))
    print('# indirect call sites: %d (%d with float/64-bit/sret); address-taken definitions: %d; A: %d, B: %d, C: %d'
          % (len(icalls), nf, len(cand), na, nb, nc), file=sys.stderr)


if __name__ == '__main__':
    main()
