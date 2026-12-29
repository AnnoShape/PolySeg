#!/usr/bin/env python3
"""Checks that an example plugin's argument parser accepts a command line.

Usage: python3 -I check_plugin_args.py <plugin_script.py> <action> [arguments...]

The plugin's machine learning dependencies (torch, detectron2, OpenCV, ...) are replaced
by stub modules, so the check needs neither them nor a GPU. The script is imported, its
main() runs with the given arguments and stops right after argparse accepted them, before
any model is loaded.

Exit status: 0 when the parser accepts the arguments, 2 when it rejects them (argparse
prints the reason), 1 when the script could not be checked.
Used by tests/builtinplugins_test.cpp with the arguments the plugin wizard writes.
"""

import argparse
import importlib.abc
import importlib.machinery
import importlib.util
import sys
import types

# Top-level packages the example plugins import that are not in the standard library.
STUBBED_PACKAGES = (
    "albumentations",
    "cv2",
    "detectron2",
    "numpy",
    "PIL",
    "segmentation_models_pytorch",
    "torch",
    "yaml",
)


class Stub:
    """Any attribute, call, decorator or base class the plugins take from a stubbed module."""

    def __init__(self, *args, **kwargs):
        pass

    def __getattr__(self, name):
        if name.startswith("__"):
            raise AttributeError(name)
        return Stub()

    def __call__(self, *args, **kwargs):
        return Stub()

    def __mro_entries__(self, bases):
        return (object,)


class StubModule(types.ModuleType):
    def __getattr__(self, name):
        if name.startswith("__"):
            raise AttributeError(name)
        return Stub()


class StubFinder(importlib.abc.MetaPathFinder, importlib.abc.Loader):
    def find_spec(self, fullname, path=None, target=None):
        if fullname.split(".")[0] in STUBBED_PACKAGES:
            return importlib.machinery.ModuleSpec(fullname, self, is_package=True)
        return None

    def create_module(self, spec):
        module = StubModule(spec.name)
        module.__path__ = []
        return module

    def exec_module(self, module):
        pass


class ArgumentsAccepted(Exception):
    pass


def main():
    if len(sys.argv) < 3:
        print(__doc__, file=sys.stderr)
        return 1
    script = sys.argv[1]
    sys.meta_path.insert(0, StubFinder())

    original_parse_args = argparse.ArgumentParser.parse_args

    def parse_and_stop(parser, args=None, namespace=None):
        original_parse_args(parser, args, namespace)
        raise ArgumentsAccepted()

    argparse.ArgumentParser.parse_args = parse_and_stop

    spec = importlib.util.spec_from_file_location("plugin_under_test", script)
    plugin = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(plugin)
    if not hasattr(plugin, "main"):
        print(f"{script} has no main()", file=sys.stderr)
        return 1

    sys.argv = [script] + sys.argv[2:]
    try:
        plugin.main()
    except ArgumentsAccepted:
        return 0
    except SystemExit as exit_:
        return exit_.code if isinstance(exit_.code, int) and exit_.code != 0 else 2
    print(f"{script} did not parse its arguments", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
