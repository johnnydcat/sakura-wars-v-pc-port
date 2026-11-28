#!/usr/bin/env python3
# gxsurvey.py LOG TEXDIR SCALE [--frame N] [--out FILE.jsonl] [--tag T]
#
# Reads one dumped frame out of a game log and tells what the linear filter does on the edges of the frame's 2D
# rectangles when the picture is rendered at SCALE times 640x480. The dump is made with
#   SWV_DUMP_VERTS=1 SWV_DUMP_TEX=TEXDIR SWV_DUMP_PRIMS=N        (frame N; --frame is not needed), or
#   SWV_DUMP_VERTS=1 SWV_DUMP_TEX=TEXDIR and SIGUSR1             (--frame N = the frame the log names)
# Needs numpy. For every textured, upright, magnified rectangle and each of its four edges:
#   bleed  the texture coordinates end inside the texture: the texels next door are blended in (0.5 - 0.5/S of
#          them at the edge, S = render pixels per texel). `dout` is the mean step from the edge row to the row
#          beyond, `din` to the next row inside (premultiplied 8-bit levels); a_in / a_out the mean alpha of the
#          edge row and the row beyond
#   wrap   the coordinates end on the texture's edge and it repeats: the opposite edge is blended in
#   abut   the coordinates end on a clamped edge and another rectangle continues on screen from another
#          texture: a tile border (flat half texel on both sides); amp = the step between the two edge rows
# Not reported: edges that the rectangle next to them on screen continues (same texture and coordinates, or the
# texels beyond the edge equal the neighbour's: stitched picture tiles), and edges that end on a texel centre
# with a constant-coordinate piece beside them (platform/gfx/src/sprite_clamp.cpp). Records go to FILE.jsonl;
# a summary per texture is printed, with the draw path's return addresses if the dump has [primbt] lines.
import sys, re, os, json, struct, hashlib
import numpy as np

def f32be(b, o): return struct.unpack_from('>f', b, o)[0]

# ---- GX texture decoding (raw console data) ----
def tlut_decode(raw, fmt):
    v = np.frombuffer(raw, '>u2').astype(np.uint32)
    out = np.zeros((len(v), 4), np.uint8)
    if fmt == 0:  # IA8: A in the high byte, I in the low
        i = v & 255; a = v >> 8
        out[:, 0] = out[:, 1] = out[:, 2] = i; out[:, 3] = a
    elif fmt == 1:  # RGB565
        out[:, 0] = ((v >> 11) & 31) * 255 // 31; out[:, 1] = ((v >> 5) & 63) * 255 // 63; out[:, 2] = (v & 31) * 255 // 31; out[:, 3] = 255
    else:  # RGB5A3
        out[:] = rgb5a3(v)
    return out

def rgb5a3(v):
    out = np.zeros(v.shape + (4,), np.uint8)
    op = (v & 0x8000) != 0
    out[..., 0] = np.where(op, ((v >> 10) & 31) * 255 // 31, ((v >> 8) & 15) * 17)
    out[..., 1] = np.where(op, ((v >> 5) & 31) * 255 // 31, ((v >> 4) & 15) * 17)
    out[..., 2] = np.where(op, (v & 31) * 255 // 31, (v & 15) * 17)
    out[..., 3] = np.where(op, 255, ((v >> 12) & 7) * 255 // 7)
    return out

def untile(blocks, w, h, bw, bh):
    # blocks: (nblocks, bh, bw, ...) in block order -> (h, w, ...)
    cw = (w + bw - 1) // bw; chh = (h + bh - 1) // bh
    blocks = blocks[:cw * chh]
    a = blocks.reshape((chh, cw, bh, bw) + blocks.shape[3:])
    a = a.swapaxes(1, 2).reshape((chh * bh, cw * bw) + blocks.shape[3:])
    return a[:h, :w]

def tex_indices(raw, w, h, fmt):
    """-> array (h, w) of raw values for index/intensity formats, or (h, w, 4) RGBA"""
    d = np.frombuffer(raw, np.uint8)
    if fmt in (0, 8):  # I4 / CI4: 8x8 blocks, 4 bpp
        n = ((w + 7) // 8) * ((h + 7) // 8)
        b = d[:n * 32].reshape(n, 8, 4)
        px = np.stack([b >> 4, b & 15], -1).reshape(n, 8, 8)
        v = untile(px, w, h, 8, 8)
        if fmt == 0:
            v = v * 17
            return np.stack([v, v, v, v], -1).astype(np.uint8)
        return v
    if fmt in (1, 9, 2):  # I8 / CI8 / IA4: 8x4 blocks, 8 bpp
        n = ((w + 7) // 8) * ((h + 3) // 4)
        v = untile(d[:n * 32].reshape(n, 4, 8), w, h, 8, 4)
        if fmt == 1:
            return np.stack([v, v, v, v], -1)
        if fmt == 2:
            i = (v & 15) * 17; a = (v >> 4) * 17
            return np.stack([i, i, i, a], -1).astype(np.uint8)
        return v
    if fmt in (3, 4, 5, 10):  # IA8, RGB565, RGB5A3, CI14X2: 4x4 blocks, 16 bpp
        n = ((w + 3) // 4) * ((h + 3) // 4)
        v = np.frombuffer(raw[:n * 32], '>u2').astype(np.uint32).reshape(n, 4, 4)
        v = untile(v, w, h, 4, 4)
        if fmt == 3:
            i = v & 255; a = v >> 8
            return np.stack([i, i, i, a], -1).astype(np.uint8)
        if fmt == 4:
            return np.stack([((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31, np.full(v.shape, 255)], -1).astype(np.uint8)
        if fmt == 5:
            return rgb5a3(v)
        return v & 0x3fff
    if fmt == 6:  # RGBA8: 4x4 blocks, AR AR.. then GB GB..
        n = ((w + 3) // 4) * ((h + 3) // 4)
        b = d[:n * 64].reshape(n, 2, 16, 2)
        px = np.stack([b[:, 0, :, 1], b[:, 1, :, 0], b[:, 1, :, 1], b[:, 0, :, 0]], -1).reshape(n, 4, 4, 4)
        return untile(px, w, h, 4, 4)
    if fmt == 14:  # CMPR: 8x8 blocks of four DXT1 blocks
        n = ((w + 7) // 8) * ((h + 7) // 8)
        b = d[:n * 32].reshape(n * 4, 8)
        c0 = (b[:, 0].astype(np.uint32) << 8) | b[:, 1]; c1 = (b[:, 2].astype(np.uint32) << 8) | b[:, 3]
        def c565(c):
            return np.stack([((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31, np.full(c.shape, 255)], -1).astype(np.int32)
        p0 = c565(c0); p1 = c565(c1)
        gt = (c0 > c1)[:, None]
        p2 = np.where(gt, (2 * p0 + p1) // 3, (p0 + p1) // 2)
        p3 = np.where(gt, (p0 + 2 * p1) // 3, np.array([0, 0, 0, 0]))
        pal = np.stack([p0, p1, p2, p3], 1)  # (nb, 4, 4)
        bits = b[:, 4:8]  # 4 rows
        idx = np.stack([(bits >> 6) & 3, (bits >> 4) & 3, (bits >> 2) & 3, bits & 3], -1)  # (nb, 4, 4)
        px = pal[np.arange(len(pal))[:, None, None], idx]
        px = px.reshape(n, 2, 2, 4, 4, 4).swapaxes(2, 3).reshape(n, 8, 8, 4).astype(np.uint8)
        return untile(px, w, h, 8, 8)
    return None

class Tex:
    pass

_texcache = {}
def load_tex(texdir, data, w, h, fmt, tlutname, tluts, data1_tlut=None):
    """tluts: slot -> (data, fmt, n). Returns Tex with .px (h, w, C) uint8 (C = 4, or 8 for the two-table palettes) and .key"""
    k = (data, w, h, fmt, tlutname, tluts.get(tlutname), data1_tlut)
    if k in _texcache:
        return _texcache[k]
    t = None
    p = os.path.join(texdir, 'tex_%08x_%ux%u_f%u_t%u.bin' % (data, w, h, fmt, tlutname))
    try:
        raw = open(p, 'rb').read()
        v = tex_indices(raw, w, h, fmt)
        hsh = hashlib.md5(raw)
        if v is not None and v.ndim == 2:  # palette
            pals = []
            for tl in (tluts.get(tlutname), data1_tlut):
                if tl is None:
                    continue
                tp = os.path.join(texdir, 'tlut_%08x_f%u_n%u_slot%u.bin' % (tl[0], tl[1], tl[2], tl[3]))
                traw = open(tp, 'rb').read()
                hsh.update(traw)
                pal = tlut_decode(traw, tl[1])
                if len(pal) < 16384:
                    pal = np.concatenate([pal, np.zeros((16384 - len(pal), 4), np.uint8)])
                pals.append(pal[v])
            v = np.concatenate(pals, -1) if pals else None
        if v is not None:
            t = Tex(); t.px = v; t.key = hsh.hexdigest()[:12]
    except (OSError, ValueError) as e:
        t = None
    _texcache[k] = t
    return t

def premul(px):
    """(n, C) -> float premultiplied colours; C = 4 RGBA; C = 8: two IA tables = (R, G via I/A of table 0; B, A of table 1)"""
    p = px.astype(np.float32)
    if p.shape[-1] == 8:  # I0 A0 | I1 A1: the game's 32-bit palettes; which is which channel does not matter here
        a = p[..., 7:8] / 255.0  # table 1's alpha is the picture's alpha (TEV stage 2 alpha = texture alpha)
        return np.concatenate([p[..., 0:1] * a, p[..., 3:4] * a, p[..., 4:5] * a, p[..., 7:8]], -1)
    a = p[..., 3:4] / 255.0
    return np.concatenate([p[..., :3] * a, p[..., 3:4]], -1)

# ---- frame parsing ----
def parse_frame(lines):
    st = dict(proj=None, ptype=0, mtx={}, cur=0, tex={}, tlut={}, blend=None, ntexgen=0, texgen={}, vp=(0.0, 0.0, 640.0, 480.0))
    prims = []
    i = 0
    n = len(lines)
    pend = None
    def mrows(s):
        return [[float(x) for x in r.split()] for r in s.split('|')[1:]]
    while i < n:
        l = lines[i]; i += 1
        if l.startswith('[gx] '):
            a = l[5:].split()
            fn = a[0]
            if fn == 'GXSetProjection':
                if len(a) > 1 and a[1] == 'mtx':
                    st['proj'] = np.array(mrows(l));
                else:
                    st['ptype'] = int(a[2], 0)
            elif fn == 'GXLoadPosMtxImm':
                if a[1] == 'mtx':
                    st['mtx'][pend] = np.array(mrows(l))
                else:
                    pend = int(a[2], 0)
            elif fn == 'GXSetCurrentMtx':
                st['cur'] = int(a[1], 0)
            elif fn == 'GXSetViewport' or fn == 'GXSetViewportJitter':
                try:
                    st['vp'] = tuple(float(x) for x in a[1:5])
                except ValueError:
                    pass
            elif fn == 'GXLoadTlut':
                m = re.search(r'-> (\d+): data (0x[0-9a-f]+|\(nil\)) fmt (\d+) n (\d+)', l)
                if m and m.group(2) != '(nil)':
                    st['tlut'][int(m.group(1))] = (int(m.group(2), 16), int(m.group(3)), int(m.group(4)), int(m.group(1)))
            elif fn == 'GXLoadTexObj':
                m = re.search(r'map (\d+): data (0x[0-9a-f]+|0) (\d+)x(\d+) fmt (\d+) tlut (\d+) mode0 (0x[0-9a-f]+|0)', l)
                if m:
                    st['tex'][int(m.group(1))] = dict(data=int(m.group(2), 16), w=int(m.group(3)), h=int(m.group(4)), fmt=int(m.group(5)),
                                                     tlut=int(m.group(6)), mode0=int(m.group(7), 16), tluts=dict(st['tlut']))
            elif fn == 'GXSetBlendMode':
                st['blend'] = ' '.join(a[1:])
            elif fn == 'GXSetNumTexGens':
                st['ntexgen'] = int(a[1], 0)
            elif fn == 'GXSetTexCoordGen2':
                st['texgen'][int(a[1], 0)] = (int(a[2], 0), int(a[3], 0), int(a[4], 0))
        elif l.startswith('[prim] '):
            m = re.match(r'\[prim\] type (0x[0-9a-f]+) fmt (\d+) n (\d+) vsize (\d+)', l)
            if not m:
                continue
            pr = dict(type=int(m.group(1), 16), n=int(m.group(3)), vsize=int(m.group(4)), verts=None,
                      proj=st['proj'], ptype=st['ptype'], mtx=st['mtx'].get(st['cur']), tex=dict(st['tex']), blend=st['blend'],
                      ntexgen=st['ntexgen'], texgen=st['texgen'].get(0), vp=st['vp'], order=len(prims))
            if i < n and lines[i].startswith('[primbt]'):
                pr['bt'] = lines[i][9:].strip(); i += 1
            if i < n and lines[i].startswith('[primv] '):
                pr['verts'] = lines[i]; i += 1
            prims.append(pr)
    return prims

def decode_verts(pr):
    """-> (pos (n,3), uv (n,2)) or None"""
    m = re.match(r'\[primv\] pos (\S+) tex (\S+) \|([0-9a-f]*)', pr['verts'] or '')
    if not m or m.group(1)[0] in '-i' or m.group(2)[0] in '-i':
        return None
    b = bytes.fromhex(m.group(3))
    def attr(desc, k):
        off, typ, cnt, frac = [int(x) for x in desc.split(':')]
        dt = {0: 'u1', 1: 'i1', 2: '>u2', 3: '>i2', 4: '>f4'}[typ]
        sz = np.dtype(dt).itemsize
        out = np.zeros((pr['n'], cnt), np.float64)
        for v in range(pr['n']):
            out[v] = np.frombuffer(b, dt, cnt, v * pr['vsize'] + off)
        if typ != 4:
            out /= (1 << frac)
        return out
    try:
        pos = attr(m.group(1), 0); uv = attr(m.group(2), 1)
    except (ValueError, KeyError):
        return None
    if pos.shape[1] == 2:
        pos = np.concatenate([pos, np.zeros((len(pos), 1))], 1)
    if uv.shape[1] != 2:
        return None
    return pos, uv

def to_screen(pr, pos):
    if pr['proj'] is None or pr['mtx'] is None:
        return None
    M = pr['mtx']; P = pr['proj']
    v = pos @ M[:, :3].T + M[:, 3]
    v4 = np.concatenate([v, np.ones((len(v), 1))], 1)
    c = v4 @ P.T
    w = c[:, 3]
    if np.any(np.abs(w) < 1e-6):
        return None
    ndc = c[:, :2] / w[:, None]
    l, t, vw, vh = pr['vp']
    return np.stack([l + (ndc[:, 0] + 1) * 0.5 * vw, t + (1 - ndc[:, 1]) * 0.5 * vh], 1), w

def quads_of(pr):
    n = pr['n']; t = pr['type'] & 0xf8
    if t == 0x80:
        return [(k, k + 1, k + 2, k + 3) for k in range(0, n - 3, 4)]
    if t == 0x98:
        return [(k, k + 1, k + 3, k + 2) for k in range(0, n - 3, 2)]
    if t == 0xa0 and n == 4:
        return [(0, 1, 2, 3)]
    return []

EPS = 0.02
def survey(lines, texdir, scale, tag, frame):
    prims = parse_frame(lines)
    rects = []
    strips = []
    stats = dict(prims=len(prims), tex_prims=0, quads=0, rect=0, nonrect=0, undecoded=0)
    paths = {}
    for pr in prims:
        t0 = pr['tex'].get(0)
        if pr['ntexgen'] < 1 or t0 is None or t0['data'] == 0:
            continue
        stats['tex_prims'] += 1
        dv = decode_verts(pr)
        if dv is None:
            stats['undecoded'] += 1
            continue
        pos, uv = dv
        sc = to_screen(pr, pos)
        if sc is None:
            stats['undecoded'] += 1
            continue
        xy, w = sc
        t1 = pr['tex'].get(1)
        two = t1 is not None and t1['data'] == t0['data'] and t1['tlut'] != t0['tlut'] and t0['fmt'] in (8, 9, 10)
        tx = load_tex(texdir, t0['data'], t0['w'], t0['h'], t0['fmt'], t0['tlut'], t0['tluts'], t1['tluts'].get(t1['tlut']) if two else None)
        m0 = t0['mode0']
        wrap = (m0 & 3, (m0 >> 2) & 3); mag = (m0 >> 4) & 1; minf = (m0 >> 5) & 7
        tk = tx.key if tx else 'nodata_%08x' % t0['data']
        pk = (tk, t0['w'], t0['h'], t0['fmt'])
        pe = paths.setdefault(pk, dict(tex=tk, w=t0['w'], h=t0['h'], fmt=t0['fmt'], wrap=wrap, mag=mag, min=minf, quads=0, rect=0, nonrect=0,
                                       tris=0, area=0.0, persp=0, bt=pr.get('bt', ''), blend=pr['blend'], texgen=pr['texgen'], minS=1e9, maxS=0.0, full=0, sub=0))
        qs = quads_of(pr)
        if not qs:
            pe['tris'] += 1
        for q in qs:
            stats['quads'] += 1; pe['quads'] += 1
            p = xy[list(q)]; t = uv[list(q)] * (t0['w'], t0['h'])
            x0, y0 = p.min(0); x1, y1 = p.max(0)
            u0, v0 = t.min(0); u1, v1 = t.max(0)
            isrect = (x1 - x0 > EPS and y1 - y0 > EPS and
                      np.all((np.abs(p[:, 0] - x0) < EPS) | (np.abs(p[:, 0] - x1) < EPS)) and
                      np.all((np.abs(p[:, 1] - y0) < EPS) | (np.abs(p[:, 1] - y1) < EPS)) and
                      np.ptp(w[list(q)]) < 1e-6 * max(1.0, abs(w[q[0]])))
            # texture coordinates: affine along the screen axes without swapping them
            if isrect:
                ax = np.where(np.abs(p[:, 0] - x0) < EPS, 0.0, 1.0); ay = np.where(np.abs(p[:, 1] - y0) < EPS, 0.0, 1.0)
                # u = ua + ax*du, v = va + ay*dv
                ua = t[ax == 0, 0]; ub = t[ax == 1, 0]; va = t[ay == 0, 1]; vb = t[ay == 1, 1]
                if len(ua) != 2 or len(va) != 2 or np.ptp(ua) > 1e-3 or np.ptp(ub) > 1e-3 or np.ptp(va) > 1e-3 or np.ptp(vb) > 1e-3 or abs(ub[0] - ua[0]) < 1e-6 or abs(vb[0] - va[0]) < 1e-6:
                    isrect = False
            if not isrect and x1 - x0 > EPS and y1 - y0 > EPS and (u1 - u0 < 1e-3 or v1 - v0 < 1e-3) and \
                    np.all((np.abs(p[:, 0] - x0) < EPS) | (np.abs(p[:, 0] - x1) < EPS)) and np.all((np.abs(p[:, 1] - y0) < EPS) | (np.abs(p[:, 1] - y1) < EPS)):
                # a piece with a constant texture coordinate: the outer half texel of a sprite kept on its edge texel (sprite_clamp.cpp)
                strips.append((float(x0), float(y0), float(x1), float(y1), tk))
                stats['clamp_strips'] = stats.get('clamp_strips', 0) + 1
                continue
            if not isrect:
                stats['nonrect'] += 1; pe['nonrect'] += 1
                if abs(np.ptp(w[list(q)])) > 1e-6:
                    pe['persp'] += 1
                continue
            stats['rect'] += 1; pe['rect'] += 1
            pe['area'] += (x1 - x0) * (y1 - y0)
            # uL: texel coordinate at the screen-left edge etc.
            uL, uR, vT, vB = float(ua[0]), float(ub[0]), float(va[0]), float(vb[0])
            Sx = (x1 - x0) / abs(uR - uL) * scale; Sy = (y1 - y0) / abs(vB - vT) * scale  # render pixels per texel
            pe['minS'] = min(pe['minS'], Sx, Sy); pe['maxS'] = max(pe['maxS'], Sx, Sy)
            if u0 < 0.01 and v0 < 0.01 and u1 > t0['w'] - 0.01 and v1 > t0['h'] - 0.01:
                pe['full'] += 1
            else:
                pe['sub'] += 1
            rects.append(dict(x0=float(x0), y0=float(y0), x1=float(x1), y1=float(y1), uL=uL, uR=uR, vT=vT, vB=vB, Sx=float(Sx), Sy=float(Sy), tex=tx, tk=tk,
                              tw=t0['w'], th=t0['h'], fmt=t0['fmt'], wrap=wrap, mag=mag, order=pr['order'], blend=pr['blend']))
    recs = []
    stitched = [0]
    # edges: (side, screen coordinate, span, texel coordinate, outward direction in texels, S across)
    for r in rects:
        r['edges'] = {
            'L': (r['x0'], (r['y0'], r['y1']), r['uL'], -1 if r['uR'] > r['uL'] else 1, r['Sx'], 0),
            'R': (r['x1'], (r['y0'], r['y1']), r['uR'], 1 if r['uR'] > r['uL'] else -1, r['Sx'], 0),
            'T': (r['y0'], (r['x0'], r['x1']), r['vT'], -1 if r['vB'] > r['vT'] else 1, r['Sy'], 1),
            'B': (r['y1'], (r['x0'], r['x1']), r['vB'], 1 if r['vB'] > r['vT'] else -1, r['Sy'], 1)}
    opp = {'L': 'R', 'R': 'L', 'T': 'B', 'B': 'T'}
    def texline(r, side, inside, lo=None, hi=None, deeper=0):
        """premultiplied texels of the row/column just inside (inside=1) or just outside (0) edge `side`, along the
        edge between screen positions lo..hi; None if out of the texture (clamped / repeated as the wrap says)"""
        if r['tex'] is None:
            return None
        pos, span, e, out, S, axis = r['edges'][side]
        px = r['tex'].px
        size = r['tw'] if axis == 0 else r['th']
        # texel index just inside: if out = +1, inside texel = ceil(e) - 1; if -1: floor(e)
        ti = (int(np.ceil(e - 1e-4)) - 1) if out > 0 else int(np.floor(e + 1e-4))
        if deeper:  # the next row further inside (the same one if the sprite is one texel thick)
            other = r['edges'][opp[side]][2]
            if abs(other - e) >= 1.99:
                ti -= out
        if not inside:
            ti += out
            w = r['wrap'][axis]
            if ti < 0 or ti >= size:
                if w == 0:
                    ti = min(max(ti, 0), size - 1)
                elif w == 1:
                    ti %= size
                else:
                    ti = min(max(ti, 0), size - 1)  # mirror: the same texel again
        if ti < 0 or ti >= size:
            return None
        # along the edge
        if axis == 0:
            a0, a1 = r['vT'], r['vB']; s0, s1 = r['y0'], r['y1']; n = r['th']
        else:
            a0, a1 = r['uL'], r['uR']; s0, s1 = r['x0'], r['x1']; n = r['tw']
        lo = s0 if lo is None else lo; hi = s1 if hi is None else hi
        ta = a0 + (lo - s0) / (s1 - s0) * (a1 - a0); tb = a0 + (hi - s0) / (s1 - s0) * (a1 - a0)
        k = max(2, int(round(abs(tb - ta))))
        cs = np.floor(ta + (np.arange(k) + 0.5) / k * (tb - ta)).astype(int)
        cs = np.clip(cs, 0, n - 1) if r['wrap'][1 - axis] != 1 else cs % n
        line = px[cs, ti] if axis == 0 else px[ti, cs]
        return premul(line)
    # the four edge kinds of all rects as arrays, for the neighbour search
    EA = {sd: (np.array([q['edges'][sd][0] for q in rects]), np.array([q['edges'][sd][1][0] for q in rects]),
               np.array([q['edges'][sd][1][1] for q in rects])) for sd in 'LRTB'} if rects else {}
    def along(q, axis, s):
        """texel coordinate along an edge of rect q at screen position s"""
        if axis == 0:
            return q['vT'] + (s - q['y0']) / (q['y1'] - q['y0']) * (q['vB'] - q['vT'])
        return q['uL'] + (s - q['x0']) / (q['x1'] - q['x0']) * (q['uR'] - q['uL'])
    for ri, r in enumerate(rects):
        if not r['mag']:
            continue
        for side, (pos, span, e, out, S, axis) in r['edges'].items():
            if S <= 1.001:
                continue
            size = r['tw'] if axis == 0 else r['th']
            frac = abs(e - round(e)) > 0.01
            at_border = (abs(e) < 0.01 and out < 0) or (abs(e - size) < 0.01 and out > 0)
            # neighbours on screen: rects whose opposite side lies on this edge and overlaps along it
            qp, qlo, qhi = EA[opp[side]]
            ovs = np.minimum(qhi, span[1]) - np.maximum(qlo, span[0])
            cand = np.nonzero((np.abs(qp - pos) < 0.05) & (ovs > 0.01))[0]
            cand = [int(c) for c in cand if c != ri]
            if frac and abs(abs(e - round(e)) - 0.5) < 0.01:  # ends on a texel centre with a clamp strip beside it
                hit = False
                for (sx0, sy0, sx1, sy1, stk) in strips:
                    if stk != r['tk']:
                        continue
                    spos = {'L': sx1, 'R': sx0, 'T': sy1, 'B': sy0}[side]
                    slo, shi = (sy0, sy1) if axis == 0 else (sx0, sx1)
                    if abs(spos - pos) < 0.05 and min(shi, span[1]) - max(slo, span[0]) > 0.9 * (span[1] - span[0]):
                        hit = True; break
                if hit:
                    stats['edges_clamped'] = stats.get('edges_clamped', 0) + 1
                    continue
            k = 0.5 - 0.5 / S
            inn = texline(r, side, 1)
            if inn is None:
                continue
            outl = texline(r, side, 0) if not (at_border and r['wrap'][axis] != 1) else None
            covered = 0.0  # length of the edge along which a neighbour shows what the filter blends in
            worst = None; worstov = 0.0
            for c in cand:
                nb = rects[c]
                qpos, qspan, qe, qout, qS, qaxis = nb['edges'][opp[side]]
                lo = max(span[0], qspan[0]); hi = min(span[1], qspan[1]); ov = hi - lo
                ok = False
                if abs(qS - S) < 1e-3 * S:
                    if nb['tk'] == r['tk'] and qout == -out:
                        d = qe - e
                        if (abs(d) < 0.01 or (r['wrap'][axis] == 1 and abs(abs(d) - size) < 0.01)) and abs(along(r, axis, lo) - along(nb, axis, lo)) < 0.01:
                            ok = True  # the same texture carries on
                    if not ok and outl is not None:
                        nin = texline(nb, opp[side], 1, lo, hi); o2 = texline(r, side, 0, lo, hi)
                        if nin is not None and o2 is not None and len(nin) == len(o2) and float(np.abs(nin - o2).mean()) < 0.5:
                            ok = True  # the texels beyond the edge are what the neighbour shows (stitched copy)
                if ok:
                    covered += ov
                else:  # prefer a neighbour of the same texel size (a tile of the same picture) over one that merely ends there
                    score = ov + (1000.0 if abs(qS - S) < 1e-3 * S else 0.0)
                    if score > worstov:
                        worst = nb; worstov = score
            worstov = worstov % 1000.0
            vis = min(span[1], 480.0 if axis == 1 else 480.0) - max(span[0], 0.0)  # on screen at all?
            if axis == 0:
                onscreen = -0.01 <= pos <= 640.01 and min(span[1], 480.0) - max(span[0], 0.0) > 1.0
            else:
                onscreen = -0.01 <= pos <= 480.01 and min(span[1], 640.0) - max(span[0], 0.0) > 1.0
            if not onscreen:
                continue
            if covered > 0.98 * (span[1] - span[0]):
                stitched[0] += 1
                continue
            rec = dict(tag=tag, frame=frame, tex=r['tk'], tw=r['tw'], th=r['th'], fmt=r['fmt'], side=side, S=round(S, 3),
                       rect=[round(r['x0'], 2), round(r['y0'], 2), round(r['x1'], 2), round(r['y1'], 2)],
                       uv=[round(r['uL'], 3), round(r['vT'], 3), round(r['uR'], 3), round(r['vB'], 3)], frac=bool(frac),
                       len=round(span[1] - span[0], 2), wrap=r['wrap'][axis], blend=r['blend'], nb=None, covered=round(covered, 2))
            rec['a_in'] = round(float(inn[:, 3].mean()), 1)
            nb = worst
            if nb is not None:
                rec['nb'] = dict(tex=nb['tk'], tw=nb['tw'], th=nb['th'], uv=[round(nb['uL'], 3), round(nb['vT'], 3), round(nb['uR'], 3), round(nb['vB'], 3)],
                                 S=round(nb['edges'][opp[side]][4], 3), len=round(worstov, 2))
                nbl = texline(nb, opp[side], 1)
                if nbl is not None:
                    rec['nb']['a'] = round(float(nbl[:, 3].mean()), 1)
            if outl is None:
                if nb is None:
                    continue  # clamped edge with nothing beside it
                qspan = nb['edges'][opp[side]][1]
                lo = max(span[0], qspan[0]); hi = min(span[1], qspan[1])
                nin = texline(nb, opp[side], 1, lo, hi); own = texline(r, side, 1, lo, hi)
                if nin is None or own is None:
                    continue
                m = min(len(nin), len(own)); nin = nin[:m]; own = own[:m]
                rec['cls'] = 'abut'
                rec['amp'] = round(float(np.abs(nin - own).mean()), 2)  # the step that is not blended
                rec['a_out'] = round(float(nin[:, 3].mean()), 1)
                rec['len'] = round(worstov, 2)
            else:
                rec['cls'] = 'wrap' if at_border else 'bleed'
                rec['amp'] = round(float(k * np.abs(outl - inn).mean()), 2)
                rec['dout'] = round(float(np.abs(outl - inn).mean()), 2)
                deep = texline(r, side, 1, None, None, 1)
                rec['din'] = round(float(np.abs(deep - inn).mean()), 2) if deep is not None and len(deep) == len(inn) else -1
                rec['a_out'] = round(float(outl[:, 3].mean()), 1)
            recs.append(rec)
    stats['edges_matched'] = stitched[0]
    survey.strips = strips
    return stats, list(paths.values()), recs

def frame_lines(log, frame=None, second=False):
    """the [gx]/[prim]/[primv] lines of the first dumped frame (or of frame N for SIGUSR1 dumps); second: of the
    frame after it"""
    if second:
        first = frame_lines(log, frame)
        allf = frame_lines(log, frame, None)
        return allf[len(first):]
    out = []; on = frame is None; done = 0
    with open(log, errors='replace') as f:
        for l in f:
            if not on:
                if l.startswith('[boot] SIGUSR1: dumping GX state from frame %d' % frame):
                    on = True
                continue
            if l.startswith('[gx] ') or l.startswith('[prim'):
                out.append(l.rstrip('\n'))
                if l.startswith('[gx] GXCopyDisp') and len(out) > 8 and any(x.startswith('[prim]') for x in out[-400:]):
                    # a frame ends with its display copy (the feedback copies come before the last primitives)
                    done += 1
            elif l.startswith('[boot] SIGUSR1') and out:
                break
            if done and l.startswith('[gx] GXDrawDone') and second is not None:
                break
    return out

if __name__ == '__main__':
    a = sys.argv[1:]
    log, texdir, scale = a[0], a[1], float(a[2])
    frame = None; outf = None; tag = ''
    i = 3
    while i < len(a):
        if a[i] == '--frame': frame = int(a[i + 1])
        elif a[i] == '--out': outf = a[i + 1]
        elif a[i] == '--tag': tag = a[i + 1]
        i += 2
    lines = frame_lines(log, frame)
    stats, paths, recs = survey(lines, texdir, scale, tag, frame)
    if outf:
        with open(outf, 'a') as f:
            f.write(json.dumps(dict(kind='frame', tag=tag, frame=frame, stats=stats, paths=[{k: (v if not isinstance(v, tuple) else list(v)) for k, v in p.items()} for p in paths])) + '\n')
            for r in recs:
                f.write(json.dumps(r) + '\n')
    print('frame', frame, stats, 'lines', len(lines))
    for p in sorted(paths, key=lambda p: -p['area'])[:int(os.environ.get('TOP', '40'))]:
        print('  tex %s %4dx%-4d f%-2d wrap %s mag %d quads %4d rect %4d nonrect %4d persp %3d tris %3d full %3d sub %4d area %8.0f S %.2f..%.2f blend %s' % (
            p['tex'], p['w'], p['h'], p['fmt'], p['wrap'], p['mag'], p['quads'], p['rect'], p['nonrect'], p['persp'], p['tris'], p['full'], p['sub'], p['area'],
            p['minS'] if p['rect'] else 0, p['maxS'], p['blend']))
    agg = {}
    for r in recs:
        k = (r['cls'], r['tex'], r['tw'], r['th'])
        e = agg.setdefault(k, [0, 0.0, 0.0])
        e[0] += 1; e[1] = max(e[1], r['amp']); e[2] += r['len']
    for k, e in sorted(agg.items(), key=lambda x: -x[1][1]):
        print('  %-5s tex %s %dx%d: %d edges, max amp %.2f, total length %.0f' % (k + tuple(e)))
