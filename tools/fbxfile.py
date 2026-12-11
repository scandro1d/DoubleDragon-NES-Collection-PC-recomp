"""Minimal reader for binary FBX files (enough to pull a mesh out: nodes, properties, arrays)."""
import struct, zlib


class Node:
    def __init__(self, name, props, children):
        self.name, self.props, self.children = name, props, children

    def find(self, name):
        return next((c for c in self.children if c.name == name), None)

    def all(self, name):
        return [c for c in self.children if c.name == name]

    def __repr__(self):
        return 'Node(%s, %d props, %d children)' % (self.name, len(self.props), len(self.children))


_ARR = {b'f': ('f', 4), b'd': ('d', 8), b'l': ('q', 8), b'i': ('i', 4), b'b': ('b', 1)}


def _prop(d, o):
    t = d[o:o + 1]; o += 1
    if t == b'Y': return struct.unpack_from('<h', d, o)[0], o + 2
    if t == b'C': return d[o] != 0, o + 1
    if t == b'I': return struct.unpack_from('<i', d, o)[0], o + 4
    if t == b'F': return struct.unpack_from('<f', d, o)[0], o + 4
    if t == b'D': return struct.unpack_from('<d', d, o)[0], o + 8
    if t == b'L': return struct.unpack_from('<q', d, o)[0], o + 8
    if t in (b'S', b'R'):
        n = struct.unpack_from('<I', d, o)[0]; o += 4
        v = d[o:o + n]
        return (v.decode('utf-8', 'replace') if t == b'S' else v), o + n
    if t.lower() in _ARR:
        n, enc, clen = struct.unpack_from('<III', d, o); o += 12
        raw = d[o:o + clen]
        if enc == 1: raw = zlib.decompress(raw)
        fmt, sz = _ARR[t.lower()] if t in _ARR else _ARR[t]
        return list(struct.unpack('<%d%s' % (n, fmt), raw[:n * sz])), o + clen
    raise ValueError('unknown FBX property type %r at %d' % (t, o - 1))


def _node(d, o, big):
    if big:
        end, nprops, plen = struct.unpack_from('<QQQ', d, o); o += 24
    else:
        end, nprops, plen = struct.unpack_from('<III', d, o); o += 12
    nl = d[o]; o += 1
    if end == 0: return None, o
    name = d[o:o + nl].decode('ascii', 'replace'); o += nl
    props = []
    for _ in range(nprops):
        v, o = _prop(d, o)
        props.append(v)
    children = []
    while o < end:
        c, o = _node(d, o, big)
        if c is None: break
        children.append(c)
    return Node(name, props, children), end


def read(src):
    """src: a file path, or the file's bytes"""
    d = src if isinstance(src, (bytes, bytearray)) else open(src, 'rb').read()
    assert d[:20] == b'Kaydara FBX Binary  ', 'not a binary FBX file'
    ver = struct.unpack_from('<I', d, 23)[0]
    big = ver >= 7500
    o, top = 27, []
    while o < len(d):
        n, o = _node(d, o, big)
        if n is None: break
        top.append(n)
    return Node('root', [ver], top)
