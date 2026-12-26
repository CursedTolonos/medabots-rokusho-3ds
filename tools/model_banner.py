#!/usr/bin/env python3
"""Models the logo that the HOME Menu shows for the port in 3D: platform/3ds/banner.cgfx.

    model_banner.py PYCGFX [OUTPUT]

PYCGFX is a copy of https://github.com/skyfloogle/pycgfx (tried with 6c2e0cd), which knows the file format; Pillow is needed
as well. The result is kept in platform/3ds, so a build does not run this.

Everything is made here from corner points and a free font (DejaVu Sans). No file of the game is opened, and nothing is copied
from it: a medal with a stag beetle on one side and a rhinoceros beetle on the other, and the name in front of it.

The HOME Menu turns the whole model around the upright axis. The medal stands on this axis and so turns on the spot; the name
hangs on a bone that always faces the viewer. One unit is ten pixels of the top screen at depth 0; y = 1 is the middle.
"""
import math
import pathlib
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, sys.argv[1])
from cgfx import swizzler  # noqa: E402
from cgfx.animation import AnimationGroupMember, AnimationGroupMemberType, GraphicsAnimationGroup  # noqa: E402
from cgfx.cenv import CENV, CENVLight, CENVLightSet  # noqa: E402
from cgfx.cflt import CFLT  # noqa: E402
from cgfx.cgfx import CGFX  # noqa: E402
from cgfx.cmdl import CMDLWithSkeleton  # noqa: E402
from cgfx.luts import LUTS, LutTable  # noqa: E402
from cgfx.mtob import (MTOB, ConstantColorSource, FragmentLightingFlags, LightingLookupTable, MTOBFlag, TexInfo)  # noqa: E402
from cgfx.primitives import (DataType, IndexStream, Primitive, PrimitiveSet, VertexAttributeUsage, VertexStream)  # noqa: E402
from cgfx.shared import ColorFloat, StringTable, Vector3  # noqa: E402
from cgfx.sobj import BillboardMode, Bone, BoneFlag, SOBJMesh, SOBJShape, SOBJSkeleton  # noqa: E402
from cgfx.txob import ReferenceTexture, TextureFormat  # noqa: E402

OUT = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else pathlib.Path(__file__).parent.parent / 'platform/3ds/banner.cgfx'
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
UNSIGNED_SHORT = 0x1403
LARGEST = 0x80000
EYE = (0, 1, 44.786)  # where the HOME Menu looks from

GOLD, GOLD_DARK, GOLD_LIGHT = (0.98, 0.69, 0.16), (0.62, 0.33, 0.05), (1.0, 0.86, 0.36)
SILVER, VIOLET, VIOLET_DARK = (0.86, 0.89, 1.0), (0.40, 0.20, 0.74), (0.20, 0.09, 0.44)
YELLOW, RED, RED_DARK = (1.0, 0.80, 0.16), (0.78, 0.13, 0.10), (0.42, 0.05, 0.05)
GREEN, GREEN_DARK = (0.03, 0.25, 0.12), (0.01, 0.12, 0.05)


# ---- shapes -----------------------------------------------------------------------------------------------------------------

def area(p):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(p, p[1:] + p[:1])) / 2


def wound(p, left=True):
    """The points in the order in which the inside lies to the left (or to the right, for a hole)."""
    return list(p) if (area(p) > 0) == left else list(p)[::-1]


def moved(p, d):
    """Every edge moved to the right of its direction by d: outwards for an outline, into the hole for a hole."""
    out = []
    for a, b, c in zip(p[-1:] + p[:-1], p, p[1:] + p[:1]):
        n = []
        for s, e in ((a, b), (b, c)):
            length = math.hypot(e[0] - s[0], e[1] - s[1])
            n.append(((e[1] - s[1]) / length, (s[0] - e[0]) / length))
        k = d / max(0.35, 1 + n[0][0] * n[1][0] + n[0][1] * n[1][1])
        out.append((b[0] + (n[0][0] + n[1][0]) * k, b[1] + (n[0][1] + n[1][1]) * k))
    return out


def hull(points):
    points = sorted(set(points))

    def half(ps):
        h = []
        for p in ps:
            while len(h) > 1 and (h[-1][0] - h[-2][0]) * (p[1] - h[-2][1]) - (h[-1][1] - h[-2][1]) * (p[0] - h[-2][0]) <= 0:
                h.pop()
            h.append(p)
        return h[:-1]
    return half(points) + half(points[::-1])


def cross(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def triangles(outline, holes=()):
    """Cuts a shape with holes into triangles; gives the points and three numbers per triangle."""
    ring = list(outline)
    for hole in sorted(holes, key=lambda h: -max(x for x, _ in h)):  # joins each hole to the outline by a double edge
        i = max(range(len(hole)), key=lambda k: hole[k][0])
        m = hole[i]
        free = [k for k in range(len(ring)) if not any(
            crosses(m, ring[k], ring[j], ring[(j + 1) % len(ring)]) for j in range(len(ring)))]
        k = min(free, key=lambda k: math.dist(ring[k], m))
        ring = ring[:k + 1] + hole[i:] + hole[:i + 1] + ring[k:]
    left, out = list(range(len(ring))), []
    while len(left) > 3:
        for n in range(len(left)):
            a, b, c = left[n - 1], left[n], left[(n + 1) % len(left)]
            if cross(ring[a], ring[b], ring[c]) <= 1e-9:
                continue
            if any(inside(ring[j], ring[a], ring[b], ring[c]) for j in left if ring[j] not in (ring[a], ring[b], ring[c])):
                continue
            out.append((a, b, c))
            left.pop(n)
            break
        else:
            raise ValueError('a shape cannot be cut into triangles')
    out.append(tuple(left))
    assert abs(sum(cross(ring[a], ring[b], ring[c]) for a, b, c in out) / 2 - area(outline)
               - sum(area(h) for h in holes)) < 1e-6 * (1 + abs(area(outline)))
    return ring, out


def crosses(a, b, c, d):
    if a in (c, d) or b in (c, d):
        return False
    return cross(a, b, c) * cross(a, b, d) <= 0 and cross(c, d, a) * cross(c, d, b) <= 0


def inside(p, a, b, c):
    return cross(a, b, p) >= -1e-9 and cross(b, c, p) >= -1e-9 and cross(c, a, p) >= -1e-9


class Mesh:
    """Triangles with one normal each; points that are the same in everything are kept once."""

    def __init__(self):
        self.points, self.index = {}, []

    def add(self, *corners):  # each: (x, y, z), colour, (u, v)
        p, q, r = (c[0] for c in corners)
        u, v = [q[i] - p[i] for i in range(3)], [r[i] - p[i] for i in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        length = math.hypot(*n)
        if length < 1e-7:
            return
        n = tuple(round(x / length, 4) for x in n)
        for place, colour, uv in corners:
            key = (tuple(round(x, 4) for x in place), n, tuple(round(x, 4) for x in colour), uv)
            self.index.append(self.points.setdefault(key, len(self.points)))

    def face(self, outline, holes, z, colour, place=lambda x, y, z: (x, y, z), uv=lambda x, y: (0, 0)):
        ring, cut = triangles(outline, holes)
        for t in cut:
            self.add(*((place(*ring[i], z), colour(*ring[i]), uv(*ring[i])) for i in t))

    def band(self, low, z0, high, z1, colour0, colour1, place=lambda x, y, z: (x, y, z)):
        """The ring between two outlines with equally many points."""
        n = len(low)
        for i in range(n):
            j = (i + 1) % n
            a, b = (place(*low[i], z0), colour0, (0, 0)), (place(*low[j], z0), colour0, (0, 0))
            c, d = (place(*high[j], z1), colour1, (0, 0)), (place(*high[i], z1), colour1, (0, 0))
            self.add(a, b, c)
            self.add(a, c, d)

    def solid(self, outline, holes, back, front, bevel, depth, top, edge, side, **more):
        """A raised shape: upright sides, a slanted edge and a flat front."""
        outline, holes = wound(outline), [wound(h, False) for h in holes]
        small, small_holes = moved(outline, -bevel), [moved(h, -bevel) for h in holes]
        for a, b in zip([outline, *holes], [small, *small_holes]):
            self.band(a, back, a, front - depth, side, side, **more)
            self.band(a, front - depth, b, front, edge, edge, **more)
        self.face(small, small_holes, front, top if callable(top) else lambda x, y: top, **more)


def mix(a, b, t):
    t = min(1, max(0, t))
    return tuple(x + (y - x) * t for x, y in zip(a, b))


# ---- the medal ----------------------------------------------------------------------------------------------------------------

def hexagon(r):
    return [(r * math.cos(math.radians(60 * i)), r * math.sin(math.radians(60 * i))) for i in range(6)]


def both(half):
    return [half, [(-x, y) for x, y in half]]


def mirrored(half):
    """A symmetrical shape from its right side, from the bottom to the top."""
    return half + [(-x, y) for x, y in half[::-1] if x > 0]


WING = [(0.35, -11.6), (2.7, -10.6), (4.8, -7.4), (5.4, -3.4), (4.8, 0.1), (3.4, 1.3), (0.35, 1.3)]
LEGS = [[(4.6, 3.2), (8.4, 5.4), (10.2, 9.0), (8.8, 9.3), (7.3, 6.9), (4.0, 5.0)],
        [(5.2, -0.6), (9.4, -0.8), (11.9, -3.7), (10.6, -4.5), (8.8, -2.5), (5.2, -2.5)],
        [(5.0, -5.4), (8.4, -7.4), (9.2, -11.3), (7.8, -11.6), (6.8, -8.7), (4.2, -7.2)]]
STAG = [*both(WING), *(s for leg in LEGS for s in both(leg)),
        mirrored([(4.6, 1.9), (5.4, 3.4), (4.4, 5.3)]),
        mirrored([(3.3, 5.8), (3.8, 7.3), (2.7, 8.5)]),
        *both([(0.7, 8.9), (3.3, 8.7), (6.3, 10.4), (7.2, 13.0), (6.0, 15.7), (2.9, 17.2), (1.6, 16.4), (3.9, 14.9), (4.5, 13.5),
               (2.2, 13.3), (2.1, 12.1), (4.2, 11.7), (3.2, 10.5), (1.0, 10.2)])]
RHINO = [*both(WING), *(s for leg in LEGS for s in both(leg)),
         mirrored([(4.8, 1.9), (5.4, 3.9), (3.8, 6.3)]),
         mirrored([(2.6, 6.8), (2.9, 8.1), (1.25, 9.5), (1.15, 12.0), (3.2, 13.4), (5.2, 13.3), (6.0, 15.3), (4.7, 16.2),
                   (2.4, 15.7), (0.0, 14.2)])]


def medal(mesh, radius, middle):
    """Thick, six-sided, with a rim; both sides have a sunk field with a raised beetle."""
    half, field = 0.095 * radius, 0.045 * radius
    rings = [(1.0, half * 0.45), (0.94, half), (0.80, half), (0.76, field)]  # how far out, how far forward
    for side, colours, beetle in ((1, (VIOLET, VIOLET_DARK, SILVER), STAG), (-1, (RED, RED_DARK, YELLOW), RHINO)):
        def place(x, y, z, side=side):
            return x * side, y + middle, z * side
        for (r0, z0), (r1, z1), a, b in zip(rings, rings[1:], (GOLD, GOLD_LIGHT, GOLD_DARK), (GOLD_LIGHT, GOLD, GOLD_DARK)):
            mesh.band(hexagon(radius * r0), z0, hexagon(radius * r1), z1, a, b, place=place)
        base = hexagon(radius * 0.76)
        for i in range(6):  # lighter in the middle
            mesh.add((place(0, 0, field), colours[0], (0, 0)), (place(*base[i], field), colours[1], (0, 0)),
                     (place(*base[(i + 1) % 6], field), colours[1], (0, 0)))
        s = radius * 0.0445
        for part in beetle:
            shape = [(x * s, (y - 2.7) * s) for x, y in part]
            mesh.solid(shape, [], field, field + 0.085 * radius, 0.35 * s, 0.03 * radius, colours[2], colours[2],
                       mix(colours[2], colours[1], 0.6), place=place)
    outer = hexagon(radius)
    mesh.band(outer, -rings[0][1], outer, rings[0][1], GOLD, GOLD, place=lambda x, y, z: (x, y + middle, z))


def small_medals(mesh, count, radius, distance, middle):
    """Small six-sided plates that circle around the medal, in the colours of both sides."""
    for i in range(count):
        turn = 2 * math.pi * (i + 0.5) / count
        light, dark = ((VIOLET, VIOLET_DARK), (RED, RED_DARK))[i % 2]
        for side in (1, -1):
            def place(x, y, z, side=side, turn=turn):
                x, z = x * side, z * side + distance
                return x * math.cos(turn) + z * math.sin(turn), y + middle, z * math.cos(turn) - x * math.sin(turn)
            mesh.band(hexagon(radius), 0, hexagon(radius), radius * 0.12, GOLD_DARK, GOLD, place=place)
            mesh.band(hexagon(radius), radius * 0.12, hexagon(radius * 0.7), radius * 0.26, GOLD, GOLD_LIGHT, place=place)
            mesh.face(hexagon(radius * 0.7), [], radius * 0.26, lambda x, y: mix(dark, light, y / radius + 0.5), place=place)


# ---- the name -----------------------------------------------------------------------------------------------------------------

LETTERS = {  # width, outline, holes; 100 high
    'M': (104, [(0, 0), (27, 0), (27, 52), (52, 14), (77, 52), (77, 0), (104, 0), (104, 100), (78, 100), (52, 61), (26, 100),
                (0, 100)], []),
    'E': (78, [(0, 0), (72, 0), (78, 23), (28, 23), (28, 39), (66, 39), (66, 61), (28, 61), (28, 77), (78, 77), (72, 100),
               (0, 100)], []),
    'D': (92, [(0, 0), (64, 0), (92, 28), (92, 72), (64, 100), (0, 100)],
          [[(28, 24), (53, 24), (64, 36), (64, 64), (53, 76), (28, 76)]]),
    'A': (102, [(0, 0), (30, 0), (36, 20), (66, 20), (72, 0), (102, 0), (68, 100), (34, 100)],
          [[(43, 41), (59, 41), (52.5, 66), (49.5, 66)]]),
    'B': (90, [(0, 0), (66, 0), (90, 20), (90, 40), (80, 51), (88, 62), (88, 81), (66, 100), (0, 100)],
          [[(28, 22), (55, 22), (62, 28), (62, 35), (55, 41), (28, 41)], [(28, 60), (54, 60), (60, 65), (60, 72), (54, 78), (28, 78)]]),
    'O': (96, [(28, 0), (68, 0), (96, 28), (96, 72), (68, 100), (28, 100), (0, 72), (0, 28)],
          [[(40, 24), (56, 24), (68, 37), (68, 63), (56, 76), (40, 76), (28, 63), (28, 37)]]),
    'T': (88, [(30, 0), (58, 0), (58, 76), (82, 76), (88, 100), (0, 100), (6, 76), (30, 76)], []),
    'S': (86, [(6, 0), (64, 0), (86, 20), (86, 43), (68, 60), (34, 60), (28, 65), (28, 72), (34, 77), (82, 77), (76, 100), (22, 100),
               (0, 80), (0, 57), (18, 40), (52, 40), (58, 35), (58, 28), (52, 23), (0, 23)], []),
}


def name(mesh, text, width, height, bottom, back, front):
    """Thick letters with slanted edges on a dark body; higher towards both ends, leaning to the right."""
    gap, total = 7, sum(LETTERS[c][0] for c in text)
    total += gap * (len(text) - 1)
    k, h = width / total, height / 100

    def place(x, y, z):
        u = x / total * 2 - 1
        return (x - total / 2 + 0.13 * (y - 50)) * k, bottom + y * h * (1 + 0.28 * u * u) - 0.35 * u * u, z

    def behind(x, y, z):
        """As seen from the front as if it were as near as the letters: so the body shows equally far on all sides."""
        x, y, z = place(x, y, z)
        nearer = (EYE[2] - z) / (EYE[2] - front)
        return x * nearer, EYE[1] + (y - EYE[1]) * nearer, z

    x0, thick = 0, front - back
    for c in text:
        w, outline, holes = LETTERS[c]
        outline, holes = [(x + x0, y) for x, y in outline], [[(x + x0, y) for x, y in hole] for hole in holes]
        body = moved(wound(outline if c == 'T' else hull(outline)), 9)
        mesh.band(body, back, body, back + thick * 0.5, GREEN_DARK, GREEN_DARK, place=behind)
        mesh.face(body, [], back + thick * 0.5, lambda x, y: GREEN_DARK, place=behind)
        mesh.solid(outline, holes, back + thick * 0.5, front, 5, thick * 0.18,
                   lambda x, y: mix((1.0, 0.52, 0.06), (1.0, 0.93, 0.42), y / 100), GOLD_LIGHT, GOLD_DARK, place=place)
        x0 += w + gap


def ribbon_picture():
    """The names of both games, 256 x 32."""
    s = 8
    im = Image.new('RGB', (256 * s, 32 * s), tuple(int(c * 255) for c in GREEN))
    words = [('ROKUSHO', (238, 240, 255)), ('&', (150, 205, 165)), ('METABEE', (255, 214, 60))]
    font = ImageFont.truetype(FONT, 21 * s)
    widths = [font.getlength(w) for w, _ in words]
    gap = 7 * s
    x, squeeze = 0, Image.new('RGB', (int(sum(widths) + 2 * gap) + 4 * s, 32 * s), im.getpixel((0, 0)))
    mask = Image.new('L', squeeze.size)
    for (word, _), w in zip(words, widths):
        ImageDraw.Draw(mask).text((2 * s + x, 16 * s), word, fill=255, font=font, anchor='lm')
        x += w + gap
    squeeze.paste((0, 22, 8), mask=mask.filter(ImageFilter.MaxFilter(2 * s + 1)))
    x = 0
    for (word, colour), w in zip(words, widths):
        ImageDraw.Draw(squeeze).text((2 * s + x, 16 * s), word, fill=colour, font=font, anchor='lm')
        x += w + gap
    im.paste(squeeze.resize((244 * s, 32 * s), Image.LANCZOS), (6 * s, 0))
    return im.resize((256, 32), Image.LANCZOS)


def ribbon(mesh, cloth, width, height, middle, back, front):
    """A bar with pointed ends and a golden edge; its front carries the picture."""
    w, h, e = width / 2, height / 2, height * 0.42
    shape = [(-w, -h), (w, -h), (w + e, 0), (w, h), (-w, h), (-w - e, 0)]

    def place(x, y, z):
        return x, y + middle, z
    inner = moved(shape, -0.22)
    mesh.band(shape, back, shape, front - 0.2, GOLD_DARK, GOLD_DARK, place=place)
    mesh.band(shape, front - 0.2, inner, front, GOLD, GOLD_LIGHT, place=place)
    x1, y1 = inner[1][0], inner[2][1] + h - 0.22
    left, right = [inner[0], inner[4], inner[5]], [inner[1], inner[2], inner[3]]
    for tip in (left, right):
        mesh.face(wound(tip), [], front, lambda x, y: GREEN, place=place)
    cloth.face([inner[0], inner[1], inner[3], inner[4]], [], front, lambda x, y: (1, 1, 1), place=place,
               uv=lambda x, y: (round((x / x1 + 1) / 2, 4), 1.0 if y > 0 else 0.0))
    assert y1 > 0


# ---- the file -----------------------------------------------------------------------------------------------------------------

class Aligned(StringTable):
    """Every block of data starts at a multiple of 128 bytes: the HOME Menu can stop when a picture does not."""

    @staticmethod
    def correct(s):
        return s.encode() + b'\0' if isinstance(s, str) else s + b'\0' * (-len(s) % 128)

    def prepare(self, offset):
        self.offset = offset
        self.padding = -(offset + self.total + 8) % 128  # the 8 bytes are the head of the next part
        self.total += self.padding
        return offset + self.total


def material(cgfx, model, title, shine, power, picture=None):
    m = MTOB()
    m.name = title
    model.materials.add(title, m)
    m.flags = MTOBFlag.FragmentLight
    m.material_color.ambient = ColorFloat(0.46, 0.46, 0.46, 1)
    m.material_color.diffuse = ColorFloat(0.58, 0.58, 0.58, 1)
    m.material_color.constant[0] = ColorFloat(*shine, 1)
    shader = m.fragment_shader
    first, second, third = shader.texture_combiners[:3]
    if picture:  # colour of the corners, times the picture
        first.src_rgb = first.src_alpha = 0x030
        first.combine_rgb = first.combine_alpha = 1
        info = TexInfo(ReferenceTexture(picture))
        info.commands[2].head = 0x2206  # smooth, nothing beyond the edges
        m.texture_mappers[0] = info
        m.used_texture_coordinates_count = 1
    else:
        first.src_rgb = first.src_alpha = 0
        first.combine_rgb = first.combine_alpha = 0
    second.src_rgb, second.combine_rgb = 0x0F1, 1  # times the light
    third.src_rgb, third.combine_rgb = 0xFE2, 8  # and the shine on top
    third.constant = ConstantColorSource.Constant0
    shader.fragment_lighting.flags = FragmentLightingFlags.UseDistribution0
    table = shader.fragment_lighting_table.distribution_0_sampler = LightingLookupTable()
    table.sampler.binary_path, table.sampler.table_name = 'LutSet', title
    cgfx.data.lookup_tables['LutSet'].tables.add(title, LutTable.phong(power))


def stream(usage, parts, values):
    v = VertexStream()
    v.usage, v.components_count, v.format_type = usage, parts, DataType.Float
    v.vertex_stream_data = b''.join(struct.pack('<%df' % parts, *x) for x in values)
    return v


def add_mesh(model, title, mesh, bone, uv):
    o = SOBJMesh(model)
    o.name, o.mesh_node_visibility_index = title, 65535
    o.material_index, o.shape_index = model.materials.get_index(title.split('.')[1]), len(model.shapes)
    model.meshes.add(o)
    shape = SOBJShape()
    shape.name = title
    model.shapes.add(shape)
    points = list(mesh.points)
    low, high = ([f(p[0][i] for p in points) for i in range(3)] for f in (min, max))
    shape.oriented_bounding_box.center_pos = Vector3(*((a + b) / 2 for a, b in zip(low, high)))
    shape.oriented_bounding_box.bb_size = Vector3(*(b - a for a, b in zip(low, high)))
    part, faces, numbers = PrimitiveSet(), Primitive(), IndexStream()
    shape.primitive_sets.add(part)
    part.related_bones.add(bone)
    part.primitives.add(faces)
    numbers.data_type = UNSIGNED_SHORT
    numbers.face_data = struct.pack('<%dH' % len(mesh.index), *mesh.index)
    faces.index_streams.add(numbers)
    faces.buffer_objects.add(0)
    shape.vertex_attributes.add(stream(VertexAttributeUsage.Position, 3, [p[0] for p in points]))
    shape.vertex_attributes.add(stream(VertexAttributeUsage.Normal, 3, [p[1] for p in points]))
    shape.vertex_attributes.add(stream(VertexAttributeUsage.Color, 4, [(*p[2], 1) for p in points]))
    if uv:
        shape.vertex_attributes.add(stream(VertexAttributeUsage.TextureCoordinate0, 2, [p[3] for p in points]))


def group(model, title, kind, timing, operations):
    g = GraphicsAnimationGroup()
    g.name, g.member_type, g.evalution_timing = title, kind, timing
    for o in operations:
        g.blend_operations.add(o)
    model.animation_group_descriptions.add(title, g)
    return g


def member(g, path, kind, **more):
    m = AnimationGroupMember()
    m.object_type, m.path = kind, path
    for k, v in more.items():
        setattr(m, k, v)
    g.members.add(path, m)


def build(parts, picture):
    cgfx = CGFX()
    luts = LUTS()
    luts.name = 'LutSet'
    cgfx.data.lookup_tables.add('LutSet', luts)
    model = CMDLWithSkeleton()
    model.name = 'COMMON'  # the name that the HOME Menu looks for
    cgfx.data.models.add('COMMON', model)
    cloth = swizzler.to_txob(picture, TextureFormat.RGB8)
    cloth.name = 'ribbon'
    cgfx.data.textures.add('ribbon', cloth)
    material(cgfx, model, 'metal', (0.60, 0.57, 0.46), 40)
    material(cgfx, model, 'cloth', (0.10, 0.10, 0.10), 12, cloth)

    skeleton = model.skeleton = SOBJSkeleton()
    bones = {}
    for i, title in enumerate(('root', 'turning', 'facing')):
        b = bones[title] = Bone()
        b.name, b.joint_id = title, i
        b.flags = (BoneFlag.IsIdentity | BoneFlag.IsTranslateZero | BoneFlag.IsRotateZero | BoneFlag.IsScaleOne
                   | BoneFlag.IsUniformScale | BoneFlag.IsNeedRendering)
        if i:
            b.flags |= BoneFlag.IsLocalMatrixCalculate | BoneFlag.IsWorldMatrixCalculate
            b.parent, b.parent_id = bones['root'], 0
        skeleton.bones.add(title, b)
    bones['facing'].billboard_mode = BillboardMode.ScreenViewpoint
    skeleton.root_bone, bones['root'].child = bones['root'], bones['turning']
    bones['turning'].next_sibling, bones['facing'].previous_sibling = bones['facing'], bones['turning']

    for title, mesh, bone, uv in parts:
        add_mesh(model, title, mesh, bones[bone].joint_id, uv)

    g = group(model, 'VisibilityAnimation', 3, 0, (0,))
    member(g, 'IsVisible', AnimationGroupMemberType.Model, value_offset=212, value_size=1, field_type=6, value_index=1)
    for i in range(len(model.meshes)):
        member(g, f'Meshes[{i}].IsVisible', AnimationGroupMemberType.Mesh, member=str(i), value_offset=36, value_size=1,
               field_type=7, parent_index=i)
    g = group(model, 'SkeletalAnimation', 1, 1, (8,))
    g.flags = 1
    for title in bones:
        member(g, title, AnimationGroupMemberType.Bone, member=title, parent_name=title)
    g = group(model, 'MaterialAnimation', 2, 1, (3, 7, 5, 2))
    for title in model.materials:
        start, own = f'Materials["{title}"].', {'member': title, 'parent_name': title}
        colours = ('Emission', 'Ambient', 'Diffuse', 'Specular0', 'Specular1', *(f'Constant{i}' for i in range(6)))
        for i, colour in enumerate(colours):
            member(g, f'{start}MaterialColor.{colour}', AnimationGroupMemberType.MaterialColor, value_offset=16 * i, value_size=16,
                   blend_operation_index='MaterialColor', field_type=1, value_index=i, **own)
        if model.materials[title].texture_mappers[0]:
            member(g, f'{start}TextureMappers[0].Texture', AnimationGroupMemberType.TextureMapper, value_offset=8, value_size=4,
                   blend_operation_index='TextureMappers[0]', unknown=1, field_type=3, **own)
            for i, (what, offset, size, unit) in enumerate((('Scale', 16, 8, 2), ('Rotate', 24, 4, 3), ('Translate', 28, 8, 2))):
                member(g, f'{start}TextureCoordinators[0].{what}', AnimationGroupMemberType.TextureCoordinator, value_offset=offset,
                       value_size=size, blend_operation_index='TextureCoordinators[0]', unknown=unit, field_type=5, value_index=i,
                       **own)
        member(g, f'{start}FragmentOperation.BlendOperation.BlendColor', AnimationGroupMemberType.BlendOperation, value_offset=4,
               value_size=16, blend_operation_index='FragmentOperation.BlendOperation', field_type=4, **own)

    scene, lights, name_of_light, light = CENV(), CENVLightSet(), CENVLight(), CFLT()
    scene.name, light.name, name_of_light.name = 'Scene', 'Light', 'Light'
    lights.lights.add(name_of_light)
    scene.light_sets.add(lights)
    cgfx.data.scenes.add('Scene', scene)
    length = math.hypot(0.42, 0.55, 1)
    light.position_or_direction = Vector3(0.42 / length, -0.55 / length, -1 / length)  # from the upper left
    cgfx.data.lights.add('Light', light)
    return cgfx


def write(cgfx):
    strings, data = Aligned(), Aligned()
    end = strings.prepare(cgfx.prepare(0, strings, data))
    cgfx.data.section_size, cgfx.header.nr_blocks = end - cgfx.data.offset, 2
    cgfx.header.file_size = data.prepare(end + 8)
    out = cgfx.write(strings, data) + strings.write()
    assert len(out) == end and (end + 8) % 128 == 0
    out += b'IMAG' + struct.pack('<I', data.size() + 8) + data.write()
    assert len(out) == cgfx.header.file_size <= LARGEST
    return out


def main():
    turning, facing, cloth = Mesh(), Mesh(), Mesh()
    medal(turning, 7.0, 3.3)
    small_medals(turning, 6, 1.15, 12.6, 3.0)
    name(facing, 'MEDABOTS', 23.6, 3.6, -4.4, 7.0, 9.4)
    ribbon(facing, cloth, 17.0, 1.9, -6.1, 7.6, 9.0)
    parts = [('medal.metal', turning, 'turning', False), ('name.metal', facing, 'facing', False),
             ('ribbon.cloth', cloth, 'facing', True)]
    data = write(build(parts, ribbon_picture()))
    OUT.write_bytes(data)
    print(len(data), 'bytes;', *(f'{t}: {len(m.points)} points, {len(m.index) // 3} triangles;' for t, m, _, _ in parts))


if __name__ == '__main__':
    main()
