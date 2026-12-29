"""Stub of detectron2.data: in-memory catalogs."""
import types


class DatasetCatalog:
    _datasets = {}

    @classmethod
    def list(cls):
        return list(cls._datasets)

    @classmethod
    def register(cls, name, func):
        cls._datasets[name] = func

    @classmethod
    def remove(cls, name):
        del cls._datasets[name]

    @classmethod
    def get(cls, name):
        return cls._datasets[name]()


class _Metadata(types.SimpleNamespace):
    def set(self, **kwargs):
        self.__dict__.update(kwargs)


class MetadataCatalog:
    _metadata = {}

    @classmethod
    def get(cls, name):
        return cls._metadata.setdefault(name, _Metadata())

    @classmethod
    def remove(cls, name):
        cls._metadata.pop(name, None)
