"""Stub of albumentations.pytorch.ToTensorV2 (same mask layout rules as the real one)."""
import numpy as np

import torch


class ToTensorV2:
    def __init__(self, transpose_mask=False):
        self.transpose_mask = transpose_mask

    def __call__(self, image, mask):
        image = torch.Tensor(np.transpose(image, (2, 0, 1)))
        if mask is not None:
            if self.transpose_mask and mask.ndim == 3:
                mask = np.transpose(mask, (2, 0, 1))
            mask = torch.Tensor(mask)
        return image, mask
