#!/usr/bin/env python3
"""
Click-to-mask plugin for PolySeg: Segment Anything models in ONNX format
Licenses: ONNX Runtime MIT, OpenCV Apache 2.0, MobileSAM weights Apache 2.0

Answers requests with a prompt (points or a box) with the outline of the object there. It runs in
serve mode only, because the image is encoded once and every click on it is then fast.

Usage:
    python sam_plugin.py serve --encoder encoder.onnx --decoder decoder.onnx

The model files are those of https://huggingface.co/Acly/MobileSAM; decoders exported with
export_onnx_model.py of Segment Anything for a ViT-T, ViT-B, ViT-L or ViT-H model have the same
inputs. The encoder takes an RGB image (height x width x 3, values 0..255) with a longer side of
1024 pixels.
"""

import argparse
import json
import os
import sys
from pathlib import Path

try:
    import cv2
    import numpy as np
    import onnxruntime
except ImportError as e:
    print(f"sam plugin: missing dependency: {e}", file=sys.stderr)
    sys.exit(1)

ENCODER_SIDE = 1024
MASK_SIDE = 256
# Points closer than this to the line between their neighbours are left out. The model computes
# masks of 256 x 256 cells, so finer steps of the outline carry no information.
MIN_TOLERANCE = 1.5
TOLERANCE_CELLS = 0.4
# Point labels of the decoder
NEGATIVE, POSITIVE, BOX_START, BOX_END, PADDING = 0, 1, 2, 3, -1


def read_image(path):
    """RGB image, 8 bits per channel; imdecode reads paths with any characters on Windows too."""
    try:
        image = cv2.imdecode(np.fromfile(path, dtype=np.uint8), cv2.IMREAD_COLOR)
    except (OSError, cv2.error):
        image = None
    if image is None:
        raise ValueError(f"Could not load image: {path}")
    return cv2.cvtColor(image, cv2.COLOR_BGR2RGB)


def prompt_arrays(prompt, width, height):
    """Points (n x 2, image pixels) and labels of a request's prompt."""
    points = []
    labels = []
    for x, y, positive in prompt.get("points", []):
        points.append((float(x) * width, float(y) * height))
        labels.append(POSITIVE if positive else NEGATIVE)
    box = prompt.get("box")
    if box:
        x0, y0, x1, y1 = (float(v) for v in box)
        points += [(min(x0, x1) * width, min(y0, y1) * height),
                   (max(x0, x1) * width, max(y0, y1) * height)]
        labels += [BOX_START, BOX_END]
    if not points:
        raise ValueError("The prompt has no points and no box")
    if not box:
        # The decoder was trained with this extra point when there is no box
        points.append((0.0, 0.0))
        labels.append(PADDING)
    points = np.array(points, dtype=np.float32)
    if not np.isfinite(points).all():
        raise ValueError("The prompt has a coordinate that is not a number")
    return points, np.array(labels, dtype=np.float32)


def largest_outline(mask, tolerance):
    """Outline (n x 2, pixel-edge coordinates) of the largest region of a boolean mask, or None.

    Holes are left out. findContours runs through pixel centres, which would make the object half
    a pixel smaller on every side; on a mask of doubled size that is a quarter.
    """
    scale = 2 if max(mask.shape) <= 4096 else 1
    big = mask.astype(np.uint8).repeat(scale, axis=0).repeat(scale, axis=1)
    contours, _ = cv2.findContours(big, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)[-2:]
    if not contours:
        return None
    contour = max(contours, key=cv2.contourArea)
    outline = cv2.approxPolyDP(contour, tolerance * scale, True).reshape(-1, 2)
    if len(outline) < 3:
        return None
    return (outline.astype(np.float64) + 0.5) / scale


class Segmenter:
    """The two parts of the model; keeps the encoding of the last image."""

    def __init__(self, encoder_path, decoder_path, threads=0):
        options = onnxruntime.SessionOptions()
        options.intra_op_num_threads = threads
        available = onnxruntime.get_available_providers()
        # A GPU is used when the installed onnxruntime package supports it
        providers = [p for p in ("CUDAExecutionProvider", "CPUExecutionProvider")
                     if p in available]
        self.encoder = onnxruntime.InferenceSession(str(encoder_path), options,
                                                    providers=providers)
        self.decoder = onnxruntime.InferenceSession(str(decoder_path), options,
                                                    providers=providers)
        self.key = None
        self.embedding = None
        self.size = (0, 0)  # width, height

    def encode(self, path):
        stat = os.stat(path)
        key = (path, stat.st_mtime_ns, stat.st_size)
        if key == self.key:
            return
        image = read_image(path)
        height, width = image.shape[:2]
        scale = ENCODER_SIDE / max(width, height)
        resized = cv2.resize(image, self.resized_size(width, height, scale),
                             interpolation=cv2.INTER_AREA if scale < 1 else cv2.INTER_LINEAR)
        name = self.encoder.get_inputs()[0].name
        self.embedding = self.encoder.run(None, {name: resized.astype(np.float32)})[0]
        self.size = (width, height)
        self.key = key

    @staticmethod
    def resized_size(width, height, scale):
        return max(1, int(width * scale + 0.5)), max(1, int(height * scale + 0.5))

    def segment(self, path, prompt):
        """Detections (none or one) for a prompt in normalized coordinates."""
        self.encode(path)
        width, height = self.size
        points, labels = prompt_arrays(prompt, width, height)
        scale = ENCODER_SIDE / max(width, height)
        resized = self.resized_size(width, height, scale)
        coords = points * np.array([resized[0] / width, resized[1] / height], dtype=np.float32)
        masks, scores = self.decoder.run(None, {
            "image_embeddings": self.embedding,
            "point_coords": coords[None],
            "point_labels": labels[None],
            "mask_input": np.zeros((1, 1, MASK_SIDE, MASK_SIDE), dtype=np.float32),
            "has_mask_input": np.zeros(1, dtype=np.float32),
            "orig_im_size": np.array([height, width], dtype=np.float32),
        })[:2]
        best = int(np.argmax(scores[0]))
        tolerance = max(MIN_TOLERANCE, TOLERANCE_CELLS * max(width, height) / MASK_SIDE)
        outline = largest_outline(masks[0, best] > 0.0, tolerance)
        if outline is None:
            return []
        normalized = np.clip(outline / np.array([width, height]), 0.0, 1.0)
        score = float(np.clip(scores[0, best], 0.0, 1.0))
        return [{"confidence": score, "points": normalized.round(6).tolist()}]


def serve(encoder, decoder, threads=0):
    """Serve mode, PolySeg protocol v1 (docs/plugins.md, "Serve Mode" and "Prompts")."""
    # Requests and answers are UTF-8 whatever the locale (image paths may be non-ASCII)
    sys.stdin.reconfigure(encoding="utf-8")
    # The protocol gets its own copy of stdout; fd 1 then points to stderr, so stray output of
    # libraries cannot reach the protocol channel
    sys.stdout.flush()
    protocol_out = os.fdopen(os.dup(1), "w", encoding="utf-8", newline="\n")
    os.dup2(2, 1)
    sys.stdout = sys.stderr

    def send(message):
        protocol_out.write(json.dumps(message) + "\n")
        protocol_out.flush()

    for path in (encoder, decoder):
        if not Path(path).is_file():
            print(f"sam plugin: model file not found: {path}", file=sys.stderr)
            return 1
    segmenter = Segmenter(encoder, decoder, threads)
    send({"type": "ready", "protocol": 1, "name": "sam", "prompts": True})

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            request = json.loads(line)
        except ValueError:
            print(f"sam plugin: ignored request that is not JSON: {line[:200]}", file=sys.stderr)
            continue
        if not isinstance(request, dict):
            print(f"sam plugin: ignored request that is not a JSON object: {line[:200]}",
                  file=sys.stderr)
            continue
        if request.get("type") == "shutdown":
            break
        if request.get("type") != "detect":
            print(f"sam plugin: ignored request type {request.get('type')!r}", file=sys.stderr)
            continue
        reply = {"type": "result", "id": request.get("id")}
        try:
            prompt = request.get("prompt")
            if not prompt:
                raise ValueError("This plugin needs clicks: use AI Tools > Click to Mask "
                                 "instead of Auto Detect")
            detections = segmenter.segment(request.get("image", ""), prompt)
            reply.update(status="success", detections=detections)
        except Exception as e:  # one bad request must not end the session
            reply.update(status="error", message=str(e))
        send(reply)
    return 0


def build_parser():
    parser = argparse.ArgumentParser(description="Segment Anything (ONNX) plugin for PolySeg")
    parser.add_argument("action", choices=["serve"], help="Action to perform")
    parser.add_argument("--encoder", required=True, help="Path to the image encoder (.onnx)")
    parser.add_argument("--decoder", required=True, help="Path to the mask decoder (.onnx)")
    parser.add_argument("--threads", type=int, default=0,
                        help="CPU threads of the model (default 0: one per core)")
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    return serve(args.encoder, args.decoder, args.threads)


if __name__ == "__main__":
    sys.exit(main())
