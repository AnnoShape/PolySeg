# AI Plugin System

## Architecture

```
PolySeg (C++/Qt)  <-- subprocess, JSON over stdin/stdout -->  Plugin (Python or any executable)
```

- **Framework agnostic**: PyTorch, TensorFlow, ONNX, classical C++ algorithms.
- **No AI dependencies in PolySeg**: it does not link to any AI library.
- **Flexible deployment**: native Python, virtualenv, conda, Docker, compiled binaries.

The fields are described in [Plugin Configuration](settings.md#plugin-configuration). The **Plugin
Wizard** (AI Tools) fills them for the [example plugins](example-plugins.md); it can create a
virtual environment and download packages and model weights, which needs a network connection.

## Deployment Examples

| Environment | Interpreter | Command | Script Path |
|-------------|-------------|---------|-------------|
| Native Python | | `python3` | `plugins/script.py` |
| Virtual env | `venv/bin/python` | | `plugins/script.py` |
| Conda | | `conda run -n env_name python` | `plugins/script.py` |
| Poetry | | `poetry run python` | `plugins/script.py` |
| Pipenv | | `pipenv run python` | `plugins/script.py` |
| Docker | | `docker exec -i ai_container python` | `plugins/script.py` |

For Docker, Script Path must exist on the host (it is checked before the plugin runs) and is passed
as an absolute path, so mount the project directory into the container at the same path.

## One-Shot Mode

PolySeg starts the plugin once per image:

```bash
python3 plugins/model_plugin.py detect --image /path/to/image.png --model models/model.pt --conf 0.25
```

The plugin prints one JSON object to stdout.

**Success:**
```json
{
  "status": "success",
  "detections": [
    {
      "class": "person",
      "confidence": 0.89,
      "points": [[0.1, 0.2], [0.15, 0.18], [0.2, 0.22]]
    }
  ]
}
```

**Error:**
```json
{"status": "error", "message": "Model not found: model.pt"}
```
`{"success": false, "error": "..."}` is accepted as the same error reply. The plugin's message is
shown as the error, also when the plugin exits with a non-zero code; without an error reply a
non-zero exit code or a crash is the error.

**Channels:** PolySeg reads stdout and stderr separately and parses stdout only. Logs, progress
and library warnings belong on stderr: it is written to the PolySeg log, and its last 20 lines
(at most 2000 characters) are added to the error message when detection fails.
If stdout is not a single JSON object, PolySeg takes the first complete JSON object on it that
has a `detections`, `success` or `status` field; text before and after it, braces in log lines
included, is ignored.

**Class of a detection** (same rule for auto-detect and batch detect):
- A non-empty `class` (name) is the class: the project class with exactly that name, or a new
  class with that name. `class_id` is then ignored, so a named detection is never relabelled.
- Without a name, an optional `class_id` is the project class id (the id used in label files,
  not the position in the class list). It is a non-negative whole number, given as a JSON number
  (`1`) or a string of digits (`"1"`); any other value counts as no id. An unknown id gives the
  class `Class_<id>`, no id at all the class `Unnamed` (created once).

**Coordinates** are normalized to `[0, 1]` (`x = pixel_x / image_width`) with the pixel-edge
convention of the [Label Format](label-format.md). Values are kept as floats. Values
outside `[0, 1]` are clamped, non-finite points are dropped, and a detection is skipped when a
coordinate lies beyond `2^20` pixels, when it has no area after clamping or when fewer than 3 valid
points remain. Output containing `NaN` or `Infinity` is not valid JSON and is rejected as a whole.

## Serve Mode

In serve mode the plugin starts once, loads its model and answers one request after another. The
one-shot mode stays available for plugins without serve mode.

**Configuration** (plugin section of the project file):
- `serve_args`: arguments for serve mode, with the same `{placeholders}` as `detect_args` except
  `{image}`. Empty: the plugin has no serve mode.
- `startup_timeout_s` (default 120): time from start until the `ready` line.
- `image_timeout_s` (default 30): time for one image (also the per-image timeout of a one-shot
  batch; a one-shot detection of the shown image has a fixed limit of 30 s).

Changing the plugin configuration or settings restarts the serve process before the next request.
`serve_args` is part of the trusted fingerprint.

**Transport (protocol version 1):** UTF-8, one JSON object per line, each terminated by `\n`.
- stdin: requests from PolySeg.
- stdout: protocol lines only. A line that is not a JSON object is ignored and logged; a line
  longer than 16 MiB is a protocol error and the plugin is killed.
- stderr: free-text logs, shown in the plugin log; the last lines are included in error messages.
- Requests are sequential. The `id` is echoed, so a late answer (for example after a timeout
  restart) is detected and ignored.
- Unknown message types and unknown fields are ignored.

**Messages:**

1. Plugin, once, after the model is loaded (`classes` is optional):
   ```json
   {"type": "ready", "protocol": 1, "name": "smp", "classes": ["person"]}
   ```
   A `protocol` other than `1` is refused.
2. PolySeg, one request per image (`image` is an absolute path; `width` and `height` are
   informative):
   ```json
   {"type": "detect", "id": "7", "image": "/abs/path/img.png", "width": 640, "height": 480}
   ```
3. Plugin, the result. Detections are as in the one-shot output:
   ```json
   {"type": "result", "id": "7", "status": "success", "detections": [...]}
   ```
   An error for one image does not end the session:
   ```json
   {"type": "result", "id": "7", "status": "error", "message": "cannot read image"}
   ```
4. PolySeg, when it no longer needs the plugin:
   ```json
   {"type": "shutdown"}
   ```
   The plugin exits with code 0. It must also exit when stdin reaches end of file.

Settings such as the model path and confidence are fixed when the plugin starts (through the
placeholders of its serve arguments); requests carry only `id`, `image`, `width`, `height` and, for
Click to Mask, `prompt`.

**Prompts** (optional): a plugin that can outline one marked object says so in its first message, and
then also gets requests with a `prompt`:

```json
{"type": "ready", "protocol": 1, "name": "sam", "prompts": true}
{"type": "detect", "id": "8", "image": "/abs/path/img.png", "width": 640, "height": 480,
 "prompt": {"points": [[0.41, 0.52, 1], [0.60, 0.48, 0]], "box": [0.3, 0.2, 0.7, 0.9]}}
```

(The request is one line; it is wrapped here.) A point is `[x, y, include]`: `1` lies on the object,
`0` does not belong to it. The box is `[left, top, right, bottom]`. All coordinates are normalized;
`points` or `box` may be missing, never both. The answer is a usual result, of which PolySeg takes the
first detection and only its `points`. A plugin without `"prompts": true` never gets a prompt.

**PolySeg behaviour:**
- No `ready` line within the startup timeout, or the plugin exits before it: serve mode fails and
  the error is shown with the end of the plugin's stderr. There is no silent fallback to one-shot.
- No result within the image timeout, or the plugin dies: the image is marked as failed and the
  plugin is killed. A batch continues with the next image and restarts the plugin; three failed
  images in a row stop the batch.
- Stopping (also on cancel): PolySeg sends `shutdown`, closes stdin, waits 2 s (so a GPU plugin
  can free its memory) and then kills the plugin.
- The serve process is stopped when serve mode is no longer configured, when another project is
  opened and when the main window is closed.

## Variable Substitution

| Variable | Description | Example |
|----------|-------------|---------|
| `{image}` | Image to detect on (one-shot mode only) | `/path/to/project/images/photo.png` |
| `{project}` | Project directory | `/path/to/project` |
| `{dataset}` | Same as `{project}` (training only) | `/path/to/project` |
| `{splits}` | Splits directory (training only) | `/path/to/project/splits` |
| `{data_yaml}` | [Dataset description](training.md#training-dataset-files-datayaml) (training only) | `/path/to/project/data.yaml` |
| `{train_count}`, `{val_count}`, `{test_count}` | Images per split (training only) | `142` |
| `{key}` | Any Plugin Setting | value from Plugin Settings |

## Writing a Plugin

A plugin must accept its arguments on the command line, print one JSON object to stdout (serve
mode: JSON lines), use normalized coordinates and report errors as `status: error`. Minimal
one-shot example:

```python
#!/usr/bin/env python3
import json
import sys

def detect(image_path):
    detections = [
        {"class": "person", "confidence": 0.89,
         "points": [[0.1, 0.2], [0.15, 0.18], [0.2, 0.22]]}
    ]
    print(json.dumps({"status": "success", "detections": detections}))

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(json.dumps({"status": "error", "message": "No image provided"}))
        sys.exit(1)
    detect(sys.argv[1])
```

Any executable works: Python, shell scripts, Node.js or compiled programs.

## Plugin Licensing

PolySeg does not impose a license on plugins; they run as separate processes. Some AI frameworks
have restrictive licenses (for example AGPL-3.0 or GPL-3.0); keep such plugin code separate from
PolySeg. MIT and Apache 2.0 plugins can be integrated freely.
