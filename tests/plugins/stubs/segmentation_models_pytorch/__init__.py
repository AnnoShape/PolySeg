"""Stub of segmentation_models_pytorch: every architecture is FakeModel."""
import types

import numpy as np

import torch

models = []  # every model created, for the tests


class FakeModel:
    """Logits +10 in the central square of the input, -10 elsewhere, in every channel."""

    def __init__(self, encoder_name, encoder_weights, in_channels, classes):
        self.classes = classes
        self.inputs = []
        models.append(self)

    def load_state_dict(self, state):
        pass

    def to(self, device):
        return self

    def eval(self):
        pass

    def train(self):
        pass

    def parameters(self):
        return []

    def state_dict(self):
        return {}

    def __call__(self, images):
        self.inputs.append(images.shape)
        n, _, h, w = images.shape
        logits = np.full((n, self.classes, h, w), -10.0, dtype=np.float32)
        logits[:, :, h // 4:3 * h // 4, w // 4:3 * w // 4] = 10.0
        return torch.Tensor(logits)


def __getattr__(name):
    if name[:1].isupper():
        return FakeModel
    raise AttributeError(name)


class _Loss:
    def __init__(self, mode=None, from_logits=True):
        self.mode = mode

    def __call__(self, pred, target):
        # The real losses fail (or train nonsense) when target and prediction differ in shape
        assert pred.shape == target.shape, f"prediction {pred.shape} vs target {target.shape}"
        assert set(np.unique(target.array)) <= {0.0, 1.0}, "target must be 0/1 per channel"
        return torch.Tensor(np.float32(0.5))


losses = types.SimpleNamespace(BINARY_MODE="binary", MULTILABEL_MODE="multilabel",
                               MULTICLASS_MODE="multiclass", DiceLoss=_Loss,
                               SoftBCEWithLogitsLoss=_Loss)
