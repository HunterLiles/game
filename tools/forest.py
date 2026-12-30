"""Regenerate the forest GLBs from the project root with Python 3."""

import random
from math import cos, sin, tau

from glb import save, stack, tri

random.seed(724)
rand = random.uniform


def branch_point(angle, distance, y, side=0):
    return (
        distance * cos(angle) - side * sin(angle),
        y,
        distance * sin(angle) + side * cos(angle),
    )


def spur(angle, height, length, rise, width, bark):
    """Tapered piece of wood for roots and exposed branch bases."""
    base = [
        branch_point(angle, 0.07, height + width * sin(a), width * cos(a))
        for a in (0, tau / 3, 2 * tau / 3)
    ]
    tip = branch_point(angle, length, height + rise)
    for i in range(3):
        tri(base[i - 1], tip, base[i], bark)


def bough(angle, height, length, drop, tint):
    """Fold a pair of notched needle sprays around a raised central ridge."""
    width = 0.37 * length
    depth = 0.10 + 0.12 * length
    root = branch_point(angle, 0, height)
    ridge = branch_point(angle, 0.34 * length, height - 0.16 * drop + depth)
    tip = branch_point(angle, length, height - drop)
    bottom = branch_point(angle, 0.45 * length, height - 0.58 * drop - depth * 0.66)

    for side in [-1, 1]:
        # A drooping lower edge and two lateral shoots on each side.
        direction = branch_point(angle, 0.48, 0.74, side * 0.23)
        edge = [root]
        for reach, spread, sag in [
            (0.5, 0.91, 0.60),
            (0.44, 0.55, 0.38),
            (0.84, 0.73, 0.90),
            (0.69, 0.33, 0.61),
        ]:
            y = height - sag * drop - depth * spread
            edge.append(branch_point(angle, reach * length, y, side * width * spread))
        edge.append(tip)
        if side < 0:
            edge.reverse()
        for a, b in zip(edge, edge[1:]):
            tri(ridge, a, b, tint, normal_hint=direction)
            tri(bottom, b, a, "20544a", normal_hint=(0, -1, 0))


def fir():
    stack(
        0,
        0,
        0,
        0.44,
        (0.35, 0.255, "623c3a"),
        (1.85, 0.182, "72463e"),
        (4.12, 0.101, "633944"),
        (6.42, 0.022, "44303b"),
        n=8,
    )
    for i in range(6):
        spur(i * tau / 6, 0.27, 0.54 + 0.08 * sin(i * 4), -0.29, 0.19, "583535")

    # Rotate consecutive whorls so the tips fill gaps in the layer below.
    palette = ["1d6060", "1d7163", "237c64", "2e906a", "409d70", "60b279"]
    for tier, count in enumerate([7, 8, 8, 7, 7, 7, 6, 6, 5, 3]):
        for i in range(count):
            angle = tau * i / count + tier * 2.4
            height = 2.23 + 0.45 * tier + rand(-0.18, 0.18)
            length = (1.64 - 0.15 * tier) * rand(0.79, 1.09)
            drop = 0.21 + 0.23 * length + 0.18 * sin(3 * angle + tier)
            tint = palette[(tier + i % 2) // 2]
            if tier < 3:
                spur(angle, height - 0.1, 0.63 * length, -0.62 * drop, 0.068, "533335")
            bough(angle, height, length, drop, tint)
    # A short upright shoot closes the gaps above the highest branches.
    stack(0, 0, 5.83, 0.05, (6.14, 0.19, "27765e"), (6.65, 0, "54a873"), n=6)
    save("fir")


fir()
