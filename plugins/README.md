# Custom Plugins Directory

This directory is for your personal plugins. Everything here except this file and
`.gitignore` is ignored by git.

## Quick Start

1. Copy an example plugin:
   ```bash
   cp ../examples/plugins/smp_plugin.py ./my_custom_plugin.py
   ```
2. Edit the detection and model loading code. Keep the JSON reply format described in
   [One-Shot Mode](../docs/plugins.md#one-shot-mode).
3. Configure it in PolySeg: **AI Tools > Plugin Wizard...** or **File > Project Settings...**
   (AI / Model tab). Set **Script Path** to the absolute path of `my_custom_plugin.py`; a
   relative path is resolved against the project directory, not this one.

## Example Plugins

[`../examples/plugins/`](../examples/plugins/) contains:

- [`detectron2_plugin.py`](../examples/plugins/detectron2_plugin.py) - Detectron2 Mask R-CNN
- [`smp_plugin.py`](../examples/plugins/smp_plugin.py) - Segmentation Models PyTorch
- [`requirements/`](../examples/plugins/requirements/) - pip requirements for both

## Documentation

The plugin protocol (command line, JSON reply, serve mode, variables) is documented in the
[manual](../docs/README.md):

- [AI Plugin System](../docs/plugins.md)
- [Available Plugins](../docs/example-plugins.md)
- [Writing a Plugin](../docs/plugins.md#writing-a-plugin)

## License

Your plugins can use any license. PolySeg runs them as separate processes, see
[Plugin Licensing](../docs/plugins.md#plugin-licensing).
