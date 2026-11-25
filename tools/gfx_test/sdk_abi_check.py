#!/usr/bin/env python3
"""ABI check of the game's calls into the swv_gfx bridge (GX/VI/TPL/MTX/KPAD/WPAD), on clang IR.

The game declares SDK functions with its own local prototypes (m2c output). On the Wii, ints and floats
travel in separate register files and CodeWarrior passes structs by reference, so a prototype with the
arguments in a different order, a pointer where the SDK takes a GXColor by value, or an int where it takes
a float still worked. On i386 every argument is a stack slot in order. tools/abi_check.py checks calls
against definitions *inside* the game; SDK functions have no definition there, so this script compiles the
bridge's game-facing definitions too and compares every game call with them.

Argument classes: w = 4-byte int/pointer, f = float, d = double, q = 64-bit, b = struct by value (byval).
Usage: sdk_abi_check.py GAME_BUILD_DIR GFX_BUILD_DIR     (both with compile_commands.json)
"""
import collections, concurrent.futures, json, os, re, shlex, subprocess, sys, tempfile

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
import abi_check  # noqa: E402  (tools/abi_check.py: IR emission + parsing helpers)

DEF = re.compile(r'^define\s+(.*?)@"?([\w.$]+)"?\((.*)\)')
CALL = abi_check.CALL


def cls(t):
    return 'b' if 'byval(' in t else abi_check.cls(t)


def parse(units, want_defs):
    defs, calls = {}, []
    for src, text in units:
        fn = None
        for l in text.split('\n'):
            if l.startswith('define'):
                m = DEF.match(l)
                if not m:
                    continue
                pre, fn, params = m.groups()
                if want_defs and 'internal' not in pre and 'linkonce' not in pre:
                    ps = abi_check.split_top(params)
                    ret = abi_check.rcls(abi_check.ATTR.sub('', pre).split()[-1]) if pre.split() else 'v'
                    defs[fn] = ([cls(p) for p in ps if p != '...'], '...' in ps, ret, src)
            elif not want_defs and ' call ' in l:
                m = CALL.search(l)
                if m:
                    calls.append((m.group(3), [cls(a) for a in abi_check.split_top(m.group(4))], src, fn,
                                  abi_check.rcls(m.group(2)), m.group(1) is not None))
    return defs, calls


def emit_all(entries, td):
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        res = list(ex.map(lambda e: abi_check.emit_ir(e, td), entries))
    out = []
    for src, ll in res:
        if os.path.exists(ll):
            out.append((src.split('/src/')[-1] if '/src/' in src else os.path.basename(src), open(ll, errors='replace').read()))
    return out


def main():
    game, gfx = sys.argv[1], sys.argv[2]
    gcc = [e for e in json.load(open(os.path.join(game, 'compile_commands.json')))
           if 'swv_layout_check' not in e['file'] and 'swv_game' in e.get('output', 'swv_game')]
    xcc = [e for e in json.load(open(os.path.join(gfx, 'compile_commands.json'))) if '/platform/gfx/src/' in e['file']]
    with tempfile.TemporaryDirectory() as td:
        bridge = emit_all(xcc, td)
        units = emit_all(gcc, td)
    defs, _ = parse(bridge, True)
    # the bridge's own C++-side names are swvg_*; the IR name is the asm label (the game symbol)
    defs = {k.lstrip('\x01'): v for k, v in defs.items()}
    _, calls = parse(units, False)
    bad = collections.defaultdict(list)
    ncalls = collections.Counter()
    for name, args, src, fn, ret, used in calls:
        if name not in defs:
            continue
        ncalls[name] += 1
        ps, va, dret, _ = defs[name]
        note = ''
        if dret in ('f', 'd') and ret not in ('f', 'd'):
            note = 'return: caller expects %s, bridge returns %s in st0 (x87 leak)' % (ret, dret)
        elif used and ret != dret and 'w' not in (ret,) and ret != 'v':
            note = 'return: caller reads %s, bridge returns %s' % (ret, dret)
        elif not va and args != ps:
            k = min(len(args), len(ps))
            if not (args[:k] == ps[:k] and len(args) >= len(ps)):
                note = 'args'
        if note:
            bad[name].append((src, fn, args, ps, note))
    n = 0
    for name in sorted(bad):
        for src, fn, a, p, note in bad[name]:
            n += 1
            print('%s in %s (%s): call %s  bridge %s  [%s]' % (name, src, fn, ''.join(x[0] for x in a) or '-',
                                                              ''.join(x[0] for x in p) or '-', note))
    print('# %d bridge functions called by the game (%d call sites); ABI-mismatched calls: %d in %d functions'
          % (len(ncalls), sum(ncalls.values()), n, len(bad)), file=sys.stderr)


if __name__ == '__main__':
    main()
