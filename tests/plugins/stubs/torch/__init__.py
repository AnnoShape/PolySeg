"""Stub of torch: a numpy-backed Tensor and the few functions the plugins call."""
import contextlib
import types

import numpy as np


class Tensor:
    def __init__(self, array):
        self.array = np.asarray(array)

    @property
    def shape(self):
        return self.array.shape

    def unsqueeze(self, dim):
        return Tensor(np.expand_dims(self.array, dim))

    def float(self):
        return Tensor(self.array.astype(np.float32))

    def to(self, device):
        return self

    def cpu(self):
        return self

    def numpy(self):
        return self.array

    def item(self):
        return float(self.array)

    def backward(self):
        pass

    def __add__(self, other):
        return Tensor(self.array + getattr(other, "array", other))

    def __mul__(self, other):
        return Tensor(self.array * getattr(other, "array", other))

    __radd__ = __add__
    __rmul__ = __mul__


def device(name):
    return name


def sigmoid(tensor):
    return Tensor(1.0 / (1.0 + np.exp(-tensor.array)))


def load(path, map_location=None):
    return {}


def save(state, path):
    with open(path, "wb") as f:
        f.write(b"stub weights")


no_grad = contextlib.nullcontext

cuda = types.SimpleNamespace(is_available=lambda: False)
backends = types.SimpleNamespace(mps=types.SimpleNamespace(is_available=lambda: False))


class _Optimizer:
    def __init__(self, params, **kwargs):
        pass

    def zero_grad(self):
        pass

    def step(self):
        pass


class _Scheduler:
    def __init__(self, optimizer, **kwargs):
        pass

    def step(self):
        pass


optim = types.SimpleNamespace(AdamW=_Optimizer,
                              lr_scheduler=types.SimpleNamespace(CosineAnnealingLR=_Scheduler))
