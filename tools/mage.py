"""Generate the player GLB from the project root. Forward is local -Z."""

from math import cos, sin, tau

from glb import P, save, tri

IVORY = "ffe7ba"
LINEN = "edbd88"
GOLD = "e2af52"
BRASS = "ae7239"
DARK = "332530"
TRIM = "4d4033"
WHITE = "fff2cf"


def ring(y, width, depth, x=0, z=0, *, sides=10, tilt=0, droop=0, point=0):
    """Horizontal section with optional sloped or scalloped edges."""
    points = []
    for i in range(sides):
        angle = tau * i / sides
        u, v = sin(angle), -cos(angle)
        h = y + tilt * u - droop * u * u - point * abs(v) ** 8
        points.append((x + width * u, h, z + depth * v))
    return points


def join(lower, upper, color, trim=None):
    for i, a in enumerate(lower):
        j = (i + 1) % len(lower)
        shade = trim if trim and (i == 0 or j == 0) else color
        tri(a, upper[j], lower[j], shade)
        tri(a, upper[i], upper[j], shade)


def cap(points, color, top=True):
    center = tuple(sum(axis) / len(points) for axis in zip(*points))
    for i, b in enumerate(points):
        a = points[i - 1]
        if top:
            tri(center, b, a, color)
        else:
            tri(center, a, b, color)


def solid(base, *layers):
    cap(base, layers[0][0], top=False)
    for color, upper in layers:
        join(base, upper, color)
        base = upper
    cap(base, layers[-1][0])


def robe(y, width, depth, opening):
    # Two closely spaced seams bound the dark inset at the front of the robe.
    outline = ring(y, width, depth, sides=12)
    outline[1] = (opening, y, -depth * 0.98)
    outline[-1] = (-opening, y, -depth * 0.98)
    return outline


# The untextured player uses UV.x for rigid part IDs read by model.vert.
parts = []


def mark_part(part):
    parts.extend([(part, 0)] * (len(P) - len(parts)))


for side in (-1, 1):
    x = side * 0.13
    solid(
        ring(0, 0.066, 0.116, x, -0.035, sides=6),
        ("85603d", ring(0.041, 0.066, 0.116, x, -0.035, sides=6)),
        (DARK, ring(0.082, 0.059, 0.078, x, sides=6)),
        (DARK, ring(0.25, 0.055, 0.057, x, sides=6)),
        (DARK, ring(0.35, 0.05, 0.05, x, sides=6)),
    )

mark_part(1)  # Lower legs and boots
hem = robe(0.13, 0.392, 0.315, 0.076)
cap(hem, DARK, top=False)
for y, width, depth, opening, color in [
    (0.19, 0.368, 0.302, 0.071, GOLD),
    (0.43, 0.246, 0.214, 0.047, IVORY),
    (0.78, 0.145, 0.138, 0.019, LINEN),
    (0.96, 0.162, 0.146, 0.04, LINEN),
    (1.14, 0.214, 0.157, 0.086, IVORY),
]:
    upper = robe(y, width, depth, opening)
    join(hem, upper, color, TRIM)
    hem = upper
cap(hem, LINEN)
solid(
    ring(0.752, 0.162, 0.151),
    (BRASS, ring(0.765, 0.165, 0.156)),
    (GOLD, ring(0.804, 0.162, 0.155)),
    (TRIM, ring(0.815, 0.16, 0.15)),
)

mark_part(0)  # Body

# Wide sleeves angled out from the shoulder, with recessed hands.
for side in (-1, 1):

    def sleeve(y, x, r):
        return ring(y, r, r * 1.14, side * x, tilt=side * r * 0.63, sides=8)

    solid(
        sleeve(0.692, 0.355, 0.111),
        (GOLD, sleeve(0.733, 0.335, 0.106)),
        (LINEN, sleeve(0.923, 0.249, 0.08)),
        (IVORY, sleeve(1.103, 0.163, 0.074)),
        (LINEN, sleeve(1.146, 0.151, 0.045)),
    )
    grip = 0.425 if side == 1 else 0.389
    solid(
        ring(0.575, 0.021, 0.031, side * grip, -0.026, sides=6),
        ("d99462", ring(0.638, 0.049, 0.059, side * grip, sides=6)),
        (BRASS, ring(0.721, 0.043, 0.05, side * (grip - 0.04), sides=6)),
    )

    mark_part(2 if side == -1 else 3)  # Free arm or staff arm

# Raised mantle, a shadowed face and an angular ivory beard.
solid(
    ring(1.065, 0.198, 0.174, point=0.052),
    (DARK, ring(1.157, 0.262, 0.217, point=0.106)),
    (GOLD, ring(1.169, 0.264, 0.219, point=0.106)),
    (TRIM, ring(1.226, 0.174, 0.158, point=0.101)),
)
solid(
    ring(1.13, 0.088, 0.091),
    (DARK, ring(1.31, 0.122, 0.115)),
    (DARK, ring(1.4, 0.103, 0.117)),
)
solid(
    ring(1.054, 0.008, 0.008, z=-0.224, sides=8),
    (IVORY, ring(1.126, 0.096, 0.059, z=-0.159, sides=8)),
    (WHITE, ring(1.265, 0.099, 0.066, z=-0.105, sides=8)),
    (IVORY, ring(1.303, 0.11, 0.032, z=-0.094, sides=8)),
)
for side in (-1, 1):
    solid(
        ring(1.306, 0.022, 0.014, side * 0.047, -0.11, sides=5),
        ("ffdf69", ring(1.332, 0.019, 0.012, side * 0.047, -0.11, sides=5)),
    )

mark_part(0)  # Head and mantle

# Broad folded brim with low corners and a swept, faceted crown.
solid(
    ring(1.346, 0.163, 0.151),
    (BRASS, ring(1.385, 0.415, 0.361, droop=0.143, point=0.048)),
    (GOLD, ring(1.402, 0.414, 0.36, droop=0.143, point=0.048)),
    (IVORY, ring(1.441, 0.278, 0.251, droop=0.043, point=0.028)),
    (WHITE, ring(1.487, 0.143, 0.143)),
    (BRASS, ring(1.508, 0.136, 0.135)),
    (GOLD, ring(1.544, 0.116, 0.121, z=0.013)),
    (LINEN, ring(1.666, 0.076, 0.087, z=0.041)),
    (IVORY, ring(1.81, 0.032, 0.041, x=-0.009, z=0.078)),
    (WHITE, ring(1.909, 0, 0, x=-0.018, z=0.112)),
)

mark_part(5)  # Hat


# Upright staff with the grip at local y=0.638 and the ferrule 0.8 below it.
def staff(y, radius):
    return ring(y, radius, radius, x=0.425, sides=7)


solid(
    staff(-0.162, 0.012),
    (BRASS, staff(-0.108, 0.027)),
    (IVORY, staff(0.56, 0.022)),
    (BRASS, staff(0.58, 0.027)),
    (TRIM, staff(0.705, 0.027)),
    (GOLD, staff(0.72, 0.027)),
    (WHITE, staff(1.37, 0.022)),
    (GOLD, staff(1.414, 0.04)),
    (IVORY, staff(1.49, 0.078)),
    (WHITE, staff(1.588, 0.018)),
    (GOLD, staff(1.70, 0)),
)
mark_part(4)
save("mage", parts)
