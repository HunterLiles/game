"""Regenerate the modular meshes with blender -b -noaudio -P tools/assets.py."""

from math import atan2, cos, sin, tau
from pathlib import Path
from random import Random

import bmesh
import bpy
from mathutils import Vector

OUT = Path(__file__).resolve().parents[1] / "assets/models"
rng = Random(728)
skin = "c17a50"
hair = "432735"
cloth = "dfcfad"


def clear():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete()


def save(name):
    bpy.ops.export_scene.gltf(
        filepath=str(OUT / f"{name}.glb"),
        export_format="GLB",
        export_vertex_color="ACTIVE",
        export_materials="NONE",
        export_animations=False,
        export_yup=True,
    )
    clear()


class Part:
    """Create one rigid mesh, in game coordinates with Y up and -Z forward."""

    def __init__(self):
        self.vertices = []
        self.faces = []
        self.colors = []

    def vertex(self, p):
        x, y, z = p
        self.vertices.append((x, -z, y))
        return len(self.vertices) - 1

    def face(self, indices, color):
        self.faces.append(indices)
        self.colors.append(bytes.fromhex(color))

    def tube(self, a, b, radius, end, color, sides=8):
        axis = (Vector(b) - Vector(a)).normalized()
        u = axis.orthogonal().normalized()
        v = axis.cross(u)
        rings = []
        for point, size in [(a, radius), (b, end)]:
            ring = []
            for i in range(sides):
                angle = tau * i / sides
                ring.append(self.vertex(Vector(point) + size * (cos(angle) * u + sin(angle) * v)))
            rings.append(ring)
        first, last = rings
        self.face(first[::-1], color)
        self.face(last, color)
        for i in range(sides):
            self.face([first[i-1], first[i], last[i], last[i-1]], color)

    def gem(self, center, scale, color, detail=2, deform=None):
        mesh = bmesh.new()
        bmesh.ops.create_icosphere(mesh, subdivisions=detail, radius=1)
        mesh.verts.index_update()
        start = len(self.vertices)
        for vertex in mesh.verts:
            p = deform(vertex.co.copy()) if deform else vertex.co
            self.vertex([a + b * c for a, b, c in zip(center, scale, p)])
        for face in mesh.faces:
            self.face([start + v.index for v in face.verts], color)
        mesh.free()

    def build(self, slot=0, ground=None):
        mesh = bpy.data.meshes.new(f"part_{slot:02}")
        mesh.from_pydata(self.vertices, [], self.faces)
        mesh.update()
        colors = mesh.color_attributes.new("Color", "FLOAT_COLOR", "CORNER")
        for face, rgb in zip(mesh.polygons, self.colors):
            for index in face.loop_indices:
                colors.data[index].color = (*(channel / 255 for channel in rgb), 1)
        # One UV tag per mesh identifies the attachment even if export order changes.
        uv = mesh.uv_layers.new()
        for loop in mesh.loops:
            x, depth, _ = self.vertices[loop.vertex_index]
            uv.data[loop.index].uv = (slot, ground(x, depth) if ground else 0)
        obj = bpy.data.objects.new(mesh.name, mesh)
        bpy.context.collection.objects.link(obj)


def character():
    # Local pivots match the pose hierarchy in player.c.
    torso = Part()
    torso.tube((0, 0, 0), (0, .39, 0), .137, .188, skin, 10)
    torso.gem((0, .366, 0), (.232, .123, .155), skin)
    torso.tube((0, .38, 0), (0, .55, 0), .091, .082, skin)
    torso.build(0)
    head = Part()
    head.gem((0, .159, 0), (.192, .23, .188), skin)
    head.gem((0, .262, .025), (.21, .18, .211), hair)
    head.gem((0, .188, .127), (.189, .17, .108), hair)
    for i in range(7):
        x = (i - 3) * .049
        head.gem((x, .282 + .024 * sin(i * 3), -.146 + x*x*3), (.074, .10, .071), hair, 1)
    for side in (-1, 1):
        head.gem((side * .071, .145, -.172), (.02, .039, .017), "261d2a")
        head.gem((side * .18, .13, 0), (.044, .063, .042), skin, 1)
    head.gem((0, .095, -.18), (.029, .035, .039), "ad6044", 1)
    head.vertices = [(x*.61, y*.61, z*.61) for x, y, z in head.vertices]
    head.build(1)
    hips = Part()
    hips.gem((0, -.02, 0), (.193, .133, .154), cloth)
    hips.tube((0, .025, 0), (0, .072, 0), .17, .161, "937969", 10)
    hips.build(2)
    # Left and right share the same limb geometry.
    for slot, length, width in [(3, .24, .076), (4, .225, .064),
                                (5, .333, .093), (6, .347, .077)]:
        limb = Part()
        limb.gem((0, 0, 0), (width, width, width), skin)
        limb.tube((0, 0, 0), (0, -length, 0), width, width * .73, skin)
        if slot == 4:
            limb.gem((0, -length, 0), (.064, .078, .065), skin)
        if slot == 5:
            limb.tube((0, 0, 0), (0, -.14, 0), .106, .099, cloth)
            limb.tube((0, -.14, 0), (0, -.153, 0), .1, .1, "af987f")
        if slot == 6:
            limb.gem((0, -length, -.04), (.077, .059, .139), skin)
        limb.build(slot)
    save("body")

    staff = Part()
    staff.tube((0, -.8, 0), (0, .8, 0), .017, .025, "8a4c30")
    for y in (-.79, -.07, .06, .765):
        staff.tube((0, y, 0), (0, y+.043, 0), .031, .032, "faaf47")
    staff.gem((0, .91, 0), (.083, .152, .083), "ffd58b", 1)
    staff.build()
    save("staff")


def wizard(simple):
    """A clothed mesh set on the same pivots as the unequipped body."""
    linen = "e8b97f"
    ivory = "ffe8bc"
    gold = "e2a54e"
    leather = "65402d"
    shadow = "312336"
    mantle = "473346"

    def section(y, width, depth, z=0, x=0, droop=0, point=0, opening=0):
        ring = []
        for i in range(12):
            u, v = sin(tau*i/12), -cos(tau*i/12)
            h = y - droop*u*u - point*abs(v)**8
            if opening and i in (1, 11):
                ring.append((x + (opening if i == 1 else -opening), h, z-depth*.99))
            else:
                ring.append((x+width*u, h, z+depth*v))
        return ring

    def shape(part, base, *layers, inset=None):
        lower = [part.vertex(p) for p in base]
        part.face(lower, layers[0][0])
        for color, ring in layers:
            upper = [part.vertex(p) for p in ring]
            for i in range(len(ring)):
                shade = inset if inset and i in (0, 1) else color
                part.face([lower[i-1], upper[i-1], upper[i], lower[i]], shade)
            lower = upper
        part.face(lower[::-1], layers[-1][0])

    # Taper the doublet into the belt. A short pointed mantle covers the
    # shoulder pivots through the staff swing.
    chest = Part()
    if simple:
        shape(chest, section(-.045, .155, .144),
              (cloth, section(.19, .158, .137)),
              (cloth, section(.37, .222, .161)),
              (cloth, section(.447, .139, .126)))
        shape(chest, section(.407, .161, .147, point=.059),
              ("b9a284", section(.478, .122, .118)))
    else:
        shape(chest, section(-.045, .155, .148, opening=.018),
              (linen, section(.19, .158, .139, opening=.037)),
              (ivory, section(.36, .222, .151, opening=.066)),
              (linen, section(.438, .159, .124, opening=.077)), inset=leather)
        shape(chest, section(.292, .224, .169, point=.101),
              (gold, section(.318, .267, .178, point=.102)),
              (mantle, section(.426, .289, .202, point=.068)),
              (shadow, section(.476, .14, .133, point=.02)))
        shape(chest, section(.422, .138, .139),
              (leather, section(.493, .141, .137)),
              (gold, section(.504, .14, .136)))
    chest.build(0)

    head = Part()
    shape(head, section(-.044, .089, .089),
          (shadow, section(.089, .113, .108)),
          (shadow, section(.169, .099, .098)))
    shape(head, section(-.158, .005, .007, z=-.214),
          ("f1c99a", section(-.066, .073, .052, z=-.161)),
          ("fff4d8", section(.036, .097, .057, z=-.111)),
          (ivory, section(.05, .094, .03, z=-.093)))
    # A swept silver hairline follows the small head under the removable hat.
    shape(head, section(.094, .127, .137, z=-.012, point=.024),
          ("dcc79f", section(.165, .122, .125, z=.006)),
          ("fff0ce", section(.213, .066, .074, z=.027)),
          (ivory, section(.222, .019, .023, z=.041)))
    head.gem((0, .084, .067), (.115, .126, .066), "d7c19d")
    for side in (-1, 1):
        head.gem((side*.102, .089, -.011), (.024, .073, .059), ivory, 1)
    head.build(1)

    if simple:
        ivory = linen = "d3bf9e"
    sleeve = Part()
    sleeve.gem((0, 0, 0), (.085, .074, .083), linen)
    shape(sleeve, section(-.257, .079, .081),
          (linen, section(-.12, .082, .083)),
          (ivory, section(0, .094, .094)))
    sleeve.build(3)

    cuff = Part()
    cuff.gem((0, 0, 0), (.081, .081, .082), linen)
    if simple:
        shape(cuff, section(-.187, .086, .092),
              (linen, section(-.12, .084, .088)),
              (linen, section(0, .079, .081)))
    else:
        shape(cuff, section(-.192, .097, .106),
              (leather, section(-.181, .107, .111)),
              (gold, section(-.157, .108, .112)),
              (ivory, section(-.12, .101, .103)),
              (linen, section(0, .079, .081)))
    cuff.gem((0, -.218, 0), (.052, .076, .059), "c77c4f")
    cuff.build(4)

    # The skirt covers the upper legs, with a contrasting folded front panel.
    skirt = Part()
    if simple:
        shape(skirt, section(-.588, .37, .31),
              (cloth, section(-.299, .264, .233)),
              (cloth, section(.046, .157, .149)))
        shape(skirt, section(.003, .178, .166),
              ("987455", section(.044, .175, .161)))
    else:
        shape(skirt, section(-.588, .383, .316, opening=.068),
              (leather, section(-.571, .378, .311, opening=.067)),
              (gold, section(-.542, .365, .302, opening=.063)),
              (ivory, section(-.309, .27, .235, opening=.047)),
              (linen, section(.042, .156, .147, opening=.019)), inset=mantle)
        shape(skirt, section(-.012, .179, .167),
              (leather, section(.055, .173, .159)),
              (gold, section(.066, .171, .158)))
        skirt.gem((0, .019, -.168), (.046, .039, .015), gold, 1)
    skirt.build(7)

    boot = Part()
    shape(boot, section(-.056, .066, .122, z=-.04),
          (leather, section(-.022, .067, .122, z=-.04)),
          (shadow, section(.049, .06, .072)),
          (shadow, section(.152, .052, .058)))
    boot.build(9)
    save("base" if simple else "wizard")
    if simple:
        return

    hat = Part()
    shape(hat, section(.129, .128, .124),
          (leather, section(.14, .383, .339, droop=.109, point=.017)),
          (gold, section(.158, .384, .338, droop=.109, point=.017)),
          (ivory, section(.205, .255, .23, droop=.037)),
          ("fff3cd", section(.234, .144, .137)),
          (leather, section(.286, .123, .121, z=.009)),
          (gold, section(.302, .118, .115, z=.014)))
    # A separate crown bends about the fixed upper edge of the hat band.
    tip = Part()
    shape(tip, section(.302, .118, .115, z=.014),
          (linen, section(.44, .074, .082, z=.043, x=-.009)),
          (ivory, section(.564, .036, .046, z=.104, x=-.035)),
          (ivory, section(.611, .003, .004, z=.192, x=-.061)))
    # Lift the leading edge toward the elevated camera, keeping the sides low.
    hat.vertices = [
        (x, y, z + .038 + (.28 * max(0, y) if z < .234 else 0))
        for x, y, z in hat.vertices
    ]
    hat.build(8)
    tip.vertices = [(x, y, z + .038) for x, y, z in tip.vertices]
    tip.build(10)
    save("hat")


def rocks():
    for slot in range(12):
        def fracture(p):
            p *= rng.uniform(.78, 1.13)
            p.x += .17 * p.y
            p.y = max(-.12, min(1, .36 + .77 * p.y + .18 * p.x))
            if slot % 3 == 0 and p.z > .15:
                p.x *= .6
            return p
        stone = Part()
        stone.gem((0, 0, 0), (1, 1, rng.uniform(.61, .99)),
                  rng.choice(["858694", "7d8292", "898390", "717a89"]), 2, fracture)
        stone.build(slot)
    save("rock")


def trees():
    for slot in range(3):
        tree = Part()
        trunk = "695050" if slot == 2 else "684239"
        lean = [.28, -.15, .49][slot]
        height = [5.6, 6.6, 4.8][slot]
        tree.tube((0, -.13, 0), (lean, height, 0), .29, .06, trunk)
        for i in range(6):
            tree.tube((0, .34, 0), (.53*cos(i), 0, .53*sin(i)), .16, .045, trunk)
        for i in range(17 if slot == 2 else 62):
            t = i / (17 if slot == 2 else 62)
            h = 2.24 + (height - 2.35) * t
            direction = Vector((cos(i*2.4), 0, sin(i*2.4)))
            start = Vector((lean*h/height, h, 0))
            span = (1.5 - t) * rng.uniform(.74, 1.22)
            tip = start + direction * span
            if slot == 2:
                elbow = start.lerp(tip, .63) + Vector((0, .26, 0))
                tip.y += rng.uniform(.38, 1.1)
                tree.tube(start, elbow, .081, .047, trunk, 5)
                tree.tube(elbow, tip, .051, .009, trunk, 5)
                tree.tube(elbow, elbow + Vector((.23, .44, -.16)), .036, .007, trunk, 4)
            else:
                tip.y -= rng.uniform(.12, .54)
                tree.tube(start, tip, .048, .01, trunk, 5)
                palette = ["154946", "246155", "317568", "509066"] if slot == 0 else [
                    "1c3844", "264d53", "306365", "407979"]
                for j in range(3):
                    center = start.lerp(tip, (j+1)/3)
                    scale = (.43 - .22*t) * rng.uniform(.72, 1.13)
                    shade = palette[min(3, int(2.8*t + rng.random()*1.3))]
                    tree.gem(center, (scale, scale*(.66 + .36*slot), scale), shade, 1)
                    side = Vector((-direction.z, 0, direction.x))
                    for sign in (-1, 1):
                        leaf = center + scale*(side*sign + .55*direction)
                        leaf.y -= .28*scale
                        tree.tube(center, leaf, scale*.48, .01, shade, 4)
        tree.build(slot)
    save("trees")


flower_parts = []

def flowers():
    # Fold each leaf or petal along its midrib, with a darker underside.
    def blade(origin, angle, length, width, rise, color, shade):
        x, y, z = origin

        def point(r, w, h):
            return plant.vertex((x + r*cos(angle) - w*sin(angle), y + h,
                                 z + r*sin(angle) + w*cos(angle)))

        base = point(0, 0, 0)
        left = point(length*.6, -width, rise*.7)
        right = point(length*.6, width, rise*.7)
        tip = point(length, 0, rise)
        plant.face([base, right, tip], color)
        plant.face([base, tip, left], shade)
        plant.face([base, left, tip, right], shade)

    for slot, (count, petals, shadow, heart) in enumerate([
        (8, "fff9e5", "ffcca2", "ffa30a"),
        (5, "ff342f", "ce0b34", "421c3e"),
        (6, "ffd219", "ff8312", "ff5304"),
        (0, "bf85ff", "7655ff", None),
    ]):
        plant = Part()
        plant.tube((0, 0, 0), (.09, .93, 0), .026, .016, "669539", 4)
        for i in range(3):
            h = .32 + i*.13
            blade((h*.1, h, 0), i*2.4, .30, .09, .18, "9bbc41", "43903e")
        if count:
            for i in range(count):
                blade((.09, .9, 0), tau*i/count, .36, .81/count,
                      .07 if count == 8 else .17, petals, shadow)
            plant.gem((.09, .96, 0), (.12, .09, .12), heart, 1)
        else:
            for i in range(5):
                r = .18 - .022*i
                plant.gem((.07+i*.01, .71+.10*i, 0), (r, .125, r),
                          petals if i % 2 == 0 else shadow, 1)
        flower_parts.append(plant)
        plant.build(slot)
    save("flowers")


def cave():
    stone = Part()
    random = Random(331)
    # Sections run from the left jamb over the arch to the right jamb.
    mouth = [(-1.31, -.12), (-1.21, .79), (-1.28, 1.51), (-.84, 2.24),
             (-.31, 2.62), (.55, 2.51), (1.08, 2.01), (1.14, 1.32),
             (1.37, .54), (1.40, -.12)]
    ridge = [(-3.45, -.12), (-2.97, 1.27), (-2.52, 2.64), (-1.6, 3.16),
             (-1.13, 3.91), (.39, 3.71), (1.63, 3.23), (2.35, 2.69),
             (2.92, 1.38), (3.26, -.12)]

    def section(profile, width, height, depth, jitter, offset=0):
        return [stone.vertex((x*width + offset, y*height,
                              depth + random.uniform(-jitter, jitter)))
                for x, y in profile]

    def join(a, b, colors):
        for i in range(len(a) - 1):
            quad = [a[i], a[i+1], b[i+1], b[i]]
            if random.random() < .5:
                quad = quad[1:] + quad[:1]
            stone.face(quad[:3], random.choice(colors))
            stone.face([quad[0], quad[2], quad[3]], random.choice(colors))

    deep = section(mouth, .76, .83, -2.65, .06, -.33)
    throat = section(mouth, .94, .98, -1.28, .18, -.19)
    lip = section(mouth, 1, 1, .04, .16)
    bevel = section(mouth, 1.32, 1.17, .22, .29)
    crown = section(ridge, 1, 1, -1.24, .39)
    back = section(ridge, .9, .78, -2.97, .38)
    heel = section(ridge, .66, .12, -4.15, .19)
    slate = ["51545d", "696b72", "82817e", "636571", "777880"]
    stone.face(deep[::-1], "05060a")
    join(deep, throat, ["090a12", "10111a"])
    join(throat, lip, ["22232f", "33343f", "151721"])
    join(lip, bevel, slate)
    join(bevel, crown, slate)
    join(crown, back, slate)
    join(back, heel, slate)
    stone.face(heel, "40424c")

    # Recessed passage fades to black behind a broken stone sill.
    rows = []
    for depth, width, y in [(-2.8, 1.6, .025), (-1.3, 1.6, .06),
                            (.07, 1.52, .09), (.96, 1.43, .012)]:
        rows.append([stone.vertex((x*width, y, depth + random.uniform(-.22, .22)))
                     for x in (-1, -.63, -.21, .26, .68, 1)])
    for i, shade in enumerate(["090a10", "242631", "4f505b"]):
        join(rows[i+1], rows[i], [shade])

    def outcrop(x, z, radius, height, tint):
        def fracture(p):
            p.x += .18*p.y
            p.y = min(.81, p.y)
            return p * random.uniform(.88, 1.13)
        stone.gem((x, height*.25, z), (radius, height, radius*.91),
                  tint, 2 if radius > .65 else 1, fracture)

    for x, z, radius, height in [(-2.36, -.21, 1.13, 2.12), (2.21, -.44, 1, 2.51),
                                 (-3.04, -.87, .88, 1.43), (3.13, -.94, .97, 1.22),
                                 (-2.2, .56, .67, .98), (1.97, .49, .72, .87),
                                 (2.85, .27, .69, .56)]:
        outcrop(x, z, radius, height, random.choice(slate))
    for side in (-1, 1):
        for _ in range(14):
            radius = random.uniform(.09, .39)
            outcrop(side*random.uniform(1.36, 3.6), random.uniform(.38, 1.44),
                    radius, radius*random.uniform(.55, 1.48), random.choice(slate))

    for x, z, r in [(-1.12, .94, .43), (-.42, .82, .52), (.51, 1.03, .55),
                    (1.18, .87, .31), (-.92, 1.4, .22), (.01, 1.32, .29)]:
        stone.gem((x, .033, z), (r, .066, r*.56), random.choice(slate), 1)

    # Keep headroom for the pointed hat while tapering the outer rock mass.
    def compact(vertex):
        x, depth, y = vertex
        width = .62 if abs(x) < 1.45 else .49 + .19 / abs(x)
        height = .84 * min(y, 2.5) + .39 * max(y - 2.5, 0)
        return x * width, depth * .61, height

    stone.vertices = [compact(v) for v in stone.vertices]
    stone.build()
    save("cave")


def skeleton():
    """Same rigid attachment slots, reach and joints as the clothed player."""
    ivory, shade, void = "e4d6ae", "b39e7b", "231922"
    chest = Part()
    chest.tube((0, -.02, .035), (0, .52, .02), .039, .029, shade, 6)
    chest.tube((0, .19, -.089), (0, .376, -.076), .019, .033, ivory, 5)
    for i in range(5):
        y = .135+i*.051
        breadth = .157 - .004*(i-2)**2
        for side in (-1, 1):
            points = [(0, y+.05, .035), (side*breadth*.8, y+.035, .074),
                      (side*breadth, y, -.015), (side*breadth*.68, y-.012, -.092)]
            if i >= 2:
                points.append((0, y+.026, -.087))
            for a, b in zip(points, points[1:]):
                chest.tube(a, b, .013, .012, ivory, 5)
    for side in (-1, 1):
        chest.tube((0, .365, -.07), (side*.185, .37, 0), .019, .034, ivory, 5)
    chest.build(0)
    skull = Part()
    skull.gem((0, .105, 0), (.136, .139, .137), ivory)
    skull.gem((0, .034, -.065), (.099, .095, .083), ivory)
    skull.tube((0, -.067, -.072), (0, -.021, -.072), .058, .079, shade, 7)
    for side in (-1, 1):
        skull.gem((side*.057, .094, -.128), (.049, .052, .031), void)
    skull.gem((0, .032, -.149), (.018, .027, .012), void, 1)
    for j in range(-2,3):
        skull.tube((j*.019, -.036, -.139), (j*.019, -.007, -.139),
                   .008, .01, ivory, 4)
    skull.build(1)
    hips = Part()
    for side in (-1, 1):
        hips.gem((side*.082, .031, 0), (.078, .064, .062), ivory, 1)
        hips.tube((side*.12, .023, 0), (side*.053, -.056, -.024), .035, .018, ivory)
        hips.tube((0, .032, .028), (side*.053, -.056, -.024), .043, .018, shade)
    hips.build(2)
    for slot, length in [(3, .24), (4, .225), (5, .333), (6, .347)]:
        part = Part()
        width = .036 if slot < 5 else .046
        for offset in ([-.015,.015] if slot in (4,6) else [0]):
            mid = (offset, -length*.53, 0)
            r = .012 if offset else width*.46
            part.tube((0, 0, 0), mid, width*.85, r, ivory, 5)
            part.tube(mid, (0, -length, 0), r, width*.8, ivory, 5)
        part.gem((0, 0, 0), (width,)*3, shade, 1)
        if slot in (4,6):
            foot = slot == 6
            part.gem((0, -length-.018, -.024), (.046, .035, .051), ivory, 1)
            for j in range(-2,3):
                tip = (j*.017, -length-(.034 if foot else .093), -.124 if foot else -.042)
                part.tube((j*.012, -length, -.025), tip, .013, .007, ivory, 4)
        part.build(slot)
    save("skeleton")


def barrel(mesh, x, z):
    for i in range(10):
        a = tau*i/10
        b = tau*(i+.97)/10
        ring = [(0,.30), (.46,.361), (.9,.30)]
        pairs = [[mesh.vertex((x+r*cos(t), h, z+r*sin(t))) for t in (a,b)]
                 for h,r in ring]
        for lo, hi in zip(pairs,pairs[1:]):
            mesh.face([lo[0],hi[0],hi[1],lo[1]], ["845237","704127","996240"][i%3])
    mesh.tube((x,.84,z),(x,.88,z),.30,.29,"75432a",10)
    for y in (.13, .69):
        mesh.tube((x,y,z),(x,y+.08,z),.342,.342,"454743",10)


def torch(mesh, x, z):
    # Bracket and wooden shaft project out of the rock.
    mesh.tube((x+.62,.94,z),(x,.94,z),.06,.056,"352f29",5)
    mesh.tube((x+.08,.66,z),(x,1.36,z),.043,.073,"744023",6)
    mesh.tube((x,1.24,z),(x,1.45,z),.083,.149,"423937",7)
    for i in range(5):
        mesh.tube((x+.07*cos(i*2.5),1.43,z+.07*sin(i*2.5)),
                  (x+.13*cos(i*2.5),1.71+i*.057,z+.09*sin(i*2.5)),
                  .092,.005,"ff7315",5)
    mesh.gem((x,1.56,z),(.124,.247,.123),"ffda59",1)


def dungeon_modules():
    """Carve winding tunnels into uneven chambers. Keep sockets centered."""
    random = Random(92)
    for room in (False, True):
        for slot, exits in enumerate((1,3,5,7,15)):
            mesh = Part()
            phase = random.random()*tau
            def inside(x,z):
                angle = atan2(z,x)
                radius = (3.18 if room else 1.91) + .38*sin(3*angle+phase) + .24*cos(5*angle)
                if x*x+z*z < radius*radius:
                    return True
                for i,(depth, across) in enumerate([(-z,x),(x,z),(z,-x),(-x,-z)]):
                    if depth > 0 and exits & (1<<i):
                        bulge = sin(depth*tau/9)
                        if abs(across-.54*sin(phase+i)*bulge) < 1.49+.25*cos(i+phase)*bulge:
                            return True
                return False

            cells = [(i*.5-4.25,j*.5-4.25) for i in range(18) for j in range(18)]
            boundary = []
            for x,z in cells:
                if inside(x,z):
                    corners = [(x+a,0,z+b) for a,b in
                               [(-.25,-.25),(-.25,.25),(.25,.25),(.25,-.25)]]
                    mesh.face([mesh.vertex(p) for p in corners],
                              random.choice(["664532","704b34","58402e","765038","604533"]))
                elif any(inside(x+a,z+b) for a,b in [(.5,0),(-.5,0),(0,.5),(0,-.5)]):
                    boundary.append((x,z))

            def fracture(v):
                v.x += v.y*.14
                v.y = min(.84,v.y)
                return v * random.uniform(.86,1.1)

            # North is open in every template. Anchor the torch to its east wall.
            torch_x = 1.24
            torch_z = -3.66
            for x,z in boundary:
                tint = random.choice(["484944","555851","404748","696455"])
                height = random.uniform(1.19,2.47)
                mesh.gem((x,.32,z),(.55,height,.57),tint,2,fracture)
                for _ in range(random.randint(4,8)):
                    r = random.uniform(.065,.30)
                    mesh.gem((x+random.uniform(-.66,.66),.045,z+random.uniform(-.66,.66)),
                             (r,r*random.uniform(.59,1.57),r*.84),tint,1,fracture)
            torch(mesh,torch_x,torch_z)
            mesh.gem((1.91,.61,torch_z),(.56,1.41,.57),"514f45",2,fracture)
            if room and slot != 3:
                barrel(mesh,-1.87,-1.35)
            # Pile fractured stone along the floor side of each wall.
            edges = [(x, z) for x, z in cells if inside(x, z)
                     and any(not inside(x+dx, z+dz) for dx, dz in
                             [(.71, 0), (-.71, 0), (0, .71), (0, -.71)])]
            random.shuffle(edges)
            for i, (x, z) in enumerate(edges):
                if i % 3 == 0:
                    size = random.uniform(.16, .35)
                    for _ in range(random.randint(3, 6)):
                        a = x + random.uniform(-.33, .33)
                        b = z + random.uniform(-.33, .33)
                        tint = random.choice(["a29176", "777263", "868579", "58564e"])
                        mesh.gem((a,.035,b), (size,size*.76,size*.84), tint, 1, fracture)
                        size *= .75
                if i % 7 == 1:
                    mesh.tube((x,.038,z),(x+random.uniform(-.6,.6),.044,z+.48),
                              .036,.022,"996342",5)
                    mesh.tube((x,.038,z),(x-.24,.042,z+.13),.024,.012,"95644c",4)
            for x, z in edges[2::12]:
                plant = random.choice(flower_parts)
                scale = random.uniform(.48,.66)
                offset = len(mesh.vertices)
                mesh.vertices.extend((x+a*scale,-z+b*scale,c*scale) for a,b,c in plant.vertices)
                mesh.faces.extend([v+offset for v in face] for face in plant.faces)
                mesh.colors.extend(plant.colors)
            mesh.build(slot + 5*room)
    save("modules")


# Hand-local attachments, with the grip at the origin.
def equipment():
    sword = Part()
    sword.tube((0,-.15,0),(0,.11,0),.024,.024,"633928",6)
    sword.gem((0,-.155,0),(.042,.046,.042),"be9554",1)
    sword.tube((-.127,.106,0),(.127,.106,0),.032,.032,"bd8e44",5)
    blade = [sword.vertex(p) for p in [(-.055,.13,0),(0,.13,.024),(.055,.13,0),
                                        (0,.13,-.024),(0,.77,0)]]
    for i in range(4):
        sword.face([blade[i],blade[(i+1)%4],blade[4]],"e1e4df" if i%2 else "8da1b5")
    sword.build()
    save("sword")
    shield = Part()
    shield.tube((0,0,-.04),(0,0,-.105),.28,.27,"b79463",10)
    shield.tube((0,0,-.106),(0,0,-.12),.235,.235,"69382c",10)
    shield.gem((0,0,-.12),(.105,.105,.07),"85857d",2)
    shield.build()
    save("shield")


def skeleton_mage():
    """Separate attachments for the existing skeleton rig."""
    indigo, violet, dusk = "34245e", "704693", "211833"
    gold, rust, gem = "efbd62", "99475b", "65ffe2"

    def ring(y, w, d, x=0, z=0, tilt=0, n=24):
        return [(x+w*sin(i*tau/n), y-tilt*cos(i*tau/n), z-d*cos(i*tau/n))
                for i in range(n)]

    def drape(part, rows, gap=(), fringe=False):
        # The cloth has a dark reverse face visible under torn edges.
        lower = rows[0][1]
        for j, (color, upper) in enumerate(rows[1:]):
            for i in range(len(upper)):
                if i in gap or (fringe and not j and i in (3, 8, 14, 19)):
                    continue
                quad = [lower[i-1], upper[i-1], upper[i], lower[i]]
                part.face([part.vertex(v) for v in quad], color)
                part.face([part.vertex(v) for v in reversed(quad)], dusk)
            lower = upper

    # Torn skirt, split at the front to reveal the shins.
    skirt = Part()
    hem = [(x, y+(.17 if i%2 else 0)+.06*sin(i*7), z)
           for i, (x,y,z) in enumerate(ring(-.57,.37,.31))]
    drape(skirt, [(None,hem),(violet,ring(-.27,.27,.24)),
                  (indigo,ring(.035,.165,.151))], (0,1), True)
    drape(skirt, [(None,ring(-.035,.185,.164)),(rust,ring(.026,.18,.16)),
                  (gold,ring(.043,.18,.16))])
    skirt.gem((0,.007,-.164),(.045,.052,.02),gold,1)
    skirt.build(7)

    chest = Part()
    drape(chest, [(None,ring(0,.165,.145)),(indigo,ring(.29,.218,.148)),
                  (violet,ring(.38,.217,.14))], (0,1,2,23))
    drape(chest, [(None,ring(.267,.305,.196)),(gold,ring(.286,.3,.19)),
                  (violet,ring(.407,.188,.145)),(rust,ring(.455,.14,.113))])
    chest.gem((0,.333,-.174),(.057,.071,.027),gold,1)
    chest.gem((0,.333,-.192),(.037,.051,.021),gem,1)
    chest.build(0)
    sleeve = Part()
    edge = [(x,y+.105*(i%2),z) for i,(x,y,z) in enumerate(ring(-.24,.109,.108,n=12))]
    drape(sleeve,[(None,edge),(indigo,ring(-.053,.103,.103,n=12)),
                  (violet,ring(.041,.068,.071,n=12))],fringe=True)
    sleeve.build(3)

    # Notches in the brim and a crooked, folded crown.
    hat = Part()
    brim = []
    for i,(x,y,z) in enumerate(ring(.202,.415,.357,tilt=-.113)):
        cut = .66 if i in (4,9,17,21) else 1
        brim.append((x*cut, y+.045*sin(i*3*tau/24), z*cut))
    drape(hat,[(None,ring(.186,.129,.13)),(dusk,brim),
               (gold,[(x,y+.015,z) for x,y,z in brim]),
               (violet,ring(.264,.177,.164,tilt=-.044)),
               (rust,ring(.326,.153,.145,tilt=-.032)),
               (gold,ring(.342,.15,.142,tilt=-.032)),
               (indigo,ring(.509,.105,.099,-.035,.027)),
               (violet,ring(.625,.061,.064,-.137,.065,tilt=.018)),
               (indigo,ring(.591,.003,.004,-.281,.097))])
    hat.gem((0,.334,-.164),(.043,.049,.024),gem,1)
    hat.build(1)

    # Two raised page blocks, leather binding, brass clasps and ribbon.
    book = Part()
    for side in (-1,1):
        def page(x,y,z):
            return (side*x, y+x*.37, z)
        def slab(w,d,b,t,color):
            pts = [book.vertex(page(x,y,z)) for y in (b,t)
                   for x,z in ((0,-d),(w,-d),(w,d),(0,d))]
            for face in ((0,1,2,3),(7,6,5,4),(0,4,5,1),(1,5,6,2),(2,6,7,3),(3,7,4,0)):
                book.face([pts[i] for i in face[::side]],color)
        slab(.218,.166,0,.025,"862a43")
        slab(.203,.15,.025,.071,"f9e3a4")
        for i in range(5):
            z = -.087+i*.042
            book.tube(page(.033,.073,z),page(.161-.01*(i%3),.073,z),.006,.006,"67454c",4)
        for z in (-.15,.15):
            book.gem(page(.202,.019,z),(.026,.023,.025),gold,1)
    book.tube((0,.018,-.17),(0,.018,.17),.026,.026,dusk,6)
    book.tube((0,.073,-.146),(0,.071,.166),.012,.012,rust,5)
    book.tube((0,.071,.166),(.013,-.045,.189),.013,.01,rust,5)
    book.build(11)
    save("skeleton_mage")


def mace():
    """Flanged iron head on a wrapped haft, using the sword grip pivot."""
    metal, edge, brass = "586477", "c2cfdb", "e4ac55"
    item = Part()
    item.tube((0,-.14,0), (0,.57,0), .031, .035, "66392d", 8)
    item.gem((0,-.14,0), (.054,.058,.054), brass, 1)
    for y in (-.09, .10, .43, .48):
        item.tube((0,y,0), (0,y+.026,0), .044, .044, brass, 8)
    item.tube((0,.49,0), (0,.71,0), .073, .07, metal, 8)
    item.gem((0,.71,0), (.062,.064,.062), brass, 1)
    for i in range(6):
        a = tau*i/6
        def point(r, y, t):
            return item.vertex((r*cos(a)-t*sin(a), y, r*sin(a)+t*cos(a)))
        base = [point(.055,y,t) for y,t in
                ((.49,-.024),(.49,.024),(.724,.024),(.724,-.024))]
        low, high = point(.149,.563,0), point(.169,.68,0)
        item.face([base[0],base[1],low][::-1],metal)
        item.face([base[1],base[2],high,low][::-1],edge)
        item.face([base[2],base[3],high][::-1],edge)
        item.face([base[3],base[0],low,high][::-1],metal)
    item.build()
    save("mace")


# Rebuild this interior independently while sculpting the route.
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
import cavern

clear()
if "--cavern-only" not in sys.argv:
    character()
    wizard(simple=True)
    wizard(simple=False)
    rocks()
    trees()
    fire = Part()
    fire.gem((0, 0, 0), (1, 1, 1), "fff4a0")
    for i in range(9):
        x, y = .63*cos(i*2.4), .63*sin(i*2.4)
        fire.tube((x, y, .15), (x*.46, y*.46, rng.uniform(1.45, 2.85)),
                  .39, .018, "ff6016" if i % 2 else "ffad1d", 5)
    fire.build()
    save("fireball")
    flowers()
    cave()
    skeleton()
    dungeon_modules()
    equipment()
    skeleton_mage()
    mace()

clear()
cavern.build(Part, torch, save)
