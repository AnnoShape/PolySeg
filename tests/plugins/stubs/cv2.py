"""Stub of OpenCV: fake image files, nearest resize, polygon fill, box contours."""
import numpy as np

IMREAD_COLOR = 1
INTER_LINEAR = 1
INTER_AREA = 3
COLOR_BGR2RGB = 4
RETR_EXTERNAL = 0
CHAIN_APPROX_SIMPLE = 2


class error(Exception):
    pass


def fake_image_size(data):
    """(width, height) of a fake image file content, or None."""
    words = bytes(data).split()
    if len(words) >= 3 and words[0] == b"FAKEIMG":
        return int(words[1]), int(words[2])
    return None


def imdecode(data, flags):
    size = fake_image_size(data.tobytes())
    if size is None:
        return None
    return np.zeros((size[1], size[0], 3), dtype=np.uint8)


def cvtColor(image, code):
    return image[..., ::-1].copy()


def resize(image, size, interpolation=INTER_LINEAR):
    width, height = size
    rows = np.arange(height) * image.shape[0] // height
    cols = np.arange(width) * image.shape[1] // width
    return image[rows][:, cols]


def fillPoly(image, polygons, color):
    """Even-odd fill at pixel centers (exact enough for the tests' shapes)."""
    ys, xs = np.mgrid[0:image.shape[0], 0:image.shape[1]]
    px, py = xs + 0.5, ys + 0.5
    for polygon in polygons:
        pts = np.asarray(polygon, dtype=float).reshape(-1, 2)
        inside = np.zeros(image.shape[:2], dtype=bool)
        for (x1, y1), (x2, y2) in zip(pts, np.roll(pts, -1, axis=0)):
            if y1 == y2:
                continue
            crosses = (py >= min(y1, y2)) & (py < max(y1, y2))
            x_cross = x1 + (py - y1) * (x2 - x1) / (y2 - y1)
            inside ^= crosses & (px < x_cross)
        image[inside] = color
    return image


def findContours(mask, mode, method):
    ys, xs = np.nonzero(mask)
    if len(xs) == 0:
        return [], None
    x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
    box = np.array([[[x0, y0]], [[x1, y0]], [[x1, y1]], [[x0, y1]]], dtype=np.int32)
    return [box], None


def contourArea(contour):
    pts = np.asarray(contour, dtype=float).reshape(-1, 2)
    x, y = pts[:, 0], pts[:, 1]
    return abs(np.dot(x, np.roll(y, -1)) - np.dot(y, np.roll(x, -1))) / 2.0


def arcLength(contour, closed):
    pts = np.asarray(contour, dtype=float).reshape(-1, 2)
    return float(np.sum(np.linalg.norm(pts - np.roll(pts, -1, axis=0), axis=1)))


def approxPolyDP(contour, epsilon, closed):
    return contour


def drawContours(image, contours, index, color, thickness):
    for contour in contours:
        fillPoly(image, [contour], color)
    return image
