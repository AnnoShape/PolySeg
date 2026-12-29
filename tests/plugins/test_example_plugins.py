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
README = REPO / "README.md"

sys.path.insert(0, str(STUBS))

import segmentation_models_pytorch  # noqa: E402  (stub)
from torch.utils import data as torch_data  # noqa: E402  (stub)

# Args the plugin wizard writes for every built-in plugin (src/pluginwizard.cpp, PS-941)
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


def readme_config(section_title):
    """Args lines and settings of the "Configuration in PolySeg" block of a README section."""
    text = README.read_text(encoding="utf-8")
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
                raise AssertionError(f"README uses undefined variable {{{name}}}")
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

    def test_readme_args_parse(self):
        args, settings = readme_config("### SMP (Segmentation Models PyTorch)")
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


if __name__ == "__main__":
    unittest.main()
