#!/usr/bin/env python3
"""Build-time source transform for game TUs that a macro cannot adapt (PC port, workstream A).

Usage: pc_xform.py IN OUT [--cxx]
       pc_xform.py --scan OUT.cmake SRC... -I INCDIR...

--scan finds the TUs that need the transform and writes them to OUT.cmake as two CMake lists:
SWV_XFORM_CXX (.c files that mwcc compiled partly as C++, directly or through a header that does
`#pragma cplusplus on`) and SWV_XFORM_PLAIN (files with only `.ctors` entries).

It is applied only to the files that need it (see cmake/game.cmake) and writes a copy into the build
tree; the decomp sources are not modified. `#line` directives keep diagnostics and debug info pointing
at the original file.

1. `#pragma cplusplus on|off|reset` (and `#pragma push`/`pop`, which save it) switch mwcc between C and
   C++ inside one .c file. Clang cannot switch languages, so such a file is compiled as C++ and every
   region that mwcc compiled as C is wrapped in `extern "C" { ... }` so its functions keep their C
   (unmangled) names. In those C regions a file-scope `const` object definition gets `extern`, because
   C++ would otherwise give it internal linkage.
2. `__declspec(section ".ctors")` marks a static-initialiser pointer; it becomes an `.init_array` entry
   (`used`, so it survives optimisation; the section name is pc_compat.h's `SWV_CTORS_SECTION`, `.CRT$XCU`
   on Windows). Every other `__declspec(section ...)` is dropped by pc_compat.h.
"""
import os
import re
import sys

PRAGMA_RE = re.compile(r'^\s*#\s*pragma\s+(\w+)(?:\s+(\w+))?')
CTORS_RE = re.compile(r'__declspec\s*\(\s*section\s+"\.ctors"\s*\)')
CONST_DEF_RE = re.compile(r'^(?!static\b|extern\b|typedef\b|#)(?=[A-Za-z_])')


def strip_attrs(s):
    s = re.sub(r'__attribute__\s*\(\(.*?\)\)', ' ', s)
    s = re.sub(r'__declspec\s*\([^)]*\)', ' ', s)
    return s


def needs_extern(line):
    """A file-scope `const` object definition starting at column 0 (C linkage semantics)."""
    if not CONST_DEF_RE.match(line):
        return False
    s = strip_attrs(line.split('//')[0].split('/*')[0])
    eq = s.find('=')
    if eq < 0:
        return False
    head = s[:eq]
    if '(' in head or '{' in head or ';' in head:
        return False
    if not re.search(r'\bconst\b', head):
        return False
    # `const T *p = ...` is a non-const pointer (already external); only a const object matters, but
    # adding `extern` to a definition with an initializer is harmless either way.
    return True


INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')


def scan(argv):
    out = argv[0]
    args = argv[1:]
    srcs, incs = [], []
    cur = srcs
    for a in args:
        if a == '-I':
            cur = incs
        else:
            cur.append(a)
    header_cache = {}

    def resolve(name, from_dir):
        for d in [from_dir] + incs:
            p = os.path.join(d, name)
            if os.path.isfile(p):
                return os.path.normpath(p)
        return None

    def read(path):
        with open(path, encoding='utf-8', errors='surrogateescape') as f:
            return f.read().split('\n')

    def header_switches(path, seen):
        """True if the header (or one it includes) turns `#pragma cplusplus on`."""
        if path in header_cache:
            return header_cache[path]
        if path in seen:
            return False
        seen.add(path)
        res = False
        for l in read(path):
            m = PRAGMA_RE.match(l)
            if m and m.group(1) == 'cplusplus' and m.group(2) == 'on':
                res = True
                break
            m = INCLUDE_RE.match(l)
            if m:
                h = resolve(m.group(1), os.path.dirname(path))
                if h and header_switches(h, seen):
                    res = True
                    break
        header_cache[path] = res
        return res

    cxx, plain = [], []
    for src in srcs:
        lines = read(src)
        mixed = False
        if src.endswith('.c'):
            mixed = header_switches(src, set())
        ctors = any(CTORS_RE.search(l) for l in lines)
        if mixed:
            cxx.append(src)
        elif ctors:
            plain.append(src)
    with open(out + '.tmp', 'w') as f:
        f.write('set(SWV_XFORM_CXX\n%s)\n' % ''.join('  "%s"\n' % s for s in cxx))
        f.write('set(SWV_XFORM_PLAIN\n%s)\n' % ''.join('  "%s"\n' % s for s in plain))
    os.replace(out + '.tmp', out)


def main():
    if sys.argv[1] == '--scan':
        return scan(sys.argv[2:])
    src, dst = sys.argv[1], sys.argv[2]
    force_cxx = '--cxx' in sys.argv[3:]
    with open(src, encoding='utf-8', errors='surrogateescape') as f:
        lines = f.read().split('\n')
    if lines and lines[-1] == '':
        lines.pop()

    is_c = src.endswith('.c')
    has_cpp_pragma = any(PRAGMA_RE.match(l) and PRAGMA_RE.match(l).group(1) == 'cplusplus'
                         and PRAGMA_RE.match(l).group(2) == 'on' for l in lines)
    wrap = is_c and (has_cpp_pragma or force_cxx)

    out = ['#line 1 "%s"' % src]
    cpp = not is_c            # current language mode of mwcc
    cpp_stack = []            # for `#pragma cplusplus reset`
    push_stack = []           # for `#pragma push` / `pop`
    in_extern_c = False

    def comment(line):
        """The pragma line as a /* */ comment (inner comment markers neutralised), keeping 1 output line per input."""
        return '/* %s */' % line.strip().replace('/*', '/ *').replace('*/', '* /')

    depth = 0                 # file-level brace depth: a switch inside a function body takes effect after it
    in_comment = False
    pp_stack = []             # True while in an #else/#elif branch: its braces are not counted

    def brace_delta(line):
        nonlocal in_comment
        d = 0
        i, n = 0, len(line)
        while i < n:
            c = line[i]
            if in_comment:
                if line.startswith('*/', i):
                    in_comment = False
                    i += 2
                else:
                    i += 1
                continue
            if line.startswith('/*', i):
                in_comment = True
                i += 2
                continue
            if line.startswith('//', i):
                break
            if c in '"\'':
                q = c
                i += 1
                while i < n and line[i] != q:
                    i += 2 if line[i] == '\\' else 1
                i += 1
                continue
            if c == '{':
                d += 1
            elif c == '}':
                d -= 1
            i += 1
        return d

    def toggle(new_cpp):
        """Switch mode; returns the text that opens/closes the extern "C" block (appended on the same line).
        Inside a brace scope (a function body) the switch is deferred until the scope closes."""
        nonlocal in_extern_c, cpp
        cpp = new_cpp
        if not wrap or depth > 0:
            return ''
        want = not cpp
        if want and not in_extern_c:
            in_extern_c = True
            return ' extern "C" {'
        if not want and in_extern_c:
            in_extern_c = False
            return ' } /* extern "C" */'
        return ''

    if wrap:
        out.append('extern "C" {')
        out.append('#line 1 "%s"' % src)
        in_extern_c = True

    for i, line in enumerate(lines, start=1):
        m = PRAGMA_RE.match(line)
        if m:
            name, arg = m.group(1), m.group(2)
            if name == 'cplusplus':
                extra = ''
                if arg == 'on':
                    cpp_stack.append(cpp)
                    extra = toggle(True)
                elif arg == 'off':
                    cpp_stack.append(cpp)
                    extra = toggle(False)
                elif arg == 'reset':
                    extra = toggle(cpp_stack.pop() if cpp_stack else (not is_c))
                out.append(comment(line) + extra)
                continue
            if name == 'push':
                push_stack.append((cpp, list(cpp_stack)))
            elif name == 'pop' and push_stack:
                old_cpp, cpp_stack = push_stack.pop()
                extra = toggle(old_cpp)
                out.append(comment(line) + extra if extra else line)
                continue
        line = CTORS_RE.sub('__attribute__((used, section(SWV_CTORS_SECTION)))', line)
        if wrap and in_extern_c and needs_extern(line):
            line = 'extern ' + line
        pp = re.match(r'\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b', line)
        if pp:
            d = pp.group(1)
            if d.startswith('if'):
                pp_stack.append(False)
            elif d in ('elif', 'else') and pp_stack:
                pp_stack[-1] = True
            elif d == 'endif' and pp_stack:
                pp_stack.pop()
        elif not line.lstrip().startswith('#') and not any(pp_stack):
            was = depth
            depth += brace_delta(line)
            if was > 0 and depth <= 0:
                depth = 0
                line += toggle(cpp)          # apply a switch deferred inside the scope that just closed
        out.append(line)

    if in_extern_c:
        out.append('} /* extern "C" */')

    with open(dst, 'w', encoding='utf-8', errors='surrogateescape') as f:
        f.write('\n'.join(out) + '\n')


if __name__ == '__main__':
    main()
