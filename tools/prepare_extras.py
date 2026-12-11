r"""Stages the 3D viewer's files (Extras) from 'box art\' into 'extras\':

  cart.mesh, cart_normal.jpg, cart_orm.jpg   the NES cartridge model (shared by the three games),
                                             read from the FBX in box art\3D_model_NES_cartridge\
                                             source\NESCartridge.zip and its textures\ folder;
                                             ORM = ambient occlusion, roughness, metallic
  ddN\box_front/back/left/right/top/bottom.jpg   the six box faces (box art\doubledragonN\box)
  ddN\cart_color.jpg                         the cartridge's colour texture with that game's label
                                             (box art\doubledragonN\cartridge\label.png) on it
  ddN\manual_01..NN.jpg                      the manual's pages, front cover first, back cover last
                                             (box art\doubledragonN\manual.pdf)

Needs Pillow, numpy and pypdf.
usage: python tools\prepare_extras.py [source dir] [output dir]
       DD_EXTRAS=cart,box,manual and DD_GAMES=1,2,3 pick what to make (default: everything)
"""
import io, os, struct, sys, zipfile
_here = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _here]
import importlib.util
import numpy as np
from PIL import Image
_spec = importlib.util.spec_from_file_location('fbxfile', os.path.join(_here, 'fbxfile.py'))
fbxfile = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(fbxfile)

Image.MAX_IMAGE_PIXELS = None
ROOT = os.path.dirname(_here)
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'box art')
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, 'extras')
CART = os.path.join(SRC, '3D_model_NES_cartridge')
os.makedirs(OUT, exist_ok=True)


def save_jpg(im, path, cap=None, q=92):
    im = im.convert('RGB')
    if cap and max(im.size) > cap:
        s = cap / max(im.size)
        im = im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS)
    im.save(path, quality=q, subsampling=0 if q >= 95 else 2)
    print('  %s %dx%d' % (os.path.relpath(path, OUT), im.width, im.height))


# ------------------------------------------------------------------ box
def do_box(g, out):
    d = os.path.join(SRC, 'doubledragon%d' % g, 'box')
    print('box %d' % g)
    for src, dst in (('front', 'box_front'), ('back', 'box_back'), ('side_left', 'box_left'),
                     ('side_right', 'box_right'), ('top', 'box_top'), ('bottom', 'box_bottom')):
        save_jpg(Image.open(os.path.join(d, src + '.jpg')), os.path.join(out, dst + '.jpg'), cap=3072, q=92)


# ------------------------------------------------------------------ manual
def do_manual(g, out):
    import pypdf
    print('manual %d' % g)
    r = pypdf.PdfReader(os.path.join(SRC, 'doubledragon%d' % g, 'manual.pdf'))
    pages = []   # PIL images, or (jpeg bytes, image) kept as they are
    back_cover = None
    for p in r.pages:
        ims = sorted(p.images, key=lambda im: -im.image.size[0] * im.image.size[1])
        big = ims[0]
        w, h = big.image.size
        if w > h * 2:
            # a two-page spread (Double Dragon III). The first one is the outside of the cover:
            # its left half is blank in the scan, the back cover is a second picture over it.
            left, right = big.image.crop((0, 0, w // 2, h)), big.image.crop((w // 2, 0, w, h))
            if not pages:
                back = next((im.image for im in ims[1:] if abs(im.image.size[0] * 2 - w) <= 4), None)
                pages.append(right)
                back_cover = back if back is not None else left
                continue
            pages += [left, right]
        else:
            pages.append((big.data, big.image) if big.data[:2] == b'\xff\xd8' and max(w, h) <= 2400 else big.image)
    if back_cover is not None:
        pages.append(back_cover)
    if len(pages) % 2:
        pages.append(Image.new('RGB', pages[-1].size if isinstance(pages[-1], Image.Image) else pages[-1][1].size, (240, 238, 232)))
    for i, pg in enumerate(pages):
        name = os.path.join(out, 'manual_%02d.jpg' % (i + 1))
        if isinstance(pg, tuple):
            open(name, 'wb').write(pg[0])   # the scan itself, not re-encoded
            print('  %s %dx%d (as scanned)' % (os.path.relpath(name, OUT), *pg[1].size))
        else:
            save_jpg(pg, name, cap=2048, q=93)
    print('  %d pages' % len(pages))


# ------------------------------------------------------------------ cartridge
def triangulate(P, corners):
    """ear clipping (the model has n-gons up to 16 sides, some concave); P: positions indexed by
    corner. Returns corner triples."""
    pts = P[corners]
    n = np.zeros(3)
    for k in range(1, len(corners) - 1):
        n += np.cross(pts[k] - pts[0], pts[k + 1] - pts[0])
    if len(corners) <= 4 or np.linalg.norm(n) < 1e-12:
        return [(corners[0], corners[k], corners[k + 1]) for k in range(1, len(corners) - 1)]
    n /= np.linalg.norm(n)
    u = np.cross(n, [1, 0, 0] if abs(n[0]) < 0.9 else [0, 1, 0]); u /= np.linalg.norm(u)
    v = np.cross(n, u)
    q = [(p @ u, p @ v) for p in pts]   # counter-clockwise seen from the front
    idx = list(range(len(corners)))
    out = []

    def cross2(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = q[i0], q[i1], q[i2]
            if cross2(a, b, c) <= 1e-12: continue          # reflex corner
            if any(cross2(a, b, q[j]) >= 0 and cross2(b, c, q[j]) >= 0 and cross2(c, a, q[j]) >= 0
                   for j in idx if j not in (i0, i1, i2)):
                continue                                     # another corner inside
            out.append((corners[i0], corners[i1], corners[i2]))
            idx.pop(k)
            break
        else:
            break                                            # degenerate: fan the rest
    for k in range(1, len(idx) - 1):
        out.append((corners[idx[0]], corners[idx[k]], corners[idx[k + 1]]))
    return out


_label_rect = None


def cart_model():
    """cart.mesh + the shared normal / ORM maps; returns the label's rectangle in the texture"""
    global _label_rect
    if _label_rect: return _label_rect
    print('cartridge model')
    with zipfile.ZipFile(os.path.join(CART, 'source', 'NESCartridge.zip')) as z:
        name = next(n for n in z.namelist() if n.lower().endswith('.fbx'))
        root = fbxfile.read(z.read(name))
    geo = root.find('Objects').find('Geometry')
    P = np.array(geo.find('Vertices').props[0], np.float64).reshape(-1, 3)   # Y up, label on +Z
    P -= (P.min(0) + P.max(0)) / 2
    pvi = np.array(geo.find('PolygonVertexIndex').props[0], np.int64)
    corner_vert = np.where(pvi < 0, -pvi - 1, pvi)
    nl = geo.find('LayerElementNormal')
    assert nl.find('MappingInformationType').props[0] == 'ByPolygonVertex'
    cn = np.array(nl.find('Normals').props[0], np.float64).reshape(-1, 3)
    if nl.find('ReferenceInformationType').props[0] == 'IndexToDirect':
        cn = cn[np.array(nl.find('NormalsIndex').props[0])]
    cn /= np.maximum(np.linalg.norm(cn, axis=1, keepdims=True), 1e-20)
    uvl = geo.find('LayerElementUV')
    uvs = np.array(uvl.find('UV').props[0], np.float64).reshape(-1, 2)[np.array(uvl.find('UVIndex').props[0])]
    uvs = np.stack([uvs[:, 0], 1 - uvs[:, 1]], axis=1)   # image rows top first
    ends = np.nonzero(pvi < 0)[0]
    offs = np.r_[0, ends + 1]
    tris = []
    PC = P[corner_vert]
    for f in range(len(ends)):
        tris += triangulate(PC, list(range(offs[f], offs[f + 1])))
    tris = np.array(tris)

    key_index, verts, idx = {}, [], []
    for t in tris:
        p = P[corner_vert[t]]; w = uvs[t]
        e1, e2 = p[1] - p[0], p[2] - p[0]
        d1, d2 = w[1] - w[0], w[2] - w[0]
        r = d1[0] * d2[1] - d2[0] * d1[1]
        if abs(r) > 1e-20:
            T = (e1 * d2[1] - e2 * d1[1]) / r
            Bt = (e2 * d1[0] - e1 * d2[0]) / r
        else:
            T = np.zeros(3); Bt = np.zeros(3)
        for c in t:
            k = (int(corner_vert[c]), round(uvs[c][0] * 65536), round(uvs[c][1] * 65536),
                 round(cn[c][0] * 1000), round(cn[c][1] * 1000), round(cn[c][2] * 1000))
            i = key_index.get(k)
            if i is None:
                i = key_index[k] = len(verts)
                verts.append([P[corner_vert[c]], cn[c], uvs[c], np.zeros(3), np.zeros(3)])
            verts[i][3] += T; verts[i][4] += Bt
            idx.append(i)
    out = np.zeros((len(verts), 12), np.float32)
    for i, (p, n, w, T, Bt) in enumerate(verts):
        T = T - n * (n @ T)
        l = np.linalg.norm(T)
        if l < 1e-12:
            T = np.cross(n, [0, 1, 0] if abs(n[1]) < 0.9 else [1, 0, 0]); l = np.linalg.norm(T)
        T /= l
        # the normal map's green channel points up the image (OpenGL convention): sign from -Bt
        hand = -1.0 if np.cross(n, T) @ -Bt < 0 else 1.0
        out[i] = [*p, *n, *w, *T, hand]
    with open(os.path.join(OUT, 'cart.mesh'), 'wb') as f:
        f.write(b'DDMS' + struct.pack('<II', len(out), len(idx)))
        f.write(out.tobytes())
        f.write(np.array(idx, np.uint32).tobytes())
    print('  cart.mesh %d vertices, %d triangles, size %s' % (len(out), len(idx) // 3, np.round(P.max(0) - P.min(0), 3)))

    # the label: the faces that use the left part of the texture are the front (+Z) and the top
    # end (+Y); their texture area is the whole label, turned 180 degrees (the end strip at the
    # bottom, upright)
    tex = os.path.join(CART, 'textures')
    color = Image.open(os.path.join(tex, 'NESCartridge_BaseColor.png'))
    W, H = color.size
    lab_corners = []
    for f in range(len(ends)):
        c = np.arange(offs[f], offs[f + 1])
        if uvs[c].mean(0)[0] < 0.5 and (cn[c].mean(0)[2] > 0.9 or cn[c].mean(0)[1] > 0.9): lab_corners += list(c)
    lo, hi = uvs[lab_corners].min(0), uvs[lab_corners].max(0)
    x0, y0, x1, y1 = round(lo[0] * W), round(lo[1] * H), round(hi[0] * W), round(hi[1] * H)
    print('  label at %d,%d-%d,%d of the texture' % (x0, y0, x1, y1))
    save_jpg(Image.open(os.path.join(tex, 'NESCartridge_NormalOpenGL.png')), os.path.join(OUT, 'cart_normal.jpg'), cap=2048, q=95)
    ao = Image.open(os.path.join(tex, 'NESCartridge_AO.png')).convert('L')
    rough = Image.open(os.path.join(tex, 'NESCartridge_Roughness.png')).convert('L').resize(ao.size)
    metal = Image.open(os.path.join(tex, 'NESCartridge_Metallic.png')).convert('L').resize(ao.size)
    # the printed label is paper: matte, whatever the placeholder's roughness was
    sx, sy = ao.width / W, ao.height / H
    rough.paste(200, (round(x0 * sx), round(y0 * sy), round(x1 * sx), round(y1 * sy)))
    save_jpg(Image.merge('RGB', (ao, rough, metal)), os.path.join(OUT, 'cart_orm.jpg'), cap=2048, q=92)
    _label_rect = (x0, y0, x1, y1)
    return _label_rect


def do_cart(g, out):
    x0, y0, x1, y1 = cart_model()
    print('cartridge %d' % g)
    color = Image.open(os.path.join(CART, 'textures', 'NESCartridge_BaseColor.png')).convert('RGB')
    a = np.asarray(color)
    plastic = tuple(int(v) for v in np.median(a[a.shape[0] // 4:a.shape[0] // 3, int(a.shape[1] * 0.62):int(a.shape[1] * 0.68)].reshape(-1, 3), 0))
    label = Image.open(os.path.join(SRC, 'doubledragon%d' % g, 'cartridge', 'label.png')).convert('RGBA')
    al = np.asarray(label)[..., 3]
    ys, xs = np.nonzero(al > 128)
    label = label.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))   # the transparent margin off
    # label.png has the end strip on top, printed upside down: turned over, as the texture has it
    label = label.rotate(180).resize((x1 - x0, y1 - y0), Image.LANCZOS)
    under = Image.new('RGBA', label.size, plastic + (255,))   # its rounded corners show the plastic
    color.paste(Image.alpha_composite(under, label).convert('RGB'), (x0, y0))
    save_jpg(color, os.path.join(out, 'cart_color.jpg'), cap=4096, q=93)


if __name__ == '__main__':
    what = set(os.environ.get('DD_EXTRAS', 'cart,box,manual').split(','))
    games = [int(x) for x in os.environ.get('DD_GAMES', '1,2,3').split(',')]
    for g in games:
        out = os.path.join(OUT, 'dd%d' % g)
        os.makedirs(out, exist_ok=True)
        if 'cart' in what: do_cart(g, out)
        if 'box' in what: do_box(g, out)
        if 'manual' in what: do_manual(g, out)
