"""Stub of detectron2.engine: a predictor with one box mask, a recording trainer."""
import os

import numpy as np

from detectron2.data import DatasetCatalog

trainers = []  # every trainer created, for the tests


class _Array:
    def __init__(self, array):
        self.array = np.asarray(array)

    def numpy(self):
        return self.array


class _Instances:
    def __init__(self, height, width):
        mask = np.zeros((1, height, width), dtype=bool)
        mask[0, height // 4:3 * height // 4, width // 4:3 * width // 4] = True
        self.pred_masks = _Array(mask)
        self.pred_classes = _Array([0])
        self.scores = _Array([0.9])

    def to(self, device):
        return self


class DefaultPredictor:
    def __init__(self, cfg):
        if "broken" in str(cfg.MODEL.WEIGHTS):
            raise RuntimeError("Checkpoint is not compatible with the config")

    def __call__(self, image):
        return {"instances": _Instances(*image.shape[:2])}


class DefaultTrainer:
    def __init__(self, cfg):
        self.cfg = cfg
        self.records = None
        trainers.append(self)

    def resume_or_load(self, resume):
        pass

    def train(self):
        self.records = DatasetCatalog.get(self.cfg.DATASETS.TRAIN[0])
        with open(os.path.join(self.cfg.OUTPUT_DIR, "model_final.pth"), "wb") as f:
            f.write(b"stub weights")
