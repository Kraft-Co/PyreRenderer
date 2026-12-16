"""Generates every sample asset in assets/ from code. Nothing is downloaded.

    python tools/gen_assets.py
"""
import json
import math
import os
import random
import struct
import zlib

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")


# ---------------------------------------------------------------- images

def png(width, height, rgb):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    raw = b"".join(b"\x00" + bytes(rgb[y * width * 3:(y + 1) * width * 3]) for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def value_noise(size, cells, seed):
    """Tileable value noise in [0, 1]."""
    rnd = random.Random(seed)
    grid = [[rnd.random() for _ in range(cells)] for _ in range(cells)]
    out = [0.0] * (size * size)
    for y in range(size):
        fy = y * cells / size
        iy, ty = int(fy), fy - int(fy)
        ty = ty * ty * (3 - 2 * ty)
        for x in range(size):
            fx = x * cells / size
            ix, tx = int(fx), fx - int(fx)
            tx = tx * tx * (3 - 2 * tx)
            a, b = grid[iy % cells][ix % cells], grid[iy % cells][(ix + 1) % cells]
            c, d = grid[(iy + 1) % cells][ix % cells], grid[(iy + 1) % cells][(ix + 1) % cells]
            top = a + (b - a) * tx
            out[y * size + x] = top + (c + (d - c) * tx - top) * ty
    return out


def fbm(size, cells, seed, octaves=4):
    total, amp, norm = [0.0] * (size * size), 1.0, 0.0
    for o in range(octaves):
        layer = value_noise(size, cells << o, seed + o)
        total = [t + amp * v for t, v in zip(total, layer)]
        norm += amp
        amp *= 0.5
    return [t / norm for t in total]


def byte(v):
    return 0 if v < 0 else 255 if v > 1 else int(v * 255 + 0.5)


def normal_map(size, height, strength):
    rgb = bytearray(size * size * 3)
    for y in range(size):
        for x in range(size):
            dx = (height[y * size + (x + 1) % size] - height[y * size + (x - 1) % size]) * strength
            dy = (height[((y + 1) % size) * size + x] - height[((y - 1) % size) * size + x]) * strength
            # Image rows grow downwards; the normal map's +Y points up.
            nx, ny, nz = -dx, dy, 1.0
            l = math.sqrt(nx * nx + ny * ny + nz * nz)
            i = (y * size + x) * 3
            rgb[i:i + 3] = bytes((byte(nx / l * 0.5 + 0.5), byte(ny / l * 0.5 + 0.5), byte(nz / l * 0.5 + 0.5)))
    return png(size, size, rgb)


def surface(size, seed, color_a, color_b, rough, metal, strength, pattern="noise", rows=4):
    """Returns (baseColor, occlusion-roughness-metallic, normal) PNGs."""
    coarse = fbm(size, 4, seed)
    fine = fbm(size, 32, seed + 50, 3)
    base, orm, height = bytearray(size * size * 3), bytearray(size * size * 3), [0.0] * (size * size)
    rnd = random.Random(seed)
    shades = [rnd.uniform(0.82, 1.12) for _ in range(rows * rows * 2 + rows)]
    for y in range(size):
        for x in range(size):
            i = y * size + x
            gap, shade = 0.0, 1.0
            if pattern in ("blocks", "tiles"):
                row = y * rows // size
                offset = (size // rows) if pattern == "blocks" and row % 2 else 0
                width = size * 2 // rows if pattern == "blocks" else size // rows
                col = ((x + offset) % size) // width
                ex = min((x + offset) % width, width - 1 - (x + offset) % width)
                ey = min(y % (size // rows), size // rows - 1 - y % (size // rows))
                gap = max(0.0, 1.0 - min(ex, ey) / (size / 90.0))
                shade = shades[(row * rows + col) % len(shades)]
            elif pattern == "weave":
                gap = 0.25 * (math.sin(x * math.pi / 2) * math.sin(y * math.pi / 2) + 1) * 0.5
            elif pattern == "brushed":
                coarse[i] = coarse[(y * size) + (x // 8)]
            t = coarse[i]
            c = [(a + (b - a) * t) * shade * (0.88 + 0.24 * fine[i]) * (1 - 0.55 * gap) for a, b in
                 zip(color_a, color_b)]
            base[i * 3:i * 3 + 3] = bytes(byte(v) for v in c)
            orm[i * 3:i * 3 + 3] = bytes((byte(1 - 0.6 * gap), byte(rough + 0.25 * (coarse[i] - 0.5) + 0.3 * gap),
                                          byte(metal)))
            height[i] = fine[i] * 0.35 + coarse[i] * 0.4 - gap
    return png(size, size, base), png(size, size, orm), normal_map(size, height, strength)


# ---------------------------------------------------------------- geometry

class Geo:
    def __init__(self):
        self.p, self.n, self.t, self.i = [], [], [], []

    def vertex(self, p, n, uv):
        self.p.append(p)
        self.n.append(n)
        self.t.append(uv)
        return len(self.p) - 1

    def quad(self, a, b, c, d):
        self.i += [a, b, c, a, c, d]

    def grid(self, nu, nv, f):
        """f(u, v) -> (position, normal, uv); counter clockwise when u is right and v is up."""
        start = len(self.p)
        for j in range(nv + 1):
            for i in range(nu + 1):
                self.vertex(*f(i / nu, j / nv))
        for j in range(nv):
            for i in range(nu):
                a = start + j * (nu + 1) + i
                self.quad(a, a + 1, a + nu + 2, a + nu + 1)

    def box(self, lo, hi, uvscale=0.5):
        (x0, y0, z0), (x1, y1, z1) = lo, hi
        faces = [((1, 0, 0), [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], 2, 1),
                 ((-1, 0, 0), [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], 2, 1),
                 ((0, 1, 0), [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)], 0, 2),
                 ((0, -1, 0), [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)], 0, 2),
                 ((0, 0, 1), [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], 0, 1),
                 ((0, 0, -1), [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)], 0, 1)]
        for n, corners, u, v in faces:
            self.quad(*[self.vertex(c, n, (c[u] * uvscale, -c[v] * uvscale)) for c in corners])

    def lathe(self, profile, center, segments=24, uv=(3.0, 1.0)):
        """Revolves (radius, height) pairs, listed bottom to top, around +Y."""
        cx, cy, cz = center
        length = 0.0
        for (r0, y0), (r1, y1) in zip(profile, profile[1:]):
            d = math.hypot(r1 - r0, y1 - y0)
            if d == 0:
                continue
            nr, ny = (y1 - y0) / d, -(r1 - r0) / d

            def f(u, v, r0=r0, y0=y0, r1=r1, y1=y1, nr=nr, ny=ny, length=length, d=d):
                a = u * 2 * math.pi
                r, y = r0 + (r1 - r0) * v, y0 + (y1 - y0) * v
                s, c = math.sin(a), math.cos(a)
                return (cx + r * s, cy + y, cz + r * c), (nr * s, ny, nr * c), (u * uv[0], -(length + v * d) * uv[1])

            self.grid(segments, 1, f)
            length += d

    def torus(self, center, radius, tube, axis="y", nu=48, nv=16, arc=(0.0, 2 * math.pi)):
        def place(x, y, z):
            if axis == "y":
                return (x, z, -y)
            if axis == "z":
                return (x, y, z)
            return (z, y, -x)

        def f(u, v):
            a, b = arc[0] + u * (arc[1] - arc[0]), v * 2 * math.pi
            ca, sa, cb, sb = math.cos(a), math.sin(a), math.cos(b), math.sin(b)
            p = place((radius + tube * cb) * ca, (radius + tube * cb) * sa, tube * sb)
            return (tuple(c + q for c, q in zip(center, p)), place(cb * ca, cb * sa, sb), (u * 8, v))

        self.grid(nu, nv, f)


def knot_point(t, scale):
    r = 2 + math.cos(3 * t)
    return (scale * r * math.cos(2 * t), scale * math.sin(3 * t) * 1.2, scale * r * math.sin(2 * t))


def torus_knot(scale, tube, nu=240, nv=20):
    g = Geo()

    def sub(a, b):
        return tuple(x - y for x, y in zip(a, b))

    def norm(a):
        l = math.sqrt(sum(x * x for x in a)) or 1
        return tuple(x / l for x in a)

    def cross(a, b):
        return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])

    def f(u, v):
        t = u * 2 * math.pi
        p = knot_point(t, scale)
        tangent = norm(sub(knot_point(t + 0.001, scale), knot_point(t - 0.001, scale)))
        side = norm(cross(tangent, (0, 1, 0)))
        up = cross(side, tangent)
        a = v * 2 * math.pi
        n = tuple(math.cos(a) * s + math.sin(a) * q for s, q in zip(side, up))
        return tuple(c + tube * m for c, m in zip(p, n)), n, (u * 24, v * 2)

    g.grid(nu, nv, f)
    return g


# ---------------------------------------------------------------- glTF

class GLB:
    def __init__(self):
        self.bin = bytearray()
        self.doc = {"asset": {"version": "2.0", "generator": "gen_assets.py"}, "scene": 0,
                    "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "materials": [], "accessors": [],
                    "bufferViews": [], "images": [], "textures": [], "samplers": [{}], "buffers": []}

    def view(self, data):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)})
        self.bin += data
        return len(self.doc["bufferViews"]) - 1

    def accessor(self, rows, kind, component):
        flat = [v for row in rows for v in (row if isinstance(row, tuple) else (row,))]
        fmt = "f" if component == 5126 else "I"
        a = {"bufferView": self.view(struct.pack(f"<{len(flat)}{fmt}", *flat)), "componentType": component,
             "count": len(rows), "type": kind}
        if kind == "VEC3":
            a["min"] = [min(r[i] for r in rows) for i in range(3)]
            a["max"] = [max(r[i] for r in rows) for i in range(3)]
        self.doc["accessors"].append(a)
        return len(self.doc["accessors"]) - 1

    def texture(self, data):
        self.doc["images"].append({"bufferView": self.view(data), "mimeType": "image/png"})
        self.doc["textures"].append({"source": len(self.doc["images"]) - 1, "sampler": 0})
        return len(self.doc["textures"]) - 1

    def material(self, name, color=(1, 1, 1, 1), metallic=1.0, roughness=1.0, maps=None, emissive=None,
                 strength=1.0, double_sided=False):
        m = {"name": name, "pbrMetallicRoughness": {"baseColorFactor": list(color), "metallicFactor": metallic,
                                                    "roughnessFactor": roughness}}
        if maps:
            base, orm, normal = (self.texture(x) for x in maps)
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": base}
            m["pbrMetallicRoughness"]["metallicRoughnessTexture"] = {"index": orm}
            m["occlusionTexture"] = {"index": orm}
            m["normalTexture"] = {"index": normal}
        if emissive:
            m["emissiveFactor"] = list(emissive)
            if strength != 1.0:
                m["extensions"] = {"KHR_materials_emissive_strength": {"emissiveStrength": strength}}
                self.doc["extensionsUsed"] = ["KHR_materials_emissive_strength"]
        if double_sided:
            m["doubleSided"] = True
        self.doc["materials"].append(m)
        return len(self.doc["materials"]) - 1

    def mesh(self, name, parts):
        prims = []
        for geo, material in parts:
            prims.append({"attributes": {"POSITION": self.accessor(geo.p, "VEC3", 5126),
                                         "NORMAL": self.accessor(geo.n, "VEC3", 5126),
                                         "TEXCOORD_0": self.accessor(geo.t, "VEC2", 5126)},
                          "indices": self.accessor(geo.i, "SCALAR", 5125), "material": material})
        self.doc["meshes"].append({"name": name, "primitives": prims})
        self.doc["nodes"].append({"name": name, "mesh": len(self.doc["meshes"]) - 1})
        self.doc["scenes"][0]["nodes"].append(len(self.doc["nodes"]) - 1)

    def write(self, path):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.doc["buffers"] = [{"byteLength": len(self.bin)}]
        text = json.dumps(self.doc, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(self.bin)))
            f.write(struct.pack("<II", len(text), 0x4E4F534A) + text)
            f.write(struct.pack("<II", len(self.bin), 0x004E4942) + self.bin)


# ---------------------------------------------------------------- models

def lantern():
    g = GLB()
    bronze = g.material("bronze", maps=surface(512, 11, (0.80, 0.52, 0.28), (0.45, 0.30, 0.20), 0.34, 1.0, 3.0))
    steel = g.material("steel", maps=surface(512, 23, (0.62, 0.64, 0.68), (0.42, 0.44, 0.48), 0.30, 1.0, 1.2,
                                             "brushed"))
    stone = g.material("stone", metallic=0.0,
                       maps=surface(512, 5, (0.34, 0.32, 0.30), (0.55, 0.52, 0.48), 0.8, 0.0, 5.0, "blocks"))
    glow = g.material("glow", color=(0.9, 0.5, 0.2, 1), metallic=0.0, roughness=0.6, emissive=(1.0, 0.55, 0.18),
                      strength=6.0)
    base, frame, cage, core = Geo(), Geo(), Geo(), Geo()
    base.lathe([(0.0, 0.0), (1.15, 0.0), (1.15, 0.18), (0.95, 0.24), (0.95, 0.38), (0.0, 0.38)], (0, 0, 0), 48,
               (4.0, 0.8))
    frame.lathe([(0.0, 0.38), (0.72, 0.38), (0.78, 0.48), (0.55, 0.56), (0.35, 0.62), (0.0, 0.62)], (0, 0, 0), 40)
    frame.lathe([(0.0, 1.92), (0.62, 1.92), (0.82, 2.0), (0.60, 2.16), (0.24, 2.34), (0.12, 2.42), (0.0, 2.44)],
                (0, 0, 0), 40)
    frame.torus((0, 2.60, 0), 0.17, 0.04, "z")
    for k in range(6):
        a = k * math.pi / 3
        x, z = 0.56 * math.sin(a), 0.56 * math.cos(a)
        cage.lathe([(0.0, 0.60), (0.045, 0.60), (0.045, 1.94), (0.0, 1.94)], (x, 0, z), 12, (1.0, 1.0))
    for y in (0.86, 1.68):
        cage.torus((0, y, 0), 0.56, 0.035, "y", 64, 10)
    core.lathe([(0.0, 0.80), (0.20, 0.86), (0.30, 1.05), (0.31, 1.28), (0.24, 1.55), (0.10, 1.72), (0.0, 1.76)],
               (0, 0, 0), 32)
    g.mesh("lantern", [(base, stone), (frame, bronze), (cage, steel), (core, glow)])
    g.write(os.path.join(OUT, "lantern.glb"))


def knot_obj():
    g = torus_knot(0.32, 0.17)
    base, _, normal = surface(256, 31, (0.08, 0.30, 0.55), (0.10, 0.55, 0.60), 0.35, 0.0, 2.0, "tiles", 8)
    open(os.path.join(OUT, "knot_color.png"), "wb").write(base)
    open(os.path.join(OUT, "knot_normal.png"), "wb").write(normal)
    with open(os.path.join(OUT, "knot.mtl"), "w", newline="\n") as f:
        f.write("newmtl glaze\nKd 1 1 1\nPr 0.25\nPm 0\nmap_Kd knot_color.png\nnorm knot_normal.png\n")
    with open(os.path.join(OUT, "knot.obj"), "w", newline="\n") as f:
        f.write("mtllib knot.mtl\nusemtl glaze\n")
        f.writelines("v %.5f %.5f %.5f\n" % p for p in g.p)
        f.writelines("vt %.5f %.5f\n" % (u, 1 - v) for u, v in g.t)
        f.writelines("vn %.4f %.4f %.4f\n" % n for n in g.n)
        for a, b, c in zip(g.i[0::3], g.i[1::3], g.i[2::3]):
            f.write(f"f {a+1}/{a+1}/{a+1} {b+1}/{b+1}/{b+1} {c+1}/{c+1}/{c+1}\n")


def hall():
    """A two storey colonnaded courtyard, open to the sky: the many-lights test scene."""
    g = GLB()
    wall = g.material("wall", metallic=0.0, maps=surface(512, 41, (0.55, 0.46, 0.34), (0.70, 0.62, 0.48), 0.85,
                                                         0.0, 4.0, "blocks", 6))
    floor = g.material("floor", metallic=0.0, maps=surface(512, 42, (0.30, 0.27, 0.25), (0.52, 0.46, 0.40), 0.45,
                                                           0.0, 3.0, "tiles", 4))
    column = g.material("column", metallic=0.0, maps=surface(256, 43, (0.66, 0.60, 0.50), (0.78, 0.72, 0.62), 0.7,
                                                             0.0, 2.5))
    bronze = g.material("bronze", maps=surface(256, 44, (0.80, 0.55, 0.30), (0.50, 0.34, 0.22), 0.35, 1.0, 2.0))
    cloth = [g.material(f"cloth{k}", metallic=0.0, double_sided=True,
                        maps=surface(256, 60 + k, c, tuple(v * 0.75 for v in c), 0.9, 0.0, 1.5, "weave"))
             for k, c in enumerate([(0.62, 0.05, 0.05), (0.06, 0.34, 0.12), (0.06, 0.12, 0.50)])]
    walls, floors, columns, metal = Geo(), Geo(), Geo(), Geo()
    cloths = [Geo(), Geo(), Geo()]

    floors.box((-15, -0.4, -8), (15, 0, 8), 0.3)
    walls.box((-15.6, -0.4, -8.6), (-15, 10, 8.6), 0.35)
    walls.box((15, -0.4, -8.6), (15.6, 10, 8.6), 0.35)
    walls.box((-15, -0.4, -8.6), (15, 10, -8), 0.35)
    walls.box((-15, -0.4, 8), (15, 10, 8.6), 0.35)
    # Gallery floor around the open court, and a roof rim above it.
    for y0, y1 in ((4.3, 4.8), (8.8, 9.2)):
        for z0, z1 in ((-8, -4.2), (4.2, 8)):
            floors.box((-15, y0, z0), (15, y1, z1), 0.3)
        for x0, x1 in ((-15, -11.2), (11.2, 15)):
            floors.box((x0, y0, -4.2), (x1, y1, 4.2), 0.3)

    def pillar(x, z, base, height, radius):
        columns.box((x - radius * 1.5, base, z - radius * 1.5), (x + radius * 1.5, base + 0.25, z + radius * 1.5), 1)
        top = base + height
        columns.lathe([(radius * 1.25, base + 0.25), (radius * 1.05, base + 0.45), (radius, base + 0.5),
                       (radius * 0.86, top - 0.5), (radius * 1.1, top - 0.35), (radius * 1.4, top - 0.2)],
                      (x, 0, z), 20, (3.0, 0.6))
        columns.box((x - radius * 1.55, top - 0.2, z - radius * 1.55), (x + radius * 1.55, top, z + radius * 1.55), 1)

    xs = [-11.2 + i * 3.2 for i in range(8)]
    zs = [-4.2 + i * 2.8 for i in range(4)]
    spots = [(x, z) for x in xs for z in (-4.2, 4.2)] + [(x, z) for x in (-11.2, 11.2) for z in zs[1:-1]]
    for x, z in spots:
        pillar(x, z, 0.0, 3.3, 0.30)
        pillar(x, z, 4.8, 3.1, 0.22)
    for a, b in zip(xs, xs[1:]):
        for z in (-4.2, 4.2):
            for y, r, t in ((3.0, 1.35, 0.14), (7.6, 1.38, 0.10)):
                columns.torus(((a + b) / 2, y - (0.15 if y > 4 else 0), z), r, t, "z", 24, 10, (0.0, math.pi))
            metal.box((a, 5.6, z - 0.04), (b, 5.68, z + 0.04), 1)
            for k in range(1, 8):
                px = a + (b - a) * k / 8
                metal.box((px - 0.025, 4.8, z - 0.025), (px + 0.025, 5.6, z + 0.025), 1)
    # Curtains hanging from the gallery.
    for k, i in enumerate((0, 2, 4, 6)):
        for side in (-1, 1):
            x0, x1, z = xs[i] + 0.45, xs[i + 1] - 0.45, side * 3.7
            colour = (k + (side > 0)) % 3

            def f(u, v, x0=x0, x1=x1, z=z):
                sway = 0.14 * math.sin(u * math.pi * 7) * (1.15 - v)
                slope = 0.14 * math.pi * 7 * math.cos(u * math.pi * 7) * (1.15 - v) / (x1 - x0)
                l = math.hypot(slope, 1)
                return ((x0 + (x1 - x0) * u, 1.5 + 2.8 * v, z + sway), (-slope / l, 0.0, 1 / l), (u * 3, -v * 3))

            cloths[colour].grid(42, 10, f)
            metal.box((x0 - 0.1, 4.27, z - 0.04), (x1 + 0.1, 4.33, z + 0.04), 1)
    # Planters and bowls along the court.
    for x in (-8.0, -2.7, 2.7, 8.0):
        for z in (-2.6, 2.6):
            metal.lathe([(0.0, 0.0), (0.30, 0.0), (0.22, 0.12), (0.16, 0.45), (0.48, 0.78), (0.55, 0.95),
                         (0.45, 0.95), (0.30, 0.82), (0.0, 0.8)], (x, 0, z), 28)
    floors.box((-2.2, 0, -1.2), (2.2, 0.25, 1.2), 0.5)
    g.mesh("hall", [(walls, wall), (floors, floor), (columns, column), (metal, bronze)]
           + [(c, cloth[k]) for k, c in enumerate(cloths)])
    g.write(os.path.join(OUT, "hall.glb"))


def sky():
    """An evening sky with a sun, a few buildings on the horizon and a warm ground."""
    width, height = 1024, 512
    sun = (0.45, 0.55, 0.70)
    sl = math.sqrt(sum(v * v for v in sun))
    sun = tuple(v / sl for v in sun)
    clouds = fbm(256, 4, 90, 5)
    rnd = random.Random(8)
    towers = [(rnd.random(), rnd.uniform(0.008, 0.03), rnd.uniform(0.02, 0.16)) for _ in range(40)]
    skyline = [max([h for c, w, h in towers if abs((x / width - c + 0.5) % 1 - 0.5) < w], default=0.0)
               for x in range(width)]

    def rgbe(c):
        m = max(c)
        if m < 1e-32:
            return (0, 0, 0, 0)
        frac, e = math.frexp(m)
        s = frac * 256 / m
        return (int(c[0] * s), int(c[1] * s), int(c[2] * s), e + 128)

    out = bytearray(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n" + b"-Y %d +X %d\n" % (height, width))
    for y in range(height):
        theta = (y + 0.5) / height * math.pi
        up, ring = math.cos(theta), math.sin(theta)
        row = []
        for x in range(width):
            phi = ((x + 0.5) / width - 0.5) * 2 * math.pi
            d = (ring * math.cos(phi), up, ring * math.sin(phi))
            if up >= 0:
                t = (1 - up) ** 3
                c = [0.14 + 0.75 * t, 0.27 + 0.45 * t, 0.62 + 0.10 * t]
                n = clouds[(int(y * 1.6) % 256) * 256 + (x // 4) % 256]
                cover = max(0.0, min(1.0, (n - 0.52) * 4)) * min(1.0, up * 6)
                c = [v + (target - v) * cover for v, target in zip(c, (1.15, 1.0, 0.92))]
                align = max(0.0, sum(a * b for a, b in zip(d, sun)))
                glow = align ** 300 * 8 + align ** 12 * 0.5
                disc = 450.0 if align > 0.9996 else 0.0
                c = [v + (glow + disc) * k for v, k in zip(c, (1.0, 0.82, 0.58))]
                if up < skyline[x]:
                    lit = (x // 3 * 7 + y // 4 * 13) % 29 == 0
                    c = [2.4, 1.7, 0.8] if lit else [0.035, 0.04, 0.055]
            else:
                t = min(1.0, -up * 5)
                c = [0.34 - 0.22 * t, 0.27 - 0.18 * t, 0.20 - 0.14 * t]
            row.append(rgbe(c))
        out += bytes([2, 2, width >> 8, width & 255])
        for channel in range(4):
            values, x = [p[channel] for p in row], 0
            while x < width:
                run = 1
                while x + run < width and run < 127 and values[x + run] == values[x]:
                    run += 1
                if run > 2:
                    out += bytes([128 + run, values[x]])
                    x += run
                    continue
                end = x
                while end < width and end - x < 128 and not (
                        end + 2 < width and values[end] == values[end + 1] == values[end + 2]):
                    end += 1
                out += bytes([end - x]) + bytes(values[x:end])
                x = end
    with open(os.path.join(OUT, "sky.hdr"), "wb") as f:
        f.write(out)


def main():
    os.makedirs(OUT, exist_ok=True)
    lantern()
    knot_obj()
    hall()
    sky()
    print("assets written to", OUT)


if __name__ == "__main__":
    main()
