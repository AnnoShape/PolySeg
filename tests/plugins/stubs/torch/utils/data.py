"""Stub of torch.utils.data: a sequential DataLoader that records its arguments."""
import numpy as np

import torch

created = []  # kwargs of every DataLoader, for the tests


class Dataset:
    pass


class DataLoader:
    def __init__(self, dataset, batch_size=1, shuffle=False, num_workers=0):
        self.dataset = dataset
        self.batch_size = batch_size
        created.append({"batch_size": batch_size, "shuffle": shuffle,
                        "num_workers": num_workers})

    def __len__(self):
        return (len(self.dataset) + self.batch_size - 1) // self.batch_size

    def __iter__(self):
        for start in range(0, len(self.dataset), self.batch_size):
            items = [self.dataset[i]
                     for i in range(start, min(start + self.batch_size, len(self.dataset)))]
            yield tuple(torch.Tensor(np.stack([item[k].array for item in items]))
                        for k in range(2))
