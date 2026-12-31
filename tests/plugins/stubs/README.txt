Minimal stand-ins for the heavy modules the example plugins import (torch,
segmentation_models_pytorch, albumentations, cv2, detectron2, onnxruntime,
PIL), so the
plugin tests run with python3, numpy and pyyaml only. They implement just
what the plugins call and record what the tests check. Fake images are files
that start with "FAKEIMG <width> <height>".
