"""Stub of ONNX Runtime with the inputs and outputs of the Segment Anything encoder and decoder.

The mask is a box: the prompt's box, else 100 x 50 encoder pixels centred on the last point with
label 1. A last point in the left upper corner gives an empty mask.
"""
import numpy as np

sessions = []  # every InferenceSession, for the tests


class SessionOptions:
    intra_op_num_threads = 0


def get_available_providers():
    return ["CPUExecutionProvider"]


class _Input:
    name = "input_image"


class InferenceSession:
    def __init__(self, path, options, providers):
        self.path, self.providers, self.feeds = path, providers, []
        sessions.append(self)

    def get_inputs(self):
        return [_Input()]

    def run(self, outputs, feed):
        self.feeds.append(feed)
        if "input_image" in feed:
            return [np.zeros((1, 256, 64, 64), dtype=np.float32)]
        height, width = (int(v) for v in feed["orig_im_size"])
        scale = 1024 / max(height, width)
        points, labels = feed["point_coords"][0] / scale, feed["point_labels"][0]
        if 2 in labels:
            (x0, y0), (x1, y1) = points[labels == 2][0], points[labels == 3][0]
        else:
            x, y = points[labels == 1][-1]
            x0, x1, y0, y1 = x - 50 / scale, x + 50 / scale, y - 25 / scale, y + 25 / scale
            if x == 0 and y == 0:
                x1 = x0
        mask = np.full((1, 1, height, width), -1.0, dtype=np.float32)
        mask[0, 0, max(0, round(y0)):max(0, round(y1)), max(0, round(x0)):max(0, round(x1))] = 1.0
        return [mask, np.array([[1.01]], dtype=np.float32), None]
