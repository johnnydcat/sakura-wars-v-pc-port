#!/usr/bin/env python3
# save_unlock.py SAVEDIR [--routes all|NAME,...] [--cg] [--movies] [--bromides] [--extras] [--all] [--dry-run]
#                [--show] [--marks] [--tables-from PATH]
#
# Edits the system part of the game's save (SAVEDIR/savefile.dat) so that the gallery of "The Free & Easy Day
# in N.Y." is open: routes recorded as cleared, event pictures, movies, bromides, music. It sets the flags the
# game itself sets (docs/save_format.md lists them and where each comes from) and nothing else: the save slots,
# the suspend data, the options and every flag it does not know stay as they are.
#
#   SAVEDIR          the save folder, the one with savefile.dat (the game's --save DIR; default on Linux
#                    ~/.local/share/SakuraWarsV/save, on Windows %APPDATA%\SakuraWarsV\save), e.g.
#                    tools/save_unlock.py ~/.local/share/SakuraWarsV/save --show
#   --routes LIST    record endings as seen: "all", or a comma list of gemini, cheiron, rosita, diana, subaru,
#                    ratchet (the six endings) and ratchet-event, cherry, anri (the three episode 8 events that
#                    add partners for the photo outings). Also marks the game as cleared, which is what turns
#                    "The Free & Easy Day in N.Y." into the full day with the theater
#   --cg             every event picture of the seven picture galleries (197 entries)
#   --movies         the movies that are locked at first: the six ending movies and their six partner movies
#                    (these are tied to the endings, so the six endings are recorded too) and the seven joint
#                    attacks of the Super Attack list
#   --bromides       every bromide, with the two pages that only passwords open
#   --extras         the other password rewards: six ringtones, the costume event, the "Episode 0" flag
#   --all            all of the above
# The sound gallery has no locks. The photo album shows photos taken with the Cameratron on a photo outing of
# the free day; they are scene data, not flags, and this tool does not make any.
#   --dry-run        print the changes, write nothing
#   --show           print what the save holds (system flags, slots, read marks per script) and exit
#   --marks          as --show, and list which messages of each script are marked as read
#   --tables-from P  where to take the game's save scrambling tables and the event picture lists from (they are
#                    game data and not in this repository): the game program (sakurawars5 on Linux, swvgame.dll or
#                    a single sakurawars5.exe on Windows), the Wii main.dol, or the decompilation's
#                    src/auto/text_8000D868.cpp (the lists then come from text_800E57D4.cpp next to it). Default:
#                    $SWV_DECOMP_DIR or the decompilation checkout next to the port, then sakurawars5[.exe] /
#                    swvgame.dll in the port's build-g, then next to this script and in the current directory.
#
# Before anything is written, savefile.dat is copied to savefile.dat.bak-YYYYMMDD-HHMMSS in the same folder;
# without that copy nothing is changed. To revert, copy it back. The file is replaced in one step (written
# next to it, then renamed). Saves of the PC port (little-endian values) and of the Wii (big-endian, as in
# Dolphin's title/00010000/53414b45/data) are both understood.
import argparse, os, re, shutil, struct, sys, time

FILE_SIZE = 0x53100
BODY_OFF, BODY_LEN = 0x10, 0x530F0        # what the file checksum covers
CRYPT_OFF, CRYPT_LEN = 5, 0x530FB         # what is scrambled (key: the byte at 4)
SYS_OFF, SYS_LEN = 0x24, 0xD3A0           # "ASVS" block
SLOT_OFF, SLOT_LEN, SLOT_COUNT = 0xD3C4, 0x11CC, 48
SUSPEND_OFF = 0x42A04
TAG_INT, TAG_FLOAT, TAG_RAW = 0xE6CD, 0xEFE8, 0x59EF


class SaveError(Exception):
    pass


# ---------------------------------------------------------------- scrambling tables (game data, read at run time)

def _perm3(b):
    return len(b) == 0x300 and all(len(set(b[t * 256:(t + 1) * 256])) == 256 for t in range(3))


def _inverse(enc):
    dec = bytearray(0x300)
    for t in range(3):
        for i in range(256):
            dec[t * 256 + enc[t * 256 + i]] = i
    return bytes(dec)


def _tables_from_source(text):
    m = re.search(r'GnkEncryptTable\[0x300\]\s*=\s*\{(.*?)\};', text, re.S)
    if not m:
        return None
    enc = bytes(int(x, 0) for x in re.findall(r'0x[0-9A-Fa-f]+|\b\d+\b', m.group(1)))
    return enc if _perm3(enc) else None


def _tables_from_binary(data):
    # The encrypt table (three permutations of 0..255) is followed by the decrypt table (their inverses).
    # Look at 32-byte blocks: inside a permutation every block has 32 different bytes.
    n = len(data)
    run = 0
    for o in range(0, n - 32, 32):
        if len(set(data[o:o + 32])) == 32:
            run += 1
            continue
        if run >= 6:
            lo = max(0, o - run * 32 - 32)
            for s in range(lo, min(o, n - 0x600)):
                if len(set(data[s:s + 256])) == 256 and _perm3(data[s:s + 0x300]) \
                        and data[s + 0x300:s + 0x600] == _inverse(data[s:s + 0x300]):
                    return bytes(data[s:s + 0x300])
        run = 0
    return None


def load_tables(explicit):
    here = os.path.dirname(os.path.abspath(__file__))
    if explicit:
        cands = [explicit]
    else:
        decomp = os.environ.get('SWV_DECOMP_DIR') or os.path.join(here, '..', '..', 'sakura-wars-so-long-my-love-sakens')
        cands = [os.path.join(decomp, 'src', 'auto', 'text_8000D868.cpp')]
        for d in (os.path.join(here, '..', 'build-g'), here, os.path.join(here, '..'), os.getcwd()):
            cands += [os.path.join(d, 'sakurawars5'), os.path.join(d, 'sakurawars5.exe'), os.path.join(d, 'swvgame.dll')]
    for p in cands:
        if os.path.isdir(p):
            p = os.path.join(p, 'src', 'auto', 'text_8000D868.cpp')
        if not os.path.isfile(p):
            continue
        with open(p, 'rb') as f:
            data = f.read()
        enc = None
        if p.endswith(('.c', '.cpp')):
            enc = _tables_from_source(data.decode('utf-8', 'replace'))
        else:
            enc = _tables_from_binary(data)
        if enc:
            return enc, os.path.normpath(p)
        if explicit:
            raise SaveError('no scrambling tables found in %s' % p)
    raise SaveError('the game\'s save scrambling tables were not found; name the game program, main.dol or '
                    'the decompilation with --tables-from')


# ---------------------------------------------------------------- event picture lists (game data, read at run time)

def _image_map(data):
    """(byte order, address -> file offset) of a main.dol, a 32-bit ELF or a 32-bit PE file; None otherwise."""
    secs = []
    if data[:4] == b'\x7fELF' and data[4] == 1:
        E = '<' if data[5] == 1 else '>'
        phoff, = struct.unpack_from(E + 'I', data, 0x1C)
        phentsize, phnum = struct.unpack_from(E + 'HH', data, 0x2A)
        for i in range(phnum):
            ptype, off, vaddr, _pa, filesz = struct.unpack_from(E + '5I', data, phoff + i * phentsize)
            if ptype == 1:
                secs.append((vaddr, filesz, off))
    elif data[:2] == b'MZ' and len(data) > 0x40:
        E = '<'
        pe, = struct.unpack_from('<I', data, 0x3C)
        if data[pe:pe + 4] != b'PE\0\0':
            return None
        nsec, = struct.unpack_from('<H', data, pe + 6)
        optsize, = struct.unpack_from('<H', data, pe + 20)
        opt = pe + 24
        if struct.unpack_from('<H', data, opt)[0] != 0x10B:     # PE32
            return None
        base, = struct.unpack_from('<I', data, opt + 28)
        for i in range(nsec):
            vsize, rva, rawsize, rawptr = struct.unpack_from('<4I', data, opt + optsize + 40 * i + 8)
            secs.append((base + rva, min(vsize, rawsize) or rawsize, rawptr))
    elif len(data) >= 0x100:
        E = '>'
        h = struct.unpack_from('>54I', data, 0)
        for off, addr, size in zip(h[0:18], h[18:36], h[36:54]):
            if size and off + size <= len(data) and 0x80000000 <= addr < 0x81800000:
                secs.append((addr, size, off))
        if not secs:
            return None
    else:
        return None

    def va2off(va, n=1):
        for addr, size, off in secs:
            if addr <= va and va + n <= addr + size:
                return off + va - addr
        return None

    def off2va(o):
        for addr, size, off in secs:
            if off <= o < off + size:
                return addr + o - off
        return None
    return E, va2off, off2va


def _ebg_from_image(data):
    m = _image_map(data)
    if not m:
        return None
    E, va2off, off2va = m
    for hit in re.finditer(re.escape(b'LD_EBG_OTHER.BF1\0'), data):
        found = _ebg_table(data, E, va2off, off2va(hit.start()))
        if found:
            return found
    return None


def _ebg_table(data, E, va2off, name_va):
    """Finds the table {name, list, count} x 7 by the pointer to the first file name; returns {category: [ids]}."""
    if name_va is None:
        return None
    for hit in re.finditer(re.escape(struct.pack(E + 'I', name_va)), data):
        t = hit.start() - 12                               # entry 0 is {.., 0, 0}; entry 1 starts with the name
        if t < 0:
            continue
        words = struct.unpack_from(E + '24I', data, t) if t + 96 <= len(data) else None
        if not words or words[1] or words[2]:
            continue
        out = {}
        for k in range(1, 8):
            name_p, list_p, count = words[3 * k:3 * k + 3]
            no, lo = va2off(name_p, 4), va2off(list_p, 14 * max(count, 1))
            if no is None or lo is None or not 0 < count < 256:
                out = None
                break
            name = data[no:data.index(b'\0', no)].decode('ascii', 'replace')
            cat = EBG_FILES.get(name[len('LD_EBG_'):].split('.')[0]) if name.startswith('LD_EBG_') else None
            if not cat:
                out = None
                break
            ids = [struct.unpack_from(E + 'h', data, lo + 14 * i)[0] for i in range(count)]
            if not all(3000 <= x < 5000 for x in ids):
                out = None
                break
            out[cat] = ids
        if out and len(out) == 7:
            return out
    return None


def _ebg_from_source(text):
    """The same lists from the decompilation's text_800E57D4.cpp (the C initialisers of the table and its lists)."""
    m = re.search(r'lbl_803BB5B8\[24\]\s*=\s*\{(.*?)\};', text, re.S)
    if not m:
        return None
    entries = re.findall(r'&(\w+),\s*&(\w+),\s*\(void \*\)(0x[0-9A-Fa-f]+)', m.group(1))
    out = {}
    for name_l, list_l, count in entries:
        n = re.search(re.escape(name_l) + r'\[\d+\]\s*=\s*"LD_EBG_(\w+)\.BF1"', text)
        w = re.search(re.escape(list_l) + r'\[\d+\]\s*=\s*\{(.*?)\};', text, re.S)
        if not n or not w or n.group(1) not in EBG_FILES:
            return None
        words = [int(x, 0) for x in re.findall(r'EW\((0x[0-9A-Fa-f]+|\d+)\)', w.group(1))]
        raw = b''.join(struct.pack('>I', x) for x in words)
        count = int(count, 16)
        if len(raw) < 14 * count:
            return None
        out[EBG_FILES[n.group(1)]] = [struct.unpack_from('>h', raw, 14 * i)[0] for i in range(count)]
    return out if len(out) == 7 else None


def load_ebg(src):
    """The event picture lists from the file the scrambling tables came from (load_tables)."""
    if src.endswith(('.c', '.cpp')):
        p = os.path.join(os.path.dirname(src), 'text_800E57D4.cpp')
        if os.path.isfile(p):
            with open(p, 'rb') as f:
                got = _ebg_from_source(f.read().decode('utf-8', 'replace'))
            if got:
                return got
        raise SaveError('the event picture lists were not found in %s' % p)
    with open(src, 'rb') as f:
        got = _ebg_from_image(f.read())
    if not got:
        raise SaveError('the event picture lists were not found in %s' % src)
    return got


def unscramble(buf, enc):
    dec = _inverse(enc)
    b = bytearray(buf)
    key = b[4]
    p = bytearray(dec[(i % 3) * 256 + c] for i, c in enumerate(b[CRYPT_OFF:CRYPT_OFF + CRYPT_LEN]))
    for i in range(CRYPT_LEN - 1, 0, -1):
        p[i] = (p[i] - (key + i + p[i - 1])) & 0xFF
    b[CRYPT_OFF:CRYPT_OFF + CRYPT_LEN] = p
    return b


def scramble(buf, enc):
    b = bytearray(buf)
    key = b[4]
    p = bytearray(b[CRYPT_OFF:CRYPT_OFF + CRYPT_LEN])
    for i in range(1, CRYPT_LEN):
        p[i] = (p[i] + key + i + p[i - 1]) & 0xFF
    b[CRYPT_OFF:CRYPT_OFF + CRYPT_LEN] = bytes(enc[(i % 3) * 256 + c] for i, c in enumerate(p))
    return b


# ---------------------------------------------------------------- the value cipher of the flag stores

def _f32(x):
    return struct.unpack('<f', struct.pack('<f', float(x)))[0]


def cipher_mask(key, salt):
    seed = (key + (salt | (salt << 16))) & 0xFFFFFFFF
    part = []
    for _ in range(2):
        seed = (seed * 0x25 + 0x5F5E) & 0xFFFFFFFF
        f = _f32(seed)                      # the game goes through a float: 24 significant bits
        part.append(0xFFFFFFFF if f >= 4294967296.0 else int(f))
    return (part[0] & 0xFFFF0000) | (part[1] >> 16)


class FlagStore:
    """One "GCAR" chunk: COUNT values of 8 bytes {u32 value + mask, u16 type tag, u16 salt}."""

    def __init__(self, save, off):
        self.save, self.off = save, off
        d, E = save.d, save.E
        if d[off:off + 4] != b'GCAR':
            raise SaveError('flag store: no GCAR chunk at 0x%X' % off)
        self.id, self.count, self.key, self.sum = struct.unpack_from(E + 'iiII', d, off + 0x10)
        if not 0 < self.count <= 0x1000:
            raise SaveError('flag store %d: bad count' % self.id)
        if self.sum and self.sum != self._calc_sum():
            raise SaveError('flag store %d: checksum mismatch' % self.id)

    def _calc_sum(self):
        d, E = self.save.d, self.save.E
        return sum(struct.unpack_from(E + 'I', d, self.off + 0x20 + 8 * i)[0] for i in range(self.count)) & 0xFFFFFFFF

    def raw(self, i):
        v, tag, salt = struct.unpack_from(self.save.E + 'IHH', self.save.d, self.off + 0x20 + 8 * i)
        return (v - cipher_mask(self.key, salt)) & 0xFFFFFFFF, tag

    def get(self, i):
        v, tag = self.raw(i)
        if tag == TAG_FLOAT:
            return int(struct.unpack('<f', struct.pack('<I', v))[0])
        return v if tag == TAG_INT else 0

    def set_int(self, i, value):
        E = self.save.E
        o = self.off + 0x20 + 8 * i
        salt = struct.unpack_from(E + 'H', self.save.d, o + 6)[0]
        struct.pack_into(E + 'IH', self.save.d, o, (value + cipher_mask(self.key, salt)) & 0xFFFFFFFF, TAG_INT)
        self.sum = self._calc_sum()
        struct.pack_into(E + 'I', self.save.d, self.off + 0x1C, self.sum)


class Save:
    def __init__(self, raw, enc):
        if len(raw) != FILE_SIZE:
            raise SaveError('savefile.dat has %d bytes, expected %d' % (len(raw), FILE_SIZE))
        self.enc = enc
        self.d = unscramble(raw, enc)
        d = self.d
        if struct.unpack_from('<H', d, 0)[0] == 27:
            self.E = '<'
        elif struct.unpack_from('>H', d, 0)[0] == 27:
            self.E = '>'
        else:
            raise SaveError('not a save of this game (version word)')
        E = self.E
        if struct.unpack_from(E + 'I', d, 12)[0] != self.checksum():
            raise SaveError('file checksum mismatch (wrong tables, or a damaged file)')
        if d[SYS_OFF:SYS_OFF + 4] != b'ASVS' or d[SYS_OFF + 0x10:SYS_OFF + 0x14] != b'SPER' \
                or d[SYS_OFF + 0x20:SYS_OFF + 0x24] != b'SFLG':
            raise SaveError('system block: unexpected chunk tags')
        hdr = SYS_OFF + 0x30
        dir_off, n, _strings, _nstr = struct.unpack_from(E + '4i', d, hdr)
        self.stores = {}
        for i in range(n):
            off, sid, _cnt, _z = struct.unpack_from(E + '4i', d, hdr + dir_off + 16 * i)
            self.stores[sid] = FlagStore(self, hdr + off)
        if 0 not in self.stores:
            raise SaveError('system block: no flag store 0')
        self.sys = self.stores[0]

    def checksum(self):
        return sum(self.d[BODY_OFF:BODY_OFF + BODY_LEN]) & 0xFFFFFFFF

    def slots(self):
        out = []
        for i in range(SLOT_COUNT):
            o = SLOT_OFF + i * SLOT_LEN
            _id, used, ep, part, flag, secs = struct.unpack_from(self.E + 'H2xBBbBi', self.d, o)
            if used:
                out.append((i, ep, part, secs))
        return out

    def read_marks(self):
        """The read marks (SMMK chunk after SFLG in SPER): [(script name, id, messages, bitmap bytes)]."""
        d, E = self.d, self.E
        sper = SYS_OFF + 0x10
        o = sper + 0x10
        end = sper + 0x10 + struct.unpack_from('<I', d, sper + 4)[0]
        while o < end and d[o:o + 4] != b'SMMK':
            size, hs = struct.unpack_from('<II', d, o + 4)
            if not hs:
                return []
            o += size + hs
        if d[o:o + 4] != b'SMMK':
            return []
        size, hs = struct.unpack_from('<II', d, o + 4)
        r, stop, out = o + hs, o + hs + size, []
        while r + 0x24 <= stop:
            sig, bits, rsize = struct.unpack_from(E + 'IiI', d, r + 0x18)
            if rsize == 0:
                break
            name = bytes(d[r:r + 0x18]).split(b'\0')[0].decode('ascii', 'replace')
            out.append((name, sig, bits, bytes(d[r + 0x24:r + 0x24 + (bits + 7) // 8])))
            r += rsize
        return out

    def suspend_used(self):
        return self.d[SUSPEND_OFF + 4] != 0

    def pack(self):
        struct.pack_into(self.E + 'I', self.d, 12, self.checksum())
        return bytes(scramble(self.d, self.enc))


# ---------------------------------------------------------------- what the game sets (docs/save_format.md)

ROUTES = [  # name, bit of system flag 17, what s0803.msX records it for
    ('gemini', 0, 'ending with Gemini'), ('cheiron', 1, 'ending with Cheiron'), ('rosita', 2, 'ending with Rosita'),
    ('diana', 3, 'ending with Diana'), ('subaru', 4, 'ending with Subaru'), ('ratchet', 5, 'ending with Ratchet'),
    ('ratchet-event', 6, 'Ratchet\'s episode 8 event'), ('cherry', 7, 'Cherry\'s episode 8 event'),
    ('anri', 8, 'Anri\'s episode 8 event'),
]
ENDINGS_MASK = 0x3F

# Event pictures: the "seen" ids the seven gallery lists test (decomp text_800E57D4.cpp: the table lbl_803BB5B8 of
# {file name, list, count}, each list entry 14 bytes starting with the s16 picture id). Picture id N (3000..4999) is
# bit (N-3000)%32 of system flag 192 + (N-3000)/32. The lists are game data: load_ebg() reads them at run time from
# the same place as the scrambling tables.
EBG_FILES = {'OTHER': 'other', 'GEMINI': 'gemini', 'SAGITTA': 'cheiron', 'RIKA': 'rosita', 'DIANA': 'diana',
             'SUBARU': 'subaru', 'RATCHET': 'ratchet'}


def plan(save, opts):
    """Returns [(flag, new value, reason)] for the system flags (store 0) that change."""
    want = {}      # flag -> [or-mask, minimum value, reasons]

    def bits(flag, mask, why):
        e = want.setdefault(flag, [0, 0, []])
        e[0] |= mask
        e[2].append(why)

    def at_least(flag, value, why):
        e = want.setdefault(flag, [0, 0, []])
        e[1] = max(e[1], value)
        e[2].append(why)

    route_bits = 0
    for name in opts['routes']:
        for n, bit, what in ROUTES:
            if n == name:
                route_bits |= 1 << bit
                bits(17, 1 << bit, what)
    if opts['movies']:
        route_bits |= ENDINGS_MASK
        bits(17, ENDINGS_MASK, 'ending movies 1018-1023 and movies 9-14 (one pair per ending)')
        bits(50, 0xFE, 'Super Attack list: the seven joint attacks')
    if route_bits:
        at_least(16, 1, 'game cleared')
        at_least(56, 1, 'the story has been played')
        at_least(184, 1, 'notice after the first ending already shown')
        at_least(20, 8, 'highest episode reached')
        if (save.sys.get(17) | route_bits) & ENDINGS_MASK == ENDINGS_MASK:
            at_least(19, 1, 'all six endings seen')
    if opts['cg']:
        for cat, ids in opts['ebg'].items():
            for i in ids:
                bits(192 + (i - 3000) // 32, 1 << ((i - 3000) % 32), 'event pictures')
    if opts['bromides']:
        bits(51, 0x1FFFFFFF, 'bromides 1-13, 44-59')
        bits(52, 0x3FFFFFFF, 'the 30 password bromides')
        at_least(32, 1, 'password: Imperial photos (bromide page 7)')
        at_least(34, 1, 'password: Chat Noir photos (bromide page 8)')
        at_least(55, 1, 'quiz reward (bromide 59) given')
    if opts['extras']:
        bits(36, 0x3F, 'password: ringtones')
        at_least(54, 1, 'password: costume event')
        at_least(33, 1, 'password: "Episode 0" flag')
    out = []
    for flag in sorted(want):
        mask, minimum, why = want[flag]
        old = save.sys.get(flag)
        new = old | mask
        if minimum and new < minimum:
            new = minimum
        if new != old:
            seen = []
            for w in why:
                if w not in seen:
                    seen.append(w)
            out.append((flag, old, new, '; '.join(seen)))
    return out


def show(save, ebg, verbose=False):
    print('byte order: %s' % ('little-endian (PC)' if save.E == '<' else 'big-endian (Wii)'))
    for i, ep, part, secs in save.slots():
        print('slot %2d: episode %d, play time %d:%02d:%02d' % (i + 1, ep, secs // 3600, secs // 60 % 60, secs % 60))
    print('suspend data: %s' % ('yes' if save.suspend_used() else 'no'))
    v17 = save.sys.get(17)
    print('game cleared: %s; recorded: %s' % ('yes' if save.sys.get(16) else 'no',
          ', '.join(n for n, b, _ in ROUTES if v17 >> b & 1) or 'nothing'))
    total = have = 0
    for cat, ids in ebg.items():
        for i in ids:
            total += 1
            have += save.sys.get(192 + (i - 3000) // 32) >> ((i - 3000) % 32) & 1
    print('event pictures: %d of %d' % (have, total))
    print('bromides: %d of 29 + %d of 30' % (bin(save.sys.get(51) & 0x1FFFFFFF).count('1'),
                                           bin(save.sys.get(52) & 0x3FFFFFFF).count('1')))
    print('system flags that are not 0:')
    for i in range(save.sys.count):
        v, tag = save.sys.raw(i)
        if v or tag != TAG_INT:
            print('  s[%3d] = 0x%08X%s' % (i, v, '' if tag == TAG_INT else ' (tag 0x%04X)' % tag))
    marks = save.read_marks()
    print('read marks: %d scripts' % len(marks))
    for name, sig, bits, bm in marks:
        n = sum(bin(b).count('1') for b in bm)
        line = '  %-23s id 0x%08X  %4d of %4d messages read' % (name, sig, n, bits)
        if verbose and n:
            line += '  ' + ','.join(_ranges([i for i in range(bits) if bm[i >> 3] >> (i & 7) & 1]))
        print(line)


def _ranges(idx):
    out, i = [], 0
    while i < len(idx):
        j = i
        while j + 1 < len(idx) and idx[j + 1] == idx[j] + 1:
            j += 1
        out.append(str(idx[i]) if i == j else '%d-%d' % (idx[i], idx[j]))
        i = j + 1
    return out


def main():
    ap = argparse.ArgumentParser(description='Unlock the gallery of "The Free & Easy Day in N.Y." in a save.')
    ap.add_argument('savedir')
    ap.add_argument('--routes', default='')
    ap.add_argument('--cg', action='store_true')
    ap.add_argument('--movies', action='store_true')
    ap.add_argument('--bromides', action='store_true')
    ap.add_argument('--extras', action='store_true')
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--dry-run', action='store_true')
    ap.add_argument('--show', action='store_true')
    ap.add_argument('--marks', action='store_true')
    ap.add_argument('--tables-from')
    a = ap.parse_args()
    names = [n for n, _, _ in ROUTES]
    if a.all or a.routes == 'all':
        routes = names
    else:
        routes = [r.strip().lower() for r in a.routes.split(',') if r.strip()]
        bad = [r for r in routes if r not in names]
        if bad:
            sys.exit('save_unlock: unknown route %s (known: all, %s)' % (', '.join(bad), ', '.join(names)))
    opts = {'routes': routes, 'cg': a.cg or a.all, 'movies': a.movies or a.all, 'bromides': a.bromides or a.all,
            'extras': a.extras or a.all}
    path = a.savedir if os.path.isfile(a.savedir) else os.path.join(a.savedir, 'savefile.dat')
    try:
        if not os.path.isfile(path):
            raise SaveError('no savefile.dat in %s' % a.savedir)
        enc, src = load_tables(a.tables_from)
        with open(path, 'rb') as f:
            raw = f.read()
        save = Save(raw, enc)
        if a.show or a.marks or opts['cg']:
            opts['ebg'] = load_ebg(src)
        if a.show or a.marks:
            show(save, opts['ebg'], a.marks)
            return
        if not (routes or opts['cg'] or opts['movies'] or opts['bromides'] or opts['extras']):
            sys.exit('save_unlock: nothing to do (see --all, --routes, --cg, --movies, --bromides, --extras, --show)')
        changes = plan(save, opts)
        if not changes:
            print('nothing to change: the save already has all of it')
            return
        for flag, old, new, why in changes:
            print('s[%3d]  0x%08X -> 0x%08X  %s' % (flag, old, new, why))
            save.sys.set_int(flag, new)
        out = save.pack()
        check = Save(out, enc)                       # read back what will be written
        for flag, old, new, why in changes:
            if check.sys.get(flag) != new:
                raise SaveError('internal check failed for flag %d' % flag)
        if bytes(check.d[SLOT_OFF:FILE_SIZE - 12]) != bytes(Save(raw, enc).d[SLOT_OFF:FILE_SIZE - 12]):
            raise SaveError('internal check failed: slot data changed')
        if a.dry_run:
            print('dry run: %d flags would change, nothing written' % len(changes))
            return
        backup = '%s.bak-%s' % (path, time.strftime('%Y%m%d-%H%M%S'))
        if os.path.exists(backup):
            raise SaveError('backup %s exists already; try again' % backup)
        shutil.copy2(path, backup)
        with open(backup, 'rb') as f:
            if f.read() != raw:
                raise SaveError('the backup copy does not match; nothing changed')
        tmp = path + '.new'
        with open(tmp, 'wb') as f:
            f.write(out)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, path)
        print('%d flags changed. Backup: %s' % (len(changes), backup))
    except SaveError as e:
        sys.exit('save_unlock: %s' % e)
    except OSError as e:
        sys.exit('save_unlock: %s' % e)


if __name__ == '__main__':
    main()
