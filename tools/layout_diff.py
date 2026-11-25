#!/usr/bin/env python3
"""Compare the record layouts of the game TUs between two PC builds (workstream H: i686 Linux vs i686 Windows).

Usage: layout_diff.py REF_BUILD OTHER_BUILD [--all] [--jobs N] [--filter RE]

REF_BUILD / OTHER_BUILD: configured build trees with compile_commands.json (GNU-driver clang or clang-cl
commands; both are understood). Every swv_game TU (plus the layout-check TUs) is compiled with
`-fsyntax-only -fdump-record-layouts-simple` using that build's own command line, and the size, alignment and
field offsets (in bits, so bitfields are covered) of every record clang lays out are compared per TU.

The Linux build is the reference: its layouts are the ones proven against mwcc (swv_layout_check.c,
swv_cxx_layout_check.cpp, cxx_vconvert.py pcprobe). The MSVC x86 ABI lays out bitfields (a new storage unit
whenever the declared type's size changes, and a bitfield unit is never shared with a following non-bitfield
member), C++ classes (no tail-padding reuse, different empty-base rules) and `long double` differently from
i386 SysV, so any difference printed here is a real Windows layout bug. 0 differences is the expected result.

  --all      also list records that only one side laid out (normally just noise from #ifdef _WIN32 code)
  --filter   only TUs whose path matches RE
Exit status: 1 if a layout differs.
"""
import concurrent.futures, json, os, re, shlex, subprocess, sys

REC = re.compile(r'\*\*\* Dumping AST Record Layout\nType: (.*?)\n\nLayout: <ASTRecordLayout\n(.*?)(?=\n\n|\Z)', re.S)


def is_cl(args):
    return os.path.basename(args[0]).startswith('clang-cl') or os.path.basename(args[0]).lower() == 'cl.exe'


def dump_cmd(entry):
    args = shlex.split(entry['command']) if 'command' in entry else list(entry['arguments'])
    cl = is_cl(args)
    out, skip = [], False
    for a in args:
        if skip:
            skip = False
            continue
        if a in ('-o', '-MF', '-MT'):
            skip = True
        elif a in ('-c', '/c', '-MD', '--') or a == entry['file']:
            continue
        elif cl and (a.startswith(('/Fo', '/Fd', '-Fo', '-Fd', '-clang:-M', '/clang:-M'))):
            continue
        else:
            out.append(a)
    if cl:
        out += ['/clang:-fsyntax-only', '-w', '-Xclang', '-fdump-record-layouts-simple', '--', entry['file']]
    else:
        out += ['-fsyntax-only', '-w', '-Xclang', '-fdump-record-layouts-simple', entry['file']]
    return out


def key(path):
    """TU identity across build trees: the decomp-relative path (generated copies under swv_game_gen/ map to their
    source; *.cpp generated from *.c too)."""
    p = path.replace('\\', '/')
    for mark in ('/swv_game_gen/', '/src/'):
        if mark in p:
            p = p.split(mark)[-1]
            break
    else:
        p = os.path.basename(p)
    return re.sub(r'\.cpp$', '.c', p) if '/swv_game_gen/' in path.replace('\\', '/') else p


def layouts(entry):
    r = subprocess.run(dump_cmd(entry), cwd=entry['directory'], capture_output=True, text=True, errors='replace')
    recs = {}
    for name, body in REC.findall(r.stdout):
        name = re.sub(r'\(unnamed (struct|union|class) at [^)]*?([^/\\)]+:\d+:\d+)\)', r'(unnamed \1 at \2)', name)
        # DataSize (the Itanium size without tail padding) has no MSVC counterpart: compare size, alignment and
        # base / field offsets only.
        body = re.sub(r'\s*DataSize:\d+', '', body).replace('>', '')
        recs[name] = ' '.join(body.split())
    return recs, (r.returncode, r.stderr[-2000:])


def game_entries(build):
    cc = json.load(open(os.path.join(build, 'compile_commands.json')))
    out = {}
    for e in cc:
        o = e.get('output', '')
        if 'swv_game.dir' in o or 'swv_game.dir' in e.get('command', ''):
            if e['file'].endswith(('.c', '.cpp')) and 'swv_cxx_thunks' not in e['file']:
                out[key(e['file'])] = e
    return out


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        sys.exit(__doc__)
    ref, oth = game_entries(a[0]), game_entries(a[1])
    jobs = int(a[a.index('--jobs') + 1]) if '--jobs' in a else os.cpu_count() or 4
    flt = re.compile(a[a.index('--filter') + 1]) if '--filter' in a else None
    keys = sorted(k for k in set(ref) & set(oth) if not flt or flt.search(k))
    only = sorted(set(ref) ^ set(oth))
    if only:
        print('# TUs in only one build: %d (%s)' % (len(only), ', '.join(only[:8])), file=sys.stderr)
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        R = dict(zip(keys, ex.map(lambda k: layouts(ref[k]), keys)))
        O = dict(zip(keys, ex.map(lambda k: layouts(oth[k]), keys)))
    ndiff, nrec, seen = 0, 0, {}
    for k in keys:
        (r, rerr), (o, oerr) = R[k], O[k]
        for side, (rc, err) in (('ref', rerr), ('other', oerr)):
            if rc != 0:
                print('%s: %s compile failed: %s' % (k, side, err.strip().splitlines()[-1] if err.strip() else rc))
        for name in sorted(set(r) & set(o)):
            nrec += 1
            if r[name] != o[name]:
                if seen.get(name) == (r[name], o[name]):
                    continue        # same difference already reported from another TU
                seen[name] = (r[name], o[name])
                ndiff += 1
                print('DIFF %s [%s]\n  ref:   %s\n  other: %s' % (name, k, r[name], o[name]))
        if '--all' in a:
            for name in sorted(set(r) ^ set(o)):
                print('ONLY-%s %s [%s]' % ('ref' if name in r else 'other', name, k))
    print('# %d TUs, %d record layouts compared, %d distinct differences' % (len(keys), nrec, ndiff), file=sys.stderr)
    sys.exit(1 if ndiff else 0)


if __name__ == '__main__':
    main()
