#!/usr/bin/env python3
"""List the external symbols the game objects (libswv_game.a) need but do not define themselves.

Usage: unresolved_symbols.py LIBSWV_GAME_A OUT.txt [--decomp DECOMP_DIR]

Undefined symbols over all members minus every symbol any member defines, grouped by SDK library / middleware.
Itanium names are demangled with llvm-cxxfilt; CodeWarrior-mangled names used as plain C identifiers in the decomp
(e.g. `Parse__Q44nw4r3snd6detail9MmlParserCFPQ44nw4r3snd6detail11MmlSeqTrackb`) are demangled by a small
CW demangler here. With --decomp, each symbol is also tagged with the decomp library whose sources define it
(RVL_SDK/nw4r/CRI/HBM/MSL_C/MetroTRK/Runtime), which is what the grouping prefers when available.
"""
import collections
import os
import re
import subprocess
import sys


def nm(lib):
    """(defined symbols, Counter of undefined symbol -> number of referencing members, member count)."""
    def run(*flags):
        return subprocess.run(['llvm-nm', '--format=just-symbols', '--print-file-name', *flags, lib],
                              capture_output=True, text=True, check=True).stdout.splitlines()
    defined = set()
    members = set()
    for line in run('--defined-only'):
        member, _, name = line.rpartition(': ')
        defined.add(name.strip())
        members.add(member)
    undef = collections.Counter()
    for line in run('--undefined-only'):
        member, _, name = line.rpartition(': ')
        undef[name.strip()] += 1
        members.add(member)
    return defined, undef, len(members)


# --- CodeWarrior demangler (enough for display) ------------------------------------------------------------------
CW_BASIC = {'v': 'void', 'b': 'bool', 'c': 'char', 's': 'short', 'i': 'int', 'l': 'long', 'x': 'long long',
            'f': 'float', 'd': 'double', 'w': 'wchar_t', 'e': '...', 'r': 'long double'}
CW_OPS = {'__ct': '{ctor}', '__dt': '{dtor}', '__nw': 'operator new', '__dl': 'operator delete',
          '__nwa': 'operator new[]', '__dla': 'operator delete[]', '__as': 'operator=', '__eq': 'operator==',
          '__ne': 'operator!=', '__vt': '{vtable}', '__pl': 'operator+', '__mi': 'operator-', '__ml': 'operator*',
          '__dv': 'operator/', '__vc': 'operator[]', '__cl': 'operator()'}


def cw_qualified(s, i):
    """Parse a CW qualified name at s[i]: digits+name, or Q<n> then n of them. Returns (parts, i)."""
    if i < len(s) and s[i] == 'Q':
        n = int(s[i + 1])
        i += 2
        parts = []
        for _ in range(n):
            p, i = cw_qualified(s, i)
            parts += p
        return parts, i
    m = re.match(r'\d+', s[i:])
    if not m:
        raise ValueError
    ln = int(m.group())
    i += len(m.group())
    return [s[i:i + ln]], i + ln


def cw_type(s, i):
    quals = ''
    while i < len(s) and s[i] in 'CVU':
        quals += {'C': 'const ', 'V': 'volatile ', 'U': 'unsigned '}[s[i]]
        i += 1
    if s[i] == 'P':
        t, i = cw_type(s, i + 1)
        return quals + t + '*', i
    if s[i] == 'R':
        t, i = cw_type(s, i + 1)
        return quals + t + '&', i
    if s[i] == 'F':
        args, i = cw_args(s, i + 1)
        ret = ''
        if i < len(s) and s[i] == '_':
            ret, i = cw_type(s, i + 1)
        return '%s(*)(%s)' % (ret, ', '.join(args)), i
    if s[i] == 'A':
        m = re.match(r'A(\d+)_', s[i:])
        i += len(m.group())
        t, i = cw_type(s, i)
        return '%s[%s]' % (t, m.group(1)), i
    if s[i] in CW_BASIC:
        return quals + CW_BASIC[s[i]], i + 1
    parts, i = cw_qualified(s, i)
    return quals + '::'.join(parts), i


def cw_args(s, i):
    args = []
    while i < len(s) and s[i] != '_':
        t, i = cw_type(s, i)
        args.append(t)
    return args, i


def cw_demangle(name):
    m = re.match(r'^(.+?)__(?=(?:Q\d|\d|F|C))', name[2:] if name.startswith('__') else name)
    if not m:
        return None
    try:
        base = m.group(1)
        if name.startswith('__'):
            base = '__' + base
        i = len(base) + 2
        s = name
        cls = []
        if i < len(s) and (s[i] == 'Q' or s[i].isdigit()):
            cls, i = cw_qualified(s, i)
        const = ''
        if i < len(s) and s[i] == 'C':
            const = ' const'
            i += 1
        fname = CW_OPS.get(base, base)
        if fname == '{ctor}' and cls:
            fname = cls[-1]
        elif fname == '{dtor}' and cls:
            fname = '~' + cls[-1]
        full = '::'.join(cls + [fname])
        if i < len(s) and s[i] == 'F':
            args, i = cw_args(s, i + 1)
            return '%s(%s)%s' % (full, ', '.join(a for a in args if a != 'void'), const)
        if i == len(s):
            return full
        return None
    except (ValueError, IndexError, AttributeError, TypeError):
        return None


def demangle_all(names):
    itanium = [n for n in names if n.startswith('_Z')]
    res = {}
    if itanium:
        out = subprocess.run(['llvm-cxxfilt'], input='\n'.join(itanium), capture_output=True, text=True).stdout
        for n, d in zip(itanium, out.splitlines()):
            res[n] = d
    for n in names:
        if n not in res:
            d = cw_demangle(n)
            res[n] = d if d else n
    return res


# --- where the decomp defines a symbol ---------------------------------------------------------------------------
def decomp_definitions(decomp):
    """Map symbol -> decomp library (from the dtk symbols.txt and the per-library source split)."""
    owner = {}
    cfg = os.path.join(decomp, 'config', 'SAKENS')
    splits = os.path.join(cfg, 'splits.txt')
    symbols = os.path.join(cfg, 'symbols.txt')
    if not (os.path.exists(splits) and os.path.exists(symbols)):
        return owner
    # splits.txt: "<unit>:" header lines followed by "\t.text start:0x... end:0x..."
    ranges = []
    unit = None
    for line in open(splits):
        if line and not line[0].isspace() and line.rstrip().endswith(':'):
            unit = line.strip()[:-1]
            continue
        m = re.match(r'\s+(\.\w+)\s+start:0x([0-9A-Fa-f]+)\s+end:0x([0-9A-Fa-f]+)', line)
        if m and unit:
            ranges.append((int(m.group(2), 16), int(m.group(3), 16), unit))
    ranges.sort()
    import bisect
    starts = [r[0] for r in ranges]
    for line in open(symbols):
        m = re.match(r'(\S+)\s*=\s*\.\w+:0x([0-9A-Fa-f]+)', line)
        if not m:
            continue
        addr = int(m.group(2), 16)
        k = bisect.bisect_right(starts, addr) - 1
        if k >= 0 and ranges[k][0] <= addr < ranges[k][1]:
            u = ranges[k][2]
            lib = u.split('/')[0]
            owner[m.group(1)] = (lib, u)
    return owner


# --- grouping ------------------------------------------------------------------------------------------------------
SDK_PREFIXES = [
    ('OS (os)', r'^_*(OS|__OS|OSi|PPC|__PPC|SystemCall|__Sys|EXI|__EXI|SI|__SI|IPC|__IPC|IOS_|__ios|ISFS_|__ISFS|ES_|__ES|STM|__STM|NWC24|__NWC24|BUS|__BUS|DB|__DB|__init|__start|__fini|__ctor|__dtor)'),
    ('GX (gx)', r'^_*(GX|__GX|GDi?|__GD|wgPipe|swv_wgp_|__cpReg|__peReg|__piReg|__memReg)'),
    ('VI (vi)', r'^_*(VI|__VI)'),
    ('DVD (dvd)', r'^_*(DVD|__DVD|dvd)'),
    ('AX/AI/DSP/MIX (sound)', r'^_*(AX|__AX|AI|__AI|DSP|__DSP|MIX|__MIX|SYN|__SYN|SEQ|__SEQ|AR|__AR)'),
    ('WPAD/KPAD/WUD/PAD (input)', r'^_*(WPAD|__WPAD|KPAD|__KPAD|WUD|__WUD|PAD|__PAD|WBC|__WBC|BTA|bta|BTM|btm|bte|L2CA|SDP|__SDP|WENC|__WENC)'),
    ('NAND/CNT/ARC (storage)', r'^_*(NAND|__NAND|CNT|__CNT|ARC|__ARC|FS|CARD|__CARD)'),
    ('SC (sc)', r'^_*(SC|__SC)'),
    ('TPL (tpl)', r'^_*(TPL|__TPL)'),
    ('MEM (mem)', r'^_*(MEM|__MEM)'),
    ('MTX/VEC/PSMTX (mtx)', r'^_*(MTX|PSMTX|C_MTX|VEC|PSVEC|C_VEC|QUAT|PSQUAT|C_QUAT|MTX44)'),
    ('Other RVL SDK (ESP/USB/RFL/NET/...)', r'^_*(ESP|__ESP|USB|__USB|UUSB|RFL|__RFL|NET|SO|__SO|WiiConnect|EUART|__EUART|THP|__THP|VF|__VF|LC|__LC|CX|__CX)'),
]


LIBC_FIRST = {'memcpy', 'memset', 'memmove', 'memcmp', 'bcmp', 'strlen', 'strcpy', 'strcmp', '__fill_mem'}


def classify(name, dem, owner):
    if name in LIBC_FIRST:
        return 'libc / MSL_C'
    if name.startswith(('_ZTV', '_ZTI', '_ZTS')) and not name.startswith('_ZTVN10__cxxabiv'):
        return 'other: Itanium-mangled C++ (game classes; see notes on vtables / mangling)'
    o = owner.get(name)
    if o:
        lib = o[0]
        if lib == 'RVL_SDK':
            sub = o[1].split('/')[1] if '/' in o[1] else ''
            for title, rx in SDK_PREFIXES:
                if re.match(rx, name):
                    return title
            return 'Other RVL SDK (%s)' % sub
        if lib == 'nw4r':
            return 'nw4r::'
        if lib == 'CRI':
            return 'CRI (ADX/AFS/Sofdec mw*)'
        if lib == 'HBM':
            return 'HBM (Home Button Menu)'
        if lib == 'MSL_C':
            return 'libc / MSL_C'
        if lib == 'Runtime.PPCEABI.H':
            return 'C++ / CW runtime'
        if lib == 'MetroTRK':
            return 'MetroTRK (debugger)'
    if name in ('_GLOBAL_OFFSET_TABLE_', '__stack_chk_fail', '__stack_chk_fail_local', '__stack_chk_guard') or \
            re.match(r'^__(u?divdi3|u?moddi3|ashldi3|ashrdi3|lshrdi3|fix\w*|float\w*|mul\w*di3|x86\.get_pc_thunk\.\w+)$', name):
        return 'toolchain (libgcc / compiler-rt / glibc, provided by the host link)'
    if 'nw4r' in dem or 'nw4r' in name:
        return 'nw4r::'
    if re.match(r'^(ADX|adx|ADXT|ADXF|ADXM|ADXSTM|AFS|afs|mw|MW|SFD|sfd|SFX|sfx|SFH|sfh|SFB|sfb|SFS|sfs|SFT|sft|SFU|sfu|SUD|sud|cri|CRI|SJ|sj|DTX|dtx|LSC|lsc|ADXB|ahx|AHX|MPV|mpv|MPS|mps|HTX|SVM|svm|UTY|uty|xeci|XECI|MWSFD|mwsfd|CVF|cvf|mfci|MFCI|wxci|WXCI|SKG|skg)', name):
        return 'CRI (ADX/AFS/Sofdec mw*)'
    if re.match(r'^(HBM|__HBM|homebutton|HomeButton)', name) or '9HomeButton' in name or 'homebutton' in dem:
        return 'HBM (Home Button Menu)'
    for title, rx in SDK_PREFIXES:
        if re.match(rx, name):
            return title
    if re.match(r'^(__construct|__destroy|__ptmf|__register_global_object|__destroy_global_chain|__cvt_|__div2|__mod2|__shr2|__shl2|__save|__rest|_save|_rest|__dl__|__nw__|__dla__|__nwa__|__vt__|__RTTI|__init_cpp|__fini_cpp|__pure_virtual|__cxa_|__gxx_|_Unwind|__dynamic_cast|__throw|__end__catch|__unexpected|__terminate|__copy|__dt__26__partial_array_destructor|__ptr|__ct__|__dt__)', name) \
            or re.match(r'^(_Znw|_Zna|_Zdl|_Zda|_ZTV|_ZTI|_ZTS|_ZTVN10__cxxabiv)', name):
        return 'C++ / CW runtime'
    libc = {'memcpy', 'memset', 'memmove', 'memcmp', 'memchr', 'strlen', 'strcpy', 'strncpy', 'strcat', 'strncat',
            'strcmp', 'strncmp', 'strchr', 'strrchr', 'strstr', 'strtol', 'strtoul', 'strtod', 'atoi', 'atof', 'atol',
            'sprintf', 'snprintf', 'vsprintf', 'vsnprintf', 'printf', 'vprintf', 'sscanf', 'puts', 'putchar',
            'fprintf', 'abs', 'labs', 'rand', 'srand', 'qsort', 'bsearch', 'malloc', 'free', 'calloc', 'realloc',
            'exit', 'abort', 'toupper', 'tolower', 'isdigit', 'isalpha', 'isspace', 'isupper', 'islower',
            'isalnum', 'isxdigit', 'wcslen', 'mbstowcs', 'wcstombs', 'strspn', 'strcspn', 'strpbrk', 'strtok',
            '__va_arg', 'errno', '__errno', 'fflush', 'fwrite', 'fread', 'fopen', 'fclose', 'stdout', 'stderr',
            '__stdio_exit', '__ctype_map', '__lower_map', '__upper_map', 'wcscpy', 'swprintf', 'vswprintf'}
    libm = r'^(sin|cos|tan|asin|acos|atan|atan2|sinf|cosf|tanf|asinf|acosf|atanf|atan2f|sqrt|sqrtf|pow|powf|exp|expf|log|logf|log10|log10f|fmod|fmodf|floor|floorf|ceil|ceilf|fabs|fabsf|frexp|ldexp|modf|modff|sinh|cosh|tanh|__fpclassify\w*|__signbit\w*|nan|copysign|scalbn|hypot|rint|round\w*|trunc\w*|__kernel_\w+|__ieee754_\w+)$'
    if name in libc or re.match(libm, name):
        return 'libc / MSL_C'
    if re.match(r'^(fn|lbl|func|sym|jumptable|data|gap)_[0-9A-Fa-f]{8}', name):
        return 'other: game data/code the decomp has not converted to C (fn_/lbl_ still in dtk asm) or defined under a C++ name'
    if name.startswith('_Z'):
        return 'other: Itanium-mangled C++ (game classes; see notes on vtables / mangling)'
    if re.search(r'__\w*F', name) or re.search(r'__Q\d', name) or re.search(r'__\d+\w', name):
        return 'other: CW-mangled C++ names (defined in C++ by their owner -> Itanium mangling mismatch?)'
    return 'other'


def main():
    lib, out = sys.argv[1], sys.argv[2]
    decomp = None
    if '--decomp' in sys.argv:
        decomp = sys.argv[sys.argv.index('--decomp') + 1]
    defined, undef, nmembers = nm(lib)
    unresolved = sorted(n for n in undef if n not in defined)
    dem = demangle_all(unresolved)
    owner = decomp_definitions(decomp) if decomp else {}
    groups = collections.defaultdict(list)
    for n in unresolved:
        groups[classify(n, dem[n], owner)].append(n)
    order = [t for t, _ in SDK_PREFIXES] + ['Other RVL SDK (os)', 'nw4r::', 'CRI (ADX/AFS/Sofdec mw*)', 'HBM (Home Button Menu)',
                                            'libc / MSL_C', 'C++ / CW runtime', 'MetroTRK (debugger)']
    keys = sorted(groups, key=lambda k: (order.index(k) if k in order else len(order), k))
    with open(out, 'w') as f:
        f.write('# Unresolved external symbols of the game objects (libswv_game.a)\n')
        f.write('# = undefined in some game object and defined in none. Generated by tools/unresolved_symbols.py.\n')
        f.write('# Total: %d symbols (%d game objects define %d symbols).\n' % (len(unresolved), nmembers, len(defined)))
        f.write('# Columns: symbol  [demangled]  (number of referencing objects)\n#\n# Summary\n')
        for k in keys:
            f.write('#   %-72s %5d\n' % (k, len(groups[k])))
        for k in keys:
            f.write('\n## %s  (%d)\n' % (k, len(groups[k])))
            for n in sorted(groups[k], key=str.lower):
                d = dem[n]
                f.write('%s%s  (%d)\n' % (n, ('  [%s]' % d) if d != n else '', undef[n]))
    for k in keys:
        print('%-72s %5d' % (k, len(groups[k])))
    print('total', len(unresolved))


if __name__ == '__main__':
    main()
