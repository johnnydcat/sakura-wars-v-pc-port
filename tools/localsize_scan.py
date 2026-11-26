#!/usr/bin/env python3
"""Static scan: a call passes the address of a stack local (alloca) that is smaller than what the callee
(transitively) reads or writes through that parameter. Input: LLVM IR (-O1 -fno-inline -emit-llvm -S) of the game
TUs. Per function and pointer parameter it computes the byte extent accessed at constant offsets (loads, stores,
memcpy/memset with constant length, i8 GEPs with constant offsets, ptrtoint/inttoptr round trips, and calls,
through the callee's own summary, to a fixpoint). Variable offsets are ignored (no finding, no extent)."""
import re, sys, glob, collections

files = sorted(glob.glob(sys.argv[1] + '/*.ll'))
SCAL = {'i1': 1, 'i8': 1, 'i16': 2, 'i32': 4, 'i64': 8, 'float': 4, 'double': 8, 'ptr': 4, 'half': 2, 'x86_fp80': 12}
ALIGN = {'i1': 1, 'i8': 1, 'i16': 2, 'i32': 4, 'i64': 8, 'float': 4, 'double': 8, 'ptr': 4, 'half': 2}

structs = {}
def split_top(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch in '{[<(':
            depth += 1
        elif ch in '}]>)':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip()); cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out

internal = set()
funcs = {}  # name -> (params, lines, file)
TYN = re.compile(r'(%(?:struct|union|class)\.[\w.$]+|%"[^"]+")')
for fid, f in enumerate(files):
    cur = None
    for line in open(f, errors='replace'):
        line = TYN.sub(lambda m: m.group(1).strip('"').replace('%', '%T') + '#' + str(fid), line)
        m = re.match(r"^(%\S+) = type (<?\{.*\}>?|\[.*\]|opaque)\s*$", line)
        if m:
            structs.setdefault(m.group(1), m.group(2))
            continue
        if line.startswith('define internal') or line.startswith('define private'):
            internal.add(re.search(r'@("?[^"(]+"?)\(', line).group(1).strip('"'))  # -O1 may rewrite their signatures
        if line.startswith('define '):
            m = re.search(r'@("?[^"(]+"?)\((.*)\)\s.*\{$', line) or re.search(r'@("?[^"(]+"?)\((.*)\)', line)
            name = m.group(1).strip('"')
            params = []
            for p in split_top(m.group(2)):
                toks = p.split()
                if toks and toks[0] != '...':
                    params.append((toks[0], toks[-1] if toks[-1].startswith('%') else None))
            cur = (name, params, [], f)
            continue
        if cur is not None:
            if line.startswith('}'):
                funcs[cur[0]] = cur
                cur = None
            else:
                cur[2].append(line.rstrip('\n'))

size_cache = {}
def tsize(t):
    t = t.strip()
    if t in SCAL:
        return SCAL[t], ALIGN.get(t, 4)
    if t in size_cache:
        return size_cache[t]
    m = re.match(r'^\[(\d+) x (.+)\]$', t)
    if m:
        s, a = tsize(m.group(2)); r = (int(m.group(1)) * s, a)
    elif re.match(r'^<(\d+) x (.+)>$', t):
        m = re.match(r'^<(\d+) x (.+)>$', t); s, a = tsize(m.group(2)); r = (int(m.group(1)) * s, int(m.group(1)) * s)
    elif t.startswith('<{') or t.startswith('{'):
        packed = t.startswith('<{')
        body = t[2:-2] if packed else t[1:-1]
        off, al = 0, 1
        for e in split_top(body):
            s, a = tsize(e)
            if not packed:
                off = (off + a - 1) // a * a
                al = max(al, a)
            off += s
        if not packed:
            off = (off + al - 1) // al * al
        r = (off, al)
    elif t.startswith('%'):
        d = structs.get(t)
        r = tsize(d) if d and d != 'opaque' else (0, 1)
    else:
        r = (0, 1)
    size_cache[t] = r
    return r

LOAD = re.compile(r'^\s*(%\S+) = load (?:volatile )?([^,]+), ptr (%[\w.]+)')
STORE = re.compile(r'^\s*store (?:volatile )?(.+?) (\S+), ptr (%[\w.]+)')
GEP8 = re.compile(r'^\s*(%\S+) = getelementptr (?:inbounds )?(?:nuw )?(?:nusw )?i8, ptr (%[\w.]+), i32 (-?\d+)$')
GEPT = re.compile(r'^\s*(%\S+) = getelementptr (?:inbounds )?(?:nuw )?(?:nusw )?(.+?), ptr (%[\w.]+), (.*)$')
P2I = re.compile(r'^\s*(%\S+) = ptrtoint ptr (%[\w.]+) to i32')
I2P = re.compile(r'^\s*(%\S+) = inttoptr i32 (%[\w.]+) to ptr')
ADD = re.compile(r'^\s*(%\S+) = add (?:nuw )?(?:nsw )?i32 (%[\w.]+), (-?\d+)$')
CALL = re.compile(r'call [^@]*@("?[\w.$]+"?)\((.*)\)')
ALLOCA = re.compile(r'^\s*(%\S+) = alloca (.+?), align \d+')

def gep_offset(ty, idxs):
    """constant offset of a typed GEP (all-constant indices), else None"""
    parts = split_top(idxs)
    vals = []
    for p in parts:
        m = re.match(r'^i\d+ (-?\d+)$', p)
        if not m:
            return None
        vals.append(int(m.group(1)))
    s, _ = tsize(ty)
    off = vals[0] * s
    t = ty
    for v in vals[1:]:
        t = t.strip()
        m = re.match(r'^\[(\d+) x (.+)\]$', t)
        if m:
            es, _ = tsize(m.group(2)); off += v * es; t = m.group(2); continue
        body = structs.get(t, t) if t.startswith('%') else t
        if body.startswith('{') or body.startswith('<{'):
            packed = body.startswith('<{')
            elems = split_top(body[2:-2] if packed else body[1:-1])
            o = 0
            for i, e in enumerate(elems):
                es, ea = tsize(e)
                if not packed:
                    o = (o + ea - 1) // ea * ea
                if i == v:
                    break
                o += es
            off += o; t = elems[v]; continue
        return None
    return off

def walk(lines, roots):
    """roots: {value: offset}. Returns list of (kind, offset, size_or_callee, argidx, line)"""
    vals = dict(roots)
    changed = True
    while changed:
        changed = False
        for l in lines:
            for rx in (GEP8, ADD):
                m = rx.match(l)
                if m and m.group(2) in vals and m.group(1) not in vals:
                    vals[m.group(1)] = vals[m.group(2)] + int(m.group(3)); changed = True
            m = GEPT.match(l)
            if m and m.group(3) in vals and m.group(1) not in vals and not GEP8.match(l):
                o = gep_offset(m.group(2), m.group(4))
                if o is not None:
                    vals[m.group(1)] = vals[m.group(3)] + o; changed = True
            for rx in (P2I, I2P):
                m = rx.match(l)
                if m and m.group(2) in vals and m.group(1) not in vals:
                    vals[m.group(1)] = vals[m.group(2)]; changed = True
    uses = []
    for l in lines:
        m = LOAD.match(l)
        if m and m.group(3) in vals:
            uses.append(('ld', vals[m.group(3)], tsize(m.group(2))[0], None, l)); continue
        m = STORE.match(l)
        if m and m.group(3) in vals:
            uses.append(('st', vals[m.group(3)], tsize(m.group(1))[0], None, l)); continue
        m = CALL.search(l)
        if m:
            callee = m.group(1).strip('"')
            args = split_top(m.group(2))
            for j, a in enumerate(args):
                v = a.split()[-1] if a.split() else ''
                if v in vals:
                    if callee.startswith('llvm.mem') and j == 0 or callee.startswith('llvm.memcpy') and j == 1 or callee.startswith('llvm.memmove') and j == 1:
                        mm = re.match(r'i32 (\d+)', args[2]) if len(args) > 2 else None
                        if mm:
                            uses.append(('mem', vals[v], int(mm.group(1)), None, l))
                    elif not callee.startswith('llvm.'):
                        uses.append(('call', vals[v], callee, j, l))
    return uses

# per-function param summaries
fparams = {}
for name, (n, params, lines, f) in funcs.items():
    roots = {}
    for i, (ty, v) in enumerate(params):
        if v and (ty == 'ptr' or ty == 'i32'):
            roots[v] = i
    fparams[name] = (params, lines)

summ = collections.defaultdict(dict)  # name -> {argidx: extent}
uses_cache = {}
for name, (params, lines) in fparams.items():
    if name in internal:
        continue
    per = {}
    for i, (ty, v) in enumerate(params):
        if v and ty in ('ptr', 'i32'):
            per[i] = walk(lines, {v: 0})
    uses_cache[name] = per

for it in range(12):
    changed = False
    for name, per in uses_cache.items():
        for i, uses in per.items():
            ext = 0
            for k, off, sz, j, l in uses:
                if k == 'call':
                    e = summ.get(sz, {}).get(j, 0)
                    if e:
                        ext = max(ext, off + e)
                else:
                    ext = max(ext, off + sz)
            if ext and summ[name].get(i, 0) < ext:
                summ[name][i] = ext; changed = True
    if not changed:
        break

findings = []
for name, (n, params, lines, f) in funcs.items():
    allocas = {}
    for l in lines:
        m = ALLOCA.match(l)
        if m:
            allocas[m.group(1)] = tsize(m.group(2))[0]
    for a, asz in allocas.items():
        if asz == 0:
            continue
        for k, off, sz, j, l in walk(lines, {a: 0}):
            if k == 'call':
                e = summ.get(sz, {}).get(j, 0)
                if e and off + e > asz:
                    findings.append((name, f, a, asz, off, sz, j, e))
            elif off + sz > asz or off < 0:
                findings.append((name, f, a, asz, off, k, None, sz))

seen = set()
for fnd in sorted(findings):
    key = fnd[:3] + fnd[5:7]
    if key in seen:
        continue
    seen.add(key)
    name, f, a, asz, off, callee, j, e = fnd
    print(f'{name}: local {a} ({asz} bytes) +{off} -> {callee} arg{j} accesses {e} bytes')
print(f'# {len(seen)} findings, {len(funcs)} functions', file=sys.stderr)
if len(sys.argv) > 2 and 0:
    for n in sys.argv[2:]:
        print(n, dict(summ.get(n, {})), [p for p in funcs[n][1]] if n in funcs else None, file=sys.stderr)
