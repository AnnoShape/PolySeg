# Troubleshooting

## Settings or labels are not saved

Check the permissions of the `.polyseg` file and the `labels/` folder and the free disk space.
Failed saves are reported in the status bar and the log.

## AI plugin does not run

- **Enable AI Plugin** is checked and the trust dialog was answered with **Run and trust**.
- Command or Interpreter exists (`python3` on Linux, `python` on Windows, venv path relative to the
  project).
- Script Path exists (relative to the project directory).
- All `{keys}` used in the arguments exist in Plugin Settings.

Run the command by hand from the project directory:
```bash
plugin/smp_venv/bin/python plugin/smp_plugin.py detect --image images/test.png --weights models/best.pt --conf 0.25
```

## No detections

Lower the confidence threshold (for example 0.15), and check that the model was trained for your
classes and image type.

## Split statistics show 0/0/0

The project has no images yet, or splits are disabled. Add images and reopen the settings.

## Batch Detect skips all images

Every image already has an approved `.txt` label (an empty `.txt` also counts as reviewed).

## Selection Assistant uses the grey-level fallback

The temperature file was not found or its size differs from the image. Check the base name and the
folders listed in [Thermal Data](thermal-data.md#how-temperature-data-reaches-a-project); the status
bar names the source in use.

## GPU memory or Docker problems

These come from the plugin, not from PolySeg: reduce the plugin's batch size or image size, use a
smaller model or `device: cpu`; for Docker check the volume mounts (same path as on the host),
that the container runs (`docker ps`) and GPU access (`--gpus all`).
