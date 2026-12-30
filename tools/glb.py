"""Flat-shaded, vertex-colored GLB mesh writer shared by the asset generators."""

import json
import math
import struct
from math import sin, cos, tau

P = []
N = []
C = []


def tri(a, b, c, col, *, normal_hint=None):
    u = [x - y for x, y in zip(b, a)]
    v = [x - y for x, y in zip(c, a)]
    n = [u[i - 2] * v[i - 1] - u[i - 1] * v[i - 2] for i in range(3)]
    length = math.hypot(*n)
    if length < 1e-7:
        return
    if normal_hint is not None:
        # Soften the lighting across small facets without rounding the silhouette.
        n = [0.32 * x / length + 0.68 * y for x, y in zip(n, normal_hint)]
        length = math.hypot(*n)
    P.extend([a, b, c])
    N.extend([[x / length for x in n]] * 3)
    C.extend([bytes.fromhex(col + "ff")] * 3)


def stack(x, z, y, r, *layers, n=12):
    def pt(i, h, d):
        return (x + d * cos(i * tau / n), h, z + d * sin(i * tau / n))

    for h, d, col in layers:
        for i in range(n):
            a, b, c, e = pt(i, y, r), pt(i + 1, y, r), pt(i + 1, h, d), pt(i, h, d)
            tri(a, e, c, col)
            tri(a, c, b, col)
            if (h, d, col) == layers[-1]:
                tri((x, h, z), c, e, col)
            if h == layers[0][0]:
                tri((x, y, z), a, b, col)
        y, r = h, d


def save(name, texcoords=None):
    pack = struct.pack
    data = b""
    views = []
    acc = []
    attributes = dict(POSITION=0, NORMAL=1, COLOR_0=2)
    arrays = [P, N, C]
    if texcoords is not None:
        if len(texcoords) != len(P):
            raise ValueError("Each vertex needs one UV pair")
        attributes["TEXCOORD_0"] = len(arrays)
        arrays.append(texcoords)
    for arr in arrays:
        width = len(arr[0])
        buf = (
            b"".join(arr) if arr is C else b"".join(pack(f"<{width}f", *v) for v in arr)
        )
        acc.append(
            dict(
                bufferView=len(views),
                componentType=5121 if arr is C else 5126,
                count=len(P),
                type=f"VEC{width}",
            )
        )
        views.append(
            dict(buffer=0, byteOffset=len(data), byteLength=len(buf), target=34962)
        )
        data += buf
    acc[0].update(min=list(map(min, zip(*P))), max=list(map(max, zip(*P))))
    acc[2]["normalized"] = True
    j = json.dumps(
        dict(
            asset=dict(version="2.0"),
            scene=0,
            scenes=[dict(nodes=[0])],
            nodes=[dict(mesh=0)],
            meshes=[dict(primitives=[dict(attributes=attributes)])],
            buffers=[dict(byteLength=len(data))],
            bufferViews=views,
            accessors=acc,
        )
    ).encode()
    j += b" " * (-len(j) % 4)
    open("assets/models/" + name + ".glb", "wb").write(
        pack("<4sIII4s", b"glTF", 2, 28 + len(j) + len(data), len(j), b"JSON")
        + j
        + pack("<I4s", len(data), b"BIN\0")
        + data
    )
    P.clear()
    N.clear()
    C.clear()
