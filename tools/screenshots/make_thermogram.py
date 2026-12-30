#!/usr/bin/env python3
"""Generate synthetic thermograms and example labels for the README screenshots.

Usage: make_thermogram.py <output dir>

Writes, for every scene, a temperature matrix in degrees Celsius that
File > Import Data as Image reads (first line "width height", then one row
of space separated values per line) and a YOLO-seg label file with example
polygons traced from the scene's object masks:

  <scene>.txt          temperature matrix (640x480)
  <scene>.labels.txt   "class_id x1 y1 x2 y2 ..." (normalized), one polygon per line
  classes.txt          class names, one per line, line number = class id

The scenes are made of smooth analytic shapes (no photograph, no real
measurement), so the output contains no personal data. The random seed is
fixed: the same files are written on every run.
"""

import math
import os
import sys

import numpy as np

WIDTH = 640
HEIGHT = 480
SEED = 20261230
CLASSES = ["hand", "mug", "leg", "hot spot"]

YY, XX = np.mgrid[0:HEIGHT, 0:WIDTH].astype(np.float64)


def soft(distance, edge=1.2):
    """Soft inside mask from a signed distance (negative inside)."""
    return 1.0 / (1.0 + np.exp(np.clip(distance / edge, -50.0, 50.0)))


def ellipse_distance(cx, cy, rx, ry, angle=0.0):
    """Approximate signed distance to a rotated ellipse, in pixels."""
    c, s = math.cos(angle), math.sin(angle)
    u = (XX - cx) * c + (YY - cy) * s
    v = -(XX - cx) * s + (YY - cy) * c
    r = np.sqrt((u / rx) ** 2 + (v / ry) ** 2)
    return (r - 1.0) * min(rx, ry)


def capsule_distance(x0, y0, x1, y1, radius0, radius1=None):
    """Signed distance to a capsule (segment with a radius tapering 0 -> 1)."""
    if radius1 is None:
        radius1 = radius0
    dx, dy = x1 - x0, y1 - y0
    t = np.clip(((XX - x0) * dx + (YY - y0) * dy) / (dx * dx + dy * dy), 0.0, 1.0)
    px, py = x0 + t * dx, y0 + t * dy
    return np.hypot(XX - px, YY - py) - (radius0 + t * (radius1 - radius0))


def box_distance(x0, y0, x1, y1, corner):
    """Signed distance to an axis-aligned rounded rectangle."""
    cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
    hx, hy = (x1 - x0) / 2.0 - corner, (y1 - y0) / 2.0 - corner
    qx = np.abs(XX - cx) - hx
    qy = np.abs(YY - cy) - hy
    outside = np.hypot(np.maximum(qx, 0.0), np.maximum(qy, 0.0))
    inside = np.minimum(np.maximum(qx, qy), 0.0)
    return outside + inside - corner


def smooth_noise(rng, scale, amplitude):
    """Low-frequency noise: a coarse random grid, bilinearly upsampled."""
    gh, gw = HEIGHT // scale + 2, WIDTH // scale + 2
    grid = rng.normal(0.0, amplitude, (gh, gw))
    gy, gx = YY / scale, XX / scale
    y0, x0 = gy.astype(int), gx.astype(int)
    fy, fx = gy - y0, gx - x0
    top = grid[y0, x0] * (1 - fx) + grid[y0, x0 + 1] * fx
    bottom = grid[y0 + 1, x0] * (1 - fx) + grid[y0 + 1, x0 + 1] * fx
    return top * (1 - fy) + bottom * fy


def background(rng, base):
    """Room-temperature surface with a gentle gradient and slow variation."""
    field = base + 1.2 * XX / WIDTH + 0.8 * YY / HEIGHT
    return field + smooth_noise(rng, 80, 0.25) + smooth_noise(rng, 20, 0.06)


def hand_and_mug(rng):
    """A hand resting on a desk next to a mug of hot coffee."""
    temp = background(rng, 21.0)

    # Hand: forearm from the bottom edge, palm, four fingers and a thumb.
    palm = (255.0, 300.0)
    parts = [
        capsule_distance(212, 520, 245, 360, 60, 64),
        ellipse_distance(palm[0], palm[1], 74, 80, 0.12),
    ]
    fingers = [  # base x, base y, tip x, tip y, base radius, tip radius
        (200, 255, 168, 128, 19, 16),
        (238, 240, 230, 92, 20, 17),
        (276, 242, 292, 104, 19, 16),
        (309, 262, 348, 160, 17, 14),
        (305, 335, 388, 268, 22, 17),  # thumb
    ]
    for x0, y0, x1, y1, r0, r1 in fingers:
        parts.append(capsule_distance(x0, y0, x1, y1, r0, r1))
    hand_distance = np.minimum.reduce(parts)
    hand_mask = soft(hand_distance, 1.5)
    # Skin is warmest at the wrist and palm and cools towards the fingertips.
    reach = np.hypot(XX - palm[0], YY - palm[1] - 40)
    skin = 34.2 - 3.6 * np.clip((reach - 70.0) / 150.0, 0.0, 1.0)
    skin += 0.5 * np.exp(-((XX - 228) ** 2 + (YY - 400) ** 2) / (2 * 30.0 ** 2))  # wrist vessels
    skin += smooth_noise(rng, 12, 0.12)
    temp = temp * (1 - hand_mask) + skin * hand_mask

    # Mug: cylinder body with a handle; the coffee keeps it hot.
    body = box_distance(420, 190, 540, 370, 10)
    handle_outer = ellipse_distance(548, 278, 40, 50)
    handle_inner = ellipse_distance(548, 278, 22, 32)
    handle = np.maximum(handle_outer, -handle_inner)
    handle = np.maximum(handle, -(XX - 530))  # only the part right of the body
    mug_distance = np.minimum(body, handle)
    mug_mask = soft(mug_distance, 1.2)
    across = np.clip((XX - 480.0) / 60.0, -1.0, 1.0)
    shell = 49.0 + 6.0 * np.sqrt(1.0 - across ** 2) - 4.0 * np.clip((YY - 200.0) / 170.0, 0, 1)
    shell += 3.0 * np.exp(-((YY - 205.0) ** 2) / (2 * 8.0 ** 2))  # coffee level, warm rim
    shell = np.where(body < handle, shell, 38.0 - 0.06 * (XX - 530))
    # Warm spot on the desk where the mug stands, and a faint thermal reflection.
    temp += 2.0 * np.exp(-((XX - 480) ** 2 / (2 * 70.0 ** 2) + (YY - 375) ** 2 / (2 * 12.0 ** 2)))
    temp = temp * (1 - mug_mask) + shell * mug_mask

    temp += rng.normal(0.0, 0.05, temp.shape)
    objects = [(0, hand_distance), (1, mug_distance)]
    return temp, objects


def legs(rng):
    """Front view of two lower legs, one with a warm (inflamed) spot near the knee.

    The room behind the legs is nearly uniform (24.1..24.4 C: no isotherm
    level crosses it at steps of 0.5 C or more) and the skin temperature
    falls off over a few pixels at the silhouette, so the isotherms follow
    the anatomy instead of sensor noise.
    """
    temp = 24.25 + smooth_noise(rng, 160, 0.04)
    objects = []
    leg_union = np.zeros_like(temp)
    t = YY / HEIGHT
    for side, cx in ((-1, 215.0), (1, 425.0)):
        # Half width along the leg: thigh, knee bulge, calf, ankle.
        half = np.interp(t, [0.0, 0.12, 0.28, 0.36, 0.55, 0.80, 1.0],
                         [86.0, 78.0, 60.0, 58.0, 63.0, 46.0, 36.0])
        center = cx + side * (18 * t - 6 * t * t)
        distance = np.abs(XX - center) - half
        distance = np.maximum(distance, YY - 470.0)  # cut above the floor line
        mask = soft(distance, 3.5)
        skin = 32.6 - 1.8 * t
        skin -= 1.4 * np.exp(-((XX - center) ** 2 + (YY - 135) ** 2) / (2 * 26.0 ** 2))  # patella
        # Warmer superficial vessels along the shin.
        skin += 0.6 * np.exp(-((XX - center) ** 2) / (2 * 22.0 ** 2)) * soft(0.35 - t, 0.03)
        # Skin cools towards the silhouette (the surface turns away from the camera).
        rim = np.clip(np.abs(XX - center) / np.maximum(half, 1) - 0.55, 0, 1) / 0.45
        skin -= 2.0 * rim ** 2
        skin += smooth_noise(rng, 40, 0.10)
        temp = temp * (1 - mask) + skin * mask
        leg_union = np.maximum(leg_union, mask)
        objects.append((2, distance))
    hot = ellipse_distance(432, 210, 30, 40, -0.2)
    temp += 2.4 * soft(hot, 9.0) * leg_union
    # Sensor noise; the Edge Assist field smooths it away before the isotherms.
    temp += rng.normal(0.0, 0.02, temp.shape)
    objects.append((3, hot + 8.0))  # the annotated spot is the hottest core
    return temp, objects


def trace_boundary(mask):
    """Outer boundary of the largest blob of `mask` (Moore neighbour tracing), (x, y) pixels."""
    padded = np.pad(mask, 1)
    ys, xs = np.nonzero(padded)
    order = np.lexsort((xs, ys))
    start = (int(ys[order[0]]), int(xs[order[0]]))
    # Clockwise neighbours starting west.
    steps = [(0, -1), (-1, -1), (-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1)]
    contour = [start]
    current, came_from = start, 0  # entered from the west
    for _ in range(4 * mask.size):
        found = False
        for k in range(8):
            direction = (came_from + k) % 8
            ny, nx = current[0] + steps[direction][0], current[1] + steps[direction][1]
            if padded[ny, nx]:
                came_from = (direction + 5) % 8  # back-track: start next to the previous pixel
                current = (ny, nx)
                found = True
                break
        if not found or current == start:
            break
        contour.append(current)
    return [(x - 1 + 0.5, y - 1 + 0.5) for y, x in contour]


def simplify(points, tolerance):
    """Douglas-Peucker on a closed polyline."""

    def dp(segment):
        if len(segment) < 3:
            return segment
        (x0, y0), (x1, y1) = segment[0], segment[-1]
        dx, dy = x1 - x0, y1 - y0
        norm = math.hypot(dx, dy) or 1.0
        worst, index = 0.0, 0
        for i in range(1, len(segment) - 1):
            px, py = segment[i]
            d = abs(dy * (px - x0) - dx * (py - y0)) / norm
            if d > worst:
                worst, index = d, i
        if worst <= tolerance:
            return [segment[0], segment[-1]]
        return dp(segment[: index + 1])[:-1] + dp(segment[index:])

    # Split at the point farthest from the start so both halves are open.
    far = max(range(len(points)), key=lambda i: math.dist(points[0], points[i]))
    first = dp(points[: far + 1])
    second = dp(points[far:] + [points[0]])
    return first[:-1] + second[:-1]


def label_lines(objects, tolerance=1.6):
    lines = []
    for class_id, distance in objects:
        boundary = trace_boundary(distance < 0.0)
        polygon = simplify(boundary, tolerance)
        values = [f"{x / WIDTH:.5f} {y / HEIGHT:.5f}" for x, y in polygon]
        lines.append(f"{class_id} " + " ".join(values))
    return lines


def write_matrix(path, temp):
    with open(path, "w", encoding="ascii") as handle:
        handle.write(f"{WIDTH} {HEIGHT}\n")
        for row in temp:
            handle.write(" ".join(f"{value:.2f}" for value in row))
            handle.write("\n")


def main(argv):
    if len(argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    out_dir = argv[1]
    os.makedirs(out_dir, exist_ok=True)
    rng = np.random.default_rng(SEED)
    for name, scene in (("hand_and_mug", hand_and_mug), ("legs", legs)):
        temp, objects = scene(rng)
        write_matrix(os.path.join(out_dir, name + ".txt"), temp)
        with open(os.path.join(out_dir, name + ".labels.txt"), "w", encoding="ascii") as handle:
            handle.write("\n".join(label_lines(objects)) + "\n")
        print(f"{name}: {temp.min():.1f}..{temp.max():.1f} C, {len(objects)} polygons")
    with open(os.path.join(out_dir, "classes.txt"), "w", encoding="ascii") as handle:
        handle.write("\n".join(CLASSES) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
