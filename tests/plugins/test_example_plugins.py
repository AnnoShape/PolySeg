"""Tests of the example plugins (examples/plugins/*.py) without their heavy dependencies.

The heavy modules are replaced by the stubs in tests/plugins/stubs; numpy and pyyaml are real.
Run: python3 -m unittest discover -s tests/plugins -v
"""
import contextlib
import importlib.util
import io
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
STUBS = HERE / "stubs"
REPO = HERE.parent.parent
PLUGINS = REPO / "examples" / "plugins"
PLUGIN_DOC = REPO / "docs" / "example-plugins.md"

sys.path.insert(0, str(STUBS))

import onnxruntime  # noqa: E402  (stub)
import segmentation_models_pytorch  # noqa: E402  (stub)
from detectron2 import engine  # noqa: E402  (stub)
from torch.utils import data as torch_data  # noqa: E402  (stub)

# Args the plugin wizard writes for every built-in plugin (src/pluginwizard.cpp)
WIZARD_DETECT_ARGS = "detect --image {image} --model {model} --conf 0.50"

# Variables PolySeg substitutes besides the plugin settings (src/aipluginmanager.cpp)
SYSTEM_VARS = {
    "image": "/project/images/a b.png",
    "project": "/project",
    "dataset": "/project",
    "splits": "/project/splits",
    "data_yaml": "/project/data.yaml",
    "train_count": "3",
    "val_count": "1",
    "test_count": "1",
}


def load_plugin(name):
    spec = importlib.util.spec_from_file_location(name, PLUGINS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_main(module, argv):
    """Run module.main(argv); returns (exit code, stdout)."""
    out = io.StringIO()
    code = 0
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
        try:
            module.main(argv)
        except SystemExit as e:
            code = e.code
    return code, out.getvalue()


def reply_of(out):
    """The JSON reply that ends the output (train logs progress to stdout before it)."""
    return json.loads(out[out.rindex("\n{\n") + 1:] if "\n{\n" in out else out)


def documented_config(section_title):
    """Args lines and settings of the "Configuration in PolySeg" block of an example plugin section."""
    text = PLUGIN_DOC.read_text(encoding="utf-8")
    start = text.index(section_title)
    block = text[start:text.index("```\n", text.index("Interpreter:", start))]
    args = dict(re.findall(r"^(Detect|Train|Serve) Args: +(.+)$", block, re.M))
    settings = dict(re.findall(r"^  (\w+): +(.*)$", block, re.M))
    return args, settings


def expand(template, variables):
    """Split and substitute like PolySeg (words first, then {variables} inside each word)."""
    words = shlex.split(template)
    result = []
    for word in words:
        for name in re.findall(r"\{(\w+)\}", word):
            if name not in variables:
                raise AssertionError(f"{PLUGIN_DOC.name} uses undefined variable {{{name}}}")
            word = word.replace("{" + name + "}", variables[name])
        result.append(word)
    return result


def write_fake_image(path, width, height):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(f"FAKEIMG {width} {height}\n".encode())


def make_project(root, splits, labels, names):
    """PolySeg project layout as RunTrainModel leaves it: images/, labels/, splits/, data.yaml."""
    for split, images in splits.items():
        for image in images:
            write_fake_image(root / "images" / image, 64, 48)
        (root / "splits").mkdir(parents=True, exist_ok=True)
        (root / "splits" / f"{split}.txt").write_text(
            "".join(f"{root}/images/{image}\n" for image in images), encoding="utf-8")
    (root / "labels").mkdir(parents=True, exist_ok=True)
    for stem, lines in labels.items():
        (root / "labels" / f"{stem}.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    # Same text as AIPluginManager::WriteDataYaml
    yaml_text = (f"# Dataset Configuration\npath: {root}\ntrain: splits/train.txt\n"
                 "val: splits/val.txt\ntest: splits/test.txt\n\n# Classes\nnames:\n")
    names = names if isinstance(names, dict) else dict(enumerate(names))
    yaml_text += "".join(f"  {i}: {name}\n" for i, name in names.items())
    yaml_text += f"\n# Number of classes\nnc: {len(names)}\n"
    (root / "data.yaml").write_text(yaml_text, encoding="utf-8")
    return root / "data.yaml"


LEFT_BOX = "0 0.1 0.1 0.4 0.1 0.4 0.9 0.1 0.9"
RIGHT_BOX = "1 0.6 0.1 0.9 0.1 0.9 0.9 0.6 0.9"


def serve_session(script, args, requests):
    """Run a plugin in serve mode with the stubs; returns (exit code, reply lines)."""
    env = dict(os.environ, PYTHONPATH=os.pathsep.join(
        [str(STUBS)] + [p for p in os.environ.get("PYTHONPATH", "").split(os.pathsep) if p]))
    proc = subprocess.run(
        [sys.executable, str(PLUGINS / script), "serve"] + args,
        input="".join(json.dumps(r) + "\n" for r in requests),
        capture_output=True, text=True, env=env, timeout=60)
    return proc.returncode, [json.loads(line) for line in proc.stdout.splitlines() if line]


class SmpPluginTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.smp = load_plugin("smp_plugin")

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        segmentation_models_pytorch.models.clear()
        torch_data.created.clear()

    def tearDown(self):
        self.tmp.cleanup()

    def parse(self, template, variables):
        return self.smp.build_parser().parse_args(expand(template, variables))

    def test_documented_args_parse(self):
        args, settings = documented_config("## SMP (Segmentation Models PyTorch)")
        self.assertEqual(set(args), {"Detect", "Train", "Serve"})
        variables = {**settings, **SYSTEM_VARS}
        detect = self.parse(args["Detect"], variables)
        self.assertEqual((detect.action, detect.image, detect.weights, detect.img_size),
                         ("detect", SYSTEM_VARS["image"], "models/smp/best.pt", 512))
        train = self.parse(args["Train"], variables)
        self.assertEqual((train.dataset, train.output, train.num_workers),
                         ("/project/data.yaml", "models/smp/best.pt", 2))
        self.assertEqual(self.parse(args["Serve"], variables).action, "serve")

    def test_wizard_detect_args_parse(self):
        args = self.parse(WIZARD_DETECT_ARGS, {"image": "x.png", "model": "m.pt"})
        self.assertEqual((args.weights, args.conf), ("m.pt", 0.5))

    def test_img_size_must_be_multiple_of_32(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as ctx:
            self.smp.build_parser().parse_args(["detect", "--img-size", "500"])
        self.assertEqual(ctx.exception.code, 2)

    def test_classes_must_be_at_least_one(self):
        for value in ("0", "-1", "two"):
            with self.subTest(value=value), contextlib.redirect_stderr(io.StringIO()) as err, \
                    self.assertRaises(SystemExit) as ctx:
                self.smp.build_parser().parse_args(["detect", "--classes", value])
            self.assertEqual(ctx.exception.code, 2)
            self.assertIn("--classes: must be an integer >= 1", err.getvalue())
        self.assertEqual(self.smp.build_parser().parse_args(["detect", "--classes", "3"]).classes, 3)

    def write_labels(self, *lines):
        path = self.root / "a.txt"
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        return path

    def test_mask_one_class(self):
        mask = self.smp.labels_to_mask(self.write_labels(LEFT_BOX), 20, 40, 1)
        self.assertEqual(mask.shape, (20, 40, 1))
        self.assertEqual(mask[10, 10, 0], 1)
        self.assertEqual(mask[10, 30, 0], 0)
        self.assertEqual(set(np.unique(mask)), {0, 1})

    def test_mask_two_classes_one_channel_each(self):
        labels = self.write_labels(LEFT_BOX, RIGHT_BOX, "5 0.4 0.4 0.6 0.4 0.5 0.6")
        with contextlib.redirect_stderr(io.StringIO()):
            mask = self.smp.labels_to_mask(labels, 20, 40, 2)
        self.assertEqual(mask.shape, (20, 40, 2))
        self.assertEqual(tuple(mask[10, 10]), (1, 0))
        self.assertEqual(tuple(mask[10, 30]), (0, 1))
        self.assertEqual(tuple(mask[10, 20]), (0, 0))  # class 5 does not exist: skipped

    def test_mask_without_label_file_is_empty(self):
        mask = self.smp.labels_to_mask(None, 4, 6, 2)
        self.assertEqual(mask.shape, (4, 6, 2))
        self.assertFalse(mask.any())

    def project(self, names=("leg", "foot")):
        return make_project(self.root, {"train": ["a.png", "b.png"], "val": ["c.png"],
                                        "test": ["d.png"]},
                            {"a": [LEFT_BOX, RIGHT_BOX], "b": [LEFT_BOX], "c": [RIGHT_BOX]},
                            names)

    def test_train_two_classes(self):
        data_yaml = self.project()
        output = self.root / "models" / "best.pt"
        code, out = run_main(self.smp, ["train", "--dataset", str(data_yaml), "--output",
                                        str(output), "--epochs", "1", "--img-size", "64",
                                        "--num-workers", "0"])
        self.assertEqual(code, 0, out)
        self.assertTrue(reply_of(out)["success"])
        self.assertTrue(output.exists())
        self.assertEqual(segmentation_models_pytorch.models[0].classes, 2)  # nc of data.yaml
        self.assertEqual([c["num_workers"] for c in torch_data.created], [0, 0])
        self.assertEqual(segmentation_models_pytorch.models[0].inputs[0], (2, 3, 64, 64))

    def test_train_refuses_classes_other_than_nc(self):
        data_yaml = self.project()
        code, out = run_main(self.smp, ["train", "--dataset", str(data_yaml), "--output",
                                        str(self.root / "best.pt"), "--classes", "1"])
        self.assertEqual(code, 1)
        reply = reply_of(out)
        self.assertFalse(reply["success"])
        self.assertIn("2 class(es)", reply["error"])

    def test_class_count_covers_highest_class_id(self):
        # Ids of deleted classes are not reused: classes 0 and 2 need three channels
        self.assertEqual(self.smp.class_count({"nc": 2, "names": {0: "a", 2: "b"}}), 3)
        self.assertEqual(self.smp.class_count({"nc": 2, "names": {0: "a", 1: "b"}}), 2)

    def test_detect_uses_img_size(self):
        weights = self.root / "best.pt"
        weights.write_bytes(b"w")
        write_fake_image(self.root / "img.png", 100, 80)
        code, out = run_main(self.smp, ["detect", "--image", str(self.root / "img.png"),
                                        "--weights", str(weights), "--classes", "2",
                                        "--img-size", "256"])
        self.assertEqual(code, 0, out)
        reply = json.loads(out)
        self.assertTrue(reply["success"])
        self.assertEqual(segmentation_models_pytorch.models[0].inputs, [(1, 3, 256, 256)])
        self.assertEqual(sorted(d["class_id"] for d in reply["detections"]), [0, 1])
        for detection in reply["detections"]:
            self.assertTrue(all(0.0 <= v <= 1.0 for v in detection["points"]))

    def test_detect_missing_weights_fails(self):
        write_fake_image(self.root / "img.png", 10, 10)
        code, out = run_main(self.smp, ["detect", "--image", str(self.root / "img.png"),
                                        "--weights", str(self.root / "missing.pt")])
        self.assertEqual(code, 1)
        reply = json.loads(out)
        self.assertFalse(reply["success"])
        self.assertIn("Weights file not found", reply["error"])

    def test_detect_unreadable_image_fails(self):
        weights = self.root / "best.pt"
        weights.write_bytes(b"w")
        code, out = run_main(self.smp, ["detect", "--image", str(self.root / "none.png"),
                                        "--weights", str(weights)])
        self.assertEqual(code, 1)
        self.assertIn("Could not load image", json.loads(out)["error"])

    def test_serve(self):
        weights = self.root / "best.pt"
        weights.write_bytes(b"w")
        write_fake_image(self.root / "img.png", 64, 64)
        code, replies = serve_session(
            "smp_plugin.py", ["--weights", str(weights), "--img-size", "64"],
            [{"type": "detect", "id": "1", "image": str(self.root / "img.png")},
             {"type": "detect", "id": "2", "image": str(self.root / "none.png")},
             {"type": "shutdown"}])
        self.assertEqual(code, 0)
        self.assertEqual(replies[0], {"type": "ready", "protocol": 1, "name": "smp"})
        self.assertEqual((replies[1]["id"], replies[1]["status"]), ("1", "success"))
        self.assertEqual(len(replies[1]["detections"]), 1)
        self.assertEqual((replies[2]["id"], replies[2]["status"]), ("2", "error"))
        self.assertEqual(len(replies), 3)

    def test_serve_missing_weights_exits_nonzero(self):
        code, replies = serve_session("smp_plugin.py",
                                      ["--weights", str(self.root / "missing.pt")], [])
        self.assertEqual(code, 1)
        self.assertEqual(replies, [])


class SamPluginTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sam = load_plugin("sam_plugin")

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.image = self.root / "img.png"
        write_fake_image(self.image, 512, 256)
        onnxruntime.sessions.clear()

    def tearDown(self):
        self.tmp.cleanup()

    def segment(self, segmenter, prompt):
        detections = segmenter.segment(str(self.image), prompt)
        if not detections:
            return None
        points = np.array(detections[0]["points"]) * [512, 256]
        return [*points.min(axis=0), *points.max(axis=0)]

    def test_documented_args(self):
        args, settings = documented_config("## Segment Anything")
        parsed = self.sam.build_parser().parse_args(
            expand(args["Serve"], {**SYSTEM_VARS, **settings}))
        self.assertEqual(parsed.action, "serve")
        self.assertTrue(parsed.encoder.endswith("mobile_sam_image_encoder.onnx"))
        self.assertTrue(parsed.decoder.endswith("sam_mask_decoder_single.onnx"))

    def test_outline_is_in_image_coordinates(self):
        segmenter = self.sam.Segmenter("e", "d")
        np.testing.assert_allclose(
            self.segment(segmenter, {"points": [[0.5, 0.5, 1]]}), [231, 115.5, 281, 140.5],
            atol=1.0)
        np.testing.assert_allclose(  # corners in any order
            self.segment(segmenter, {"box": [0.75, 0.75, 0.25, 0.5]}), [128, 128, 384, 192],
            atol=0.5)
        self.assertIsNone(self.segment(segmenter, {"points": [[0, 0, 1]]}))
        encoder, decoder = onnxruntime.sessions
        self.assertEqual(len(encoder.feeds), 1)  # one image, encoded once
        self.assertEqual(encoder.feeds[0]["input_image"].shape, (512, 1024, 3))
        # The extra point only without a box
        self.assertEqual(decoder.feeds[0]["point_labels"].tolist(), [[1, -1]])
        self.assertEqual(decoder.feeds[1]["point_labels"].tolist(), [[2, 3]])

    def test_changed_image_is_encoded_again(self):
        segmenter = self.sam.Segmenter("e", "d")
        self.segment(segmenter, {"points": [[0.5, 0.5, 1]]})
        write_fake_image(self.image, 1024, 1024)
        self.segment(segmenter, {"points": [[0.5, 0.5, 1]]})
        self.assertEqual(len(onnxruntime.sessions[0].feeds), 2)

    def test_bad_prompts(self):
        for prompt in ({}, {"points": []}, {"points": [[float("nan"), 0, 1]]}):
            with self.assertRaises(ValueError):
                self.sam.prompt_arrays(prompt, 10, 10)

    def test_serve(self):
        for name in ("e.onnx", "d.onnx"):
            (self.root / name).write_bytes(b"m")
        args = ["--encoder", str(self.root / "e.onnx"), "--decoder", str(self.root / "d.onnx")]
        prompt = {"points": [[0.5, 0.5, 1]]}
        code, replies = serve_session("sam_plugin.py", args, [
            {"type": "detect", "id": "1", "image": str(self.image), "prompt": prompt},
            {"type": "detect", "id": "2", "image": str(self.image)},
            {"type": "detect", "id": "3", "image": str(self.root / "no.png"), "prompt": prompt},
            {"type": "news"},
            {"type": "shutdown"}])
        self.assertEqual(code, 0)
        self.assertEqual(replies[0],
                         {"type": "ready", "protocol": 1, "name": "sam", "prompts": True})
        self.assertEqual([r["status"] for r in replies[1:]], ["success", "error", "error"])
        self.assertEqual(replies[1]["detections"][0]["confidence"], 1.0)
        self.assertIn("Click to Mask", replies[2]["message"])

    def test_missing_model_exits_nonzero(self):
        self.assertEqual(serve_session("sam_plugin.py", ["--encoder", "no", "--decoder", "no"], []),
                         (1, []))


class Detectron2PluginTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.d2 = load_plugin("detectron2_plugin")

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        engine.trainers.clear()

    def tearDown(self):
        self.tmp.cleanup()

    def parse(self, template, variables):
        return self.d2.build_parser().parse_args(expand(template, variables))

    def test_documented_args_parse(self):
        args, settings = documented_config("## Detectron2")
        self.assertEqual(set(args), {"Detect", "Train", "Serve"})
        variables = {**settings, **SYSTEM_VARS}
        detect = self.parse(args["Detect"], variables)
        self.assertEqual((detect.model, detect.num_classes),
                         ("models/detectron2/model_final.pth", 1))
        train = self.parse(args["Train"], variables)
        self.assertEqual((train.data, train.output, train.num_workers),
                         ("/project/data.yaml", "models/detectron2", 2))
        self.assertEqual(self.parse(args["Serve"], variables).action, "serve")

    def test_wizard_detect_args_parse(self):
        args = self.parse(WIZARD_DETECT_ARGS, {"image": "x.png", "model": "m.pth"})
        self.assertEqual((args.model, args.conf), ("m.pth", 0.5))

    def project(self):
        return make_project(self.root, {"train": ["a.png", "b.png"], "val": ["c.png"],
                                        "test": ["d.png"]},
                            {"a": [LEFT_BOX, RIGHT_BOX], "b": [], "c": [LEFT_BOX],
                             "d": [LEFT_BOX]},
                            ["leg", "foot"])

    def test_train_reads_train_split_only(self):
        data_yaml = self.project()
        output = self.root / "out"
        code, out = run_main(self.d2, ["train", "--data", str(data_yaml), "--output",
                                       str(output), "--num-workers", "0"])
        self.assertEqual(code, 0, out)
        reply = reply_of(out)
        self.assertTrue(reply["success"])
        self.assertEqual(reply["model_path"], str(output / "model_final.pth"))
        trainer = engine.trainers[0]
        # b has no polygons, c and d are val/test images
        self.assertEqual([Path(r["file_name"]).name for r in trainer.records], ["a.png"])
        self.assertEqual([a["category_id"] for a in trainer.records[0]["annotations"]], [0, 1])
        np.testing.assert_allclose(trainer.records[0]["annotations"][0]["bbox"],
                                   [6.4, 4.8, 25.6, 43.2])
        self.assertEqual(trainer.cfg.MODEL.ROI_HEADS.NUM_CLASSES, 2)
        self.assertEqual(trainer.cfg.DATALOADER.NUM_WORKERS, 0)
        self.assertEqual(self.d2.MetadataCatalog.get("polyseg_train").thing_classes,
                         ["leg", "foot"])

    def test_train_class_id_gap(self):
        data_yaml = make_project(self.root, {"train": ["a.png"]}, {"a": [RIGHT_BOX]},
                                 {0: "leg", 2: "foot"})
        code, out = run_main(self.d2, ["train", "--data", str(data_yaml), "--output",
                                       str(self.root / "out")])
        self.assertEqual(code, 0, out)
        self.assertEqual(engine.trainers[0].cfg.MODEL.ROI_HEADS.NUM_CLASSES, 3)
        self.assertEqual(self.d2.MetadataCatalog.get("polyseg_train").thing_classes,
                         ["leg", "class_1", "foot"])

    def test_train_refuses_num_classes_other_than_nc(self):
        data_yaml = self.project()
        code, out = run_main(self.d2, ["train", "--data", str(data_yaml), "--output",
                                       str(self.root / "out"), "--num-classes", "1"])
        self.assertEqual(code, 1)
        self.assertIn("2 class(es)", reply_of(out)["error"])

    def test_train_without_labeled_train_images_fails(self):
        data_yaml = make_project(self.root, {"train": ["a.png"]}, {}, ["leg"])
        code, out = run_main(self.d2, ["train", "--data", str(data_yaml), "--output",
                                       str(self.root / "out")])
        self.assertEqual(code, 1)
        self.assertFalse(reply_of(out)["success"])
        self.assertEqual(engine.trainers, [])

    def test_detect(self):
        weights = self.root / "model_final.pth"
        weights.write_bytes(b"w")
        write_fake_image(self.root / "img.png", 40, 20)
        code, out = run_main(self.d2, ["detect", "--image", str(self.root / "img.png"),
                                       "--model", str(weights), "--num-classes", "1"])
        self.assertEqual(code, 0, out)
        detections = json.loads(out)["detections"]
        self.assertEqual([(d["class_id"], d["confidence"]) for d in detections], [(0, 0.9)])

    def test_detect_model_load_failure_fails(self):
        weights = self.root / "broken.pth"
        weights.write_bytes(b"w")
        write_fake_image(self.root / "img.png", 10, 10)
        code, out = run_main(self.d2, ["detect", "--image", str(self.root / "img.png"),
                                       "--model", str(weights)])
        self.assertEqual(code, 1)
        reply = json.loads(out)
        self.assertFalse(reply["success"])
        self.assertIn("not compatible", reply["error"])

    def test_detect_missing_weights_fails(self):
        code, out = run_main(self.d2, ["detect", "--image", "x.png", "--model",
                                       str(self.root / "missing.pth")])
        self.assertEqual(code, 1)
        self.assertIn("Weights file not found", json.loads(out)["error"])

    def test_detect_unreadable_image_fails(self):
        code, out = run_main(self.d2, ["detect", "--image", str(self.root / "none.png")])
        self.assertEqual(code, 1)
        self.assertIn("Could not load image", json.loads(out)["error"])

    def test_serve(self):
        write_fake_image(self.root / "img.png", 40, 20)
        code, replies = serve_session(
            "detectron2_plugin.py", [],
            [{"type": "detect", "id": "a", "image": str(self.root / "img.png")},
             {"type": "detect", "id": "b", "image": str(self.root / "none.png")}])  # then EOF
        self.assertEqual(code, 0)
        self.assertEqual(replies[0], {"type": "ready", "protocol": 1, "name": "detectron2"})
        self.assertEqual((replies[1]["id"], replies[1]["status"]), ("a", "success"))
        self.assertEqual((replies[2]["id"], replies[2]["status"]), ("b", "error"))

    def test_serve_model_load_failure_exits_nonzero(self):
        weights = self.root / "broken.pth"
        weights.write_bytes(b"w")
        code, replies = serve_session("detectron2_plugin.py", ["--model", str(weights)], [])
        self.assertEqual(code, 1)
        self.assertEqual(replies, [])


if __name__ == "__main__":
    unittest.main()
