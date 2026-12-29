"""Stub of albumentations: Resize and Normalize work, augmentations are no-ops."""
import numpy as np

import cv2


class _NoOp:
    def __init__(self, *args, **kwargs):
        pass

    def __call__(self, image, mask):
        return image, mask


HorizontalFlip = VerticalFlip = RandomRotate90 = ShiftScaleRotate = _NoOp
RandomBrightnessContrast = _NoOp


class Resize:
    def __init__(self, height, width):
        self.size = (width, height)

    def __call__(self, image, mask):
        return cv2.resize(image, self.size), None if mask is None else cv2.resize(mask, self.size)


class Normalize(_NoOp):
    def __call__(self, image, mask):
        return image.astype(np.float32), mask


class Compose:
    def __init__(self, transforms):
        self.transforms = transforms

    def __call__(self, image, mask=None):
        for transform in self.transforms:
            image, mask = transform(image, mask)
        result = {"image": image}
        if mask is not None:
            result["mask"] = mask
        return result
