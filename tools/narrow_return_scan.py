#!/usr/bin/env python3
"""Narrow-return ABI scan: functions defined to return s8/u8/s16/u16/bool whose callers read a full word.

Usage: narrow_return_scan.py BUILD_DIR [--list]

mwcc/PPC returns a narrow integer extended to the whole of r3 (`li r3, 1`, `extsh r3, r3`), so a caller that
declares the function `s32`/`u32`/`M2C_UNK` (or calls it through a pointer or vtable slot typed that way) reads
the right value on the Wii. i386 clang only defines the low part of eax in the callee (`mov $1, %ax`,
`sete %al`) and extends at the call site *if the call site's type is narrow*. A call site with a wide type reads
the stale high bits of eax.

Found this way (session 8): SlgThinkCtrl_GetThinkCost returns s16, the think controller reads vtable slot 0x54
as u32 (`value >= cost`), so no CPU unit could ever afford an attack on PC.

The scan compiles every game TU to LLVM IR at -O0 with the PC flags (the abi_check.py machinery) and reports
  D  direct calls that read an i32/ptr result (and use it) from a function whose definition returns i1/i8/i16;
  I  functions with an i1/i8/i16 result whose address is taken (vtable, table, callback): a pointer type cannot
     be matched to them mechanically, so each is listed for review (--list) unless recorded in REVIEWED_I.

Expected: D = 0, I = 0.
"""
import collections, concurrent.futures, json, os, re, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import abi_check as ac

NARROW = ('i1', 'i8', 'i16')
SYM = re.compile(r'@([\w.$]+|"[^"]+")')
DCALLEE = re.compile(r'call\s+[^@%(]*?(?:\([^)]*\)\s*)?@([\w.$]+|"[^"]+")\(')

# name -> evidence that every pointer type the function is reached through reads a narrow result
REVIEWED_I = {
}


def rettype(pre):
    t = ac.ATTR.sub('', pre).split()
    return t[-1] if t else 'void'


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

    defs = {}                              # name -> (ret type, src)
    taken = collections.defaultdict(set)   # name -> {src}
    calls = []                             # (callee, ret type read, used, src, fn)
    for src, text in units:
        fn = None
        uses = None
        lines = text.split('\n')
        body = []
        for l in lines + ['define void @__end()']:
            if l.startswith('define'):
                body = []
                m = ac.DEF.match(l)
                if not m:
                    fn = None
                    continue
                pre, fn, params = m.groups()
                if 'internal' not in pre and 'linkonce' not in pre:
                    defs[fn] = (rettype(pre), src)
                continue
            if l.startswith(('declare', '!', ';')):
                continue
            body.append(l)
            callee = None
            if ' call ' in l:
                m = ac.CALL.search(l)
                if m:
                    callee = m.group(3)
                    calls.append((callee, m.group(2), m.group(1), src, fn, body))
                else:
                    d = DCALLEE.search(l)
                    callee = d.group(1) if d else None
            names = SYM.findall(l)
            if callee is not None and callee in names:
                names.remove(callee)
            for n in names:
                taken[n].add(src)

    nd = ni = 0
    seen = set()
    for callee, rt, res_, src, fn, body in calls:
        if callee not in defs or defs[callee][0] not in NARROW or rt in NARROW or rt == 'void' or res_ is None:
            continue
        # is the SSA result used anywhere else in the function body?
        pat = re.compile(re.escape(res_) + r'(?![\w.])')
        if sum(len(pat.findall(x)) for x in body) < 2:
            continue
        key = (callee, src, fn)
        if key in seen:
            continue
        seen.add(key)
        nd += 1
        print('D %s in %s (%s): call reads %s, definition returns %s [%s]' % (callee, src, fn, rt, defs[callee][0],
                                                                         defs[callee][1]))
    for n in sorted(defs):
        if defs[n][0] in NARROW and taken.get(n):
            if n in REVIEWED_I:
                if '--list' in a:
                    print('I(reviewed) %s -> %s [%s]: %s' % (n, defs[n][0], defs[n][1], REVIEWED_I[n]))
                continue
            ni += 1
            print('I %s -> %s [%s] address taken in %s' % (n, defs[n][0], defs[n][1], ', '.join(sorted(taken[n])[:4])))
    print('# narrow-return: D %d direct calls reading a wide result, I %d unreviewed address-taken functions' % (nd, ni),
          file=sys.stderr)


if __name__ == '__main__':
    main()
