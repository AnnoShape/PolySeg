"""Stub of PIL.Image: reads the size of fake image files."""
import builtins

import cv2


class _Image:
    def __init__(self, size):
        self.size = size

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


def open(path):
    with builtins.open(path, "rb") as f:
        size = cv2.fake_image_size(f.read())
    if size is None:
        raise OSError(f"cannot identify image file {path}")
    return _Image(size)
