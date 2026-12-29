"""Stub of detectron2.config: a config node that creates sub-nodes on access."""


class CfgNode:
    def __getattr__(self, name):
        if name.startswith("__"):
            raise AttributeError(name)
        node = CfgNode()
        setattr(self, name, node)
        return node

    def merge_from_file(self, path):
        self.merged_file = path


def get_cfg():
    return CfgNode()
