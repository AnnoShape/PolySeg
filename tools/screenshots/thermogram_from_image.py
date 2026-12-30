#!/usr/bin/env python3
"""Turn the false-colour cow thermogram into a temperature matrix and example labels.

Usage: thermogram_from_image.py <output dir> [<source jpeg>]

The source is data/cow_infrared.jpg next to this script (see data/SOURCE.md);
its SHA-256 is checked first. Writes:

  cow.txt          temperature matrix in degrees Celsius that File > Import
                   Data as Image reads (first line "width height", then one
                   row of space separated values per line), 464x640
  cow.labels.txt   example polygons "class_id x1 y1 x2 y2 ..." (normalized)
  classes.txt      class names, one per line, line number = class id

The picture has no temperature scale, so the values are reconstructed from
the colours for illustration only: the hue runs from blue (cold) through
cyan, green, yellow and orange to red, and the reds then darken towards the
hottest spots. That position on the colour ramp (0..1) is mapped linearly to
T_MIN..T_MAX. A median filter removes JPEG artefacts and a light Gaussian
blur keeps the isotherms smooth. Everything is deterministic.
"""

import hashlib
import math
import os
import sys
from collections import deque

import numpy as np
from PIL import Image

SOURCE_SHA256 = "334b48bb4892b6b6d305da3671aee161dc4d08b024dee023095cd227780b5869"
DEFAULT_SOURCE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data",
                              "cow_infrared.jpg")
CLASSES = ["cow", "hoof"]

# Illustrative linear range (see data/SOURCE.md): the blue stall floor maps
# to about 15-18 C, the orange body to about 31-35 C and the darkest red to
# about 39-40 C.
T_MIN = 12.0
T_MAX = 40.0
HUE_SHARE = 0.85  # part of the ramp covered by the hue (blue -> red)
COLD_HUE = 240.0  # degrees; pure blue is the cold end
BLUR_SIGMA = 1.5  # pixels
BACKGROUND_SIGMA = 6.0  # pixels, away from the animal

COW_THRESHOLD = 26.5  # C; head and body are warmer than the stall behind them
LEG_THRESHOLD = 18.5  # C; lower legs, against the cold floor
LEG_TOP = 420  # pixel row where the legs leave the body
HOOF_THRESHOLD = 28.5  # C; hot spots at the bottom of the legs
HOOF_TOP = 540  # pixel row; hooves are the hot blobs below it
COW_SEED = (300, 260)  # (x, y) on the body


def check_source(path):
    try:
        with open(path, "rb") as handle:
            digest = hashlib.sha256(handle.read()).hexdigest()
    except OSError as error:
        sys.exit(f"cannot read the source image: {error}")
    if digest != SOURCE_SHA256:
        sys.exit(f"{path}: SHA-256 {digest} does not match {SOURCE_SHA256}")


def colour_position(rgb):
    """Position 0 (cold) .. 1 (hot) of every pixel on the false-colour ramp."""
    hsv = np.asarray(Image.fromarray(rgb).convert("HSV")).astype(np.float64)
    hue = hsv[..., 0] * 360.0 / 256.0
    hue = np.where(hue > 300.0, hue - 360.0, hue)  # magenta-red wraps below 0
    saturation = hsv[..., 1] / 255.0
    value = hsv[..., 2] / 255.0
    along_hue = np.clip((COLD_HUE - hue) / COLD_HUE, 0.0, 1.0)
    # Past red the palette darkens: weight the darkening by how red the pixel is.
    redness = np.clip((40.0 - hue) / 30.0, 0.0, 1.0)
    darkening = np.clip((0.96 - value) / 0.40, 0.0, 1.0)
    position = HUE_SHARE * along_hue + (1.0 - HUE_SHARE) * redness * darkening
    # Unsaturated bright pixels (the glint in the eye) are the top of the scale.
    white = (saturation < 0.35) & (value > 0.75)
    return np.where(white, 1.0, position)


def median3(field):
    padded = np.pad(field, 1, mode="edge")
    h, w = field.shape
    stack = [padded[dy:dy + h, dx:dx + w] for dy in range(3) for dx in range(3)]
    return np.median(np.stack(stack), axis=0)


def gaussian(field, sigma):
    radius = int(math.ceil(3 * sigma))
    x = np.arange(-radius, radius + 1, dtype=np.float64)
    kernel = np.exp(-0.5 * (x / sigma) ** 2)
    kernel /= kernel.sum()
    padded = np.pad(field, radius, mode="edge")
    rows = np.apply_along_axis(lambda r: np.convolve(r, kernel, mode="valid"), 1, padded)
    return np.apply_along_axis(lambda c: np.convolve(c, kernel, mode="valid"), 0, rows)


def components(mask):
    """Connected components (4-neighbour) as lists of (y, x), largest first."""
    seen = np.zeros_like(mask, dtype=bool)
    h, w = mask.shape
    result = []
    for y0, x0 in zip(*np.nonzero(mask)):
        if seen[y0, x0]:
            continue
        blob, queue = [], deque([(y0, x0)])
        seen[y0, x0] = True
        while queue:
            y, x = queue.popleft()
            blob.append((y, x))
            for ny, nx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1)):
                if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not seen[ny, nx]:
                    seen[ny, nx] = True
                    queue.append((ny, nx))
        result.append(blob)
    result.sort(key=len, reverse=True)
    return result


def blob_mask(shape, blob):
    mask = np.zeros(shape, dtype=bool)
    ys, xs = zip(*blob)
    mask[list(ys), list(xs)] = True
    return mask


def largest(mask):
    return blob_mask(mask.shape, components(mask)[0])


def fill_holes(mask):
    outside = components(~np.pad(mask, 1))
    border = next(b for b in outside if any(y == 0 or x == 0 for y, x in b))
    filled = ~blob_mask((mask.shape[0] + 2, mask.shape[1] + 2), border)
    return filled[1:-1, 1:-1]


def trace_boundary(mask):
    """Outer boundary of `mask` (Moore neighbour tracing), (x, y) pixels."""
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


def label_line(class_id, mask, tolerance, width, height):
    polygon = simplify(trace_boundary(mask), tolerance)
    values = [f"{x / width:.5f} {y / height:.5f}" for x, y in polygon]
    return f"{class_id} " + " ".join(values), len(polygon)


def main(argv):
    if len(argv) not in (2, 3):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    out_dir = argv[1]
    source = argv[2] if len(argv) == 3 else DEFAULT_SOURCE
    check_source(source)
    os.makedirs(out_dir, exist_ok=True)

    rgb = np.asarray(Image.open(source).convert("RGB"))
    height, width = rgb.shape[:2]
    temp = T_MIN + (T_MAX - T_MIN) * colour_position(rgb)
    temp = gaussian(median3(median3(temp)), BLUR_SIGMA)

    # Cow: the warm blob under the seed; below LEG_TOP the cooler lower legs
    # (green on the source) are added where they touch it or a hoof. Hooves:
    # the hot blobs at the bottom, largest first, at most four.
    warm = components(temp > COW_THRESHOLD)
    cow_blob = next((b for b in warm if (COW_SEED[1], COW_SEED[0]) in set(b)), None)
    if cow_blob is None:
        sys.exit(f"COW_SEED {COW_SEED} is not above {COW_THRESHOLD} C")
    cow_mask = blob_mask(temp.shape, cow_blob)
    hot = temp > HOOF_THRESHOLD
    hot[:HOOF_TOP] = False
    hooves = [blob_mask(temp.shape, b) for b in components(hot)[:4] if len(b) >= 80]
    legs = temp > LEG_THRESHOLD
    legs[:LEG_TOP] = False
    for blob in components(legs):
        leg = blob_mask(temp.shape, blob)
        if (leg & cow_mask).any() or any((leg & hoof).any() for hoof in hooves):
            cow_mask |= leg
    cow_mask = fill_holes(largest(cow_mask))

    # The stall behind the animal is blurred more, so that the isotherms
    # there are a few smooth lines instead of JPEG noise.
    near_cow = gaussian(cow_mask.astype(np.float64), BACKGROUND_SIGMA)
    near_cow = np.clip(2.0 * near_cow, 0.0, 1.0)
    temp = near_cow * temp + (1.0 - near_cow) * gaussian(temp, BACKGROUND_SIGMA)
    with open(os.path.join(out_dir, "cow.txt"), "w", encoding="ascii") as handle:
        handle.write(f"{width} {height}\n")
        for row in temp:
            handle.write(" ".join(f"{value:.2f}" for value in row) + "\n")

    # Hooves from left to right after the cow.
    lines = []
    line, points = label_line(0, cow_mask, 1.5, width, height)
    lines.append(line)
    print(f"cow: {cow_mask.sum()} px, {points} points, mean {temp[cow_mask].mean():.1f} C")
    for hoof in sorted(hooves, key=lambda m: np.nonzero(m)[1].mean()):
        line, points = label_line(1, hoof, 1.0, width, height)
        lines.append(line)
        print(f"hoof: {hoof.sum()} px, {points} points, mean {temp[hoof].mean():.1f} C")
    with open(os.path.join(out_dir, "cow.labels.txt"), "w", encoding="ascii") as handle:
        handle.write("\n".join(lines) + "\n")
    with open(os.path.join(out_dir, "classes.txt"), "w", encoding="ascii") as handle:
        handle.write("\n".join(CLASSES) + "\n")
    print(f"cow.txt: {width}x{height}, {temp.min():.1f}..{temp.max():.1f} C")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
