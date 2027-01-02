# Example Plugins

| Plugin | License | Type | Best for |
|--------|---------|------|----------|
| Detectron2 (`examples/plugins/detectron2_plugin.py`) | Apache 2.0 | Mask R-CNN family | Highest accuracy, research |
| Segment Anything (`examples/plugins/sam_plugin.py`) | Apache 2.0 (MobileSAM) | Outline of a clicked object | [Click to Mask](annotation.md#click-to-mask); works without training and without a GPU |
| SMP (`examples/plugins/smp_plugin.py`) | MIT | Segmentation Models PyTorch | Flexible experiments, in-app training |

The Plugin Wizard has built-in setups for SMP and Detectron2. The manual configurations below
work independently of the wizard.

## Detectron2

```bash
cd /path/to/your/project
mkdir -p plugin && cd plugin
python3 -m venv detectron2_venv
source detectron2_venv/bin/activate
# --no-build-isolation keeps detectron2 from creating its own build environment
pip install -r /path/to/PolySeg/examples/plugins/requirements/detectron2.txt --no-build-isolation
deactivate
cp /path/to/PolySeg/examples/plugins/detectron2_plugin.py .
```

```
Interpreter: plugin/detectron2_venv/bin/python
Script Path: plugin/detectron2_plugin.py
Detect Args: detect --image {image} --config {config} --model {model} --conf {confidence} --num-classes {classes}
Train Args:  train --data {data_yaml} --output {train_output} --config {config} --max-iter {max_iter} --batch-size {batch_size} --lr {lr} --num-workers {num_workers}
Serve Args:  serve --config {config} --model {model} --conf {confidence} --num-classes {classes}

Settings:
  config:       COCO-InstanceSegmentation/mask_rcnn_R_50_FPN_3x.yaml
  model:        models/detectron2/model_final.pth
  confidence:   0.5
  classes:      1
  train_output: models/detectron2
  max_iter:     1000
  batch_size:   2
  lr:           0.00025
  num_workers:  2
```

Training uses the train split only: PolySeg writes `data.yaml` and `splits/*.txt` before it starts
Train Args, and the plugin reads the image list of `train` and the class names and count (`nc`)
from them, with the labels from `labels/`. The model is `{train_output}/model_final.pth`; register
that path when PolySeg asks. `classes` is the highest class id + 1 (the number of project classes
unless a class was deleted); training refuses a different `--num-classes`. Detection with the
COCO-pretrained model: leave `model` empty and drop `--num-classes {classes}` from Detect Args.
That model returns COCO class ids, which PolySeg reads as project class ids (COCO 0 `person`
becomes project class 0, whatever its name), so for your own classes train or fine-tune on the
project first and keep `--num-classes {classes}` in Detect Args and Serve Args.

`config` is a path in the Detectron2 model zoo, for example:

- `COCO-InstanceSegmentation/mask_rcnn_R_50_FPN_3x.yaml`
- `COCO-InstanceSegmentation/mask_rcnn_R_101_FPN_3x.yaml`
- `COCO-InstanceSegmentation/mask_rcnn_X_101_32x8d_FPN_3x.yaml`
- `Misc/cascade_mask_rcnn_R_50_FPN_3x.yaml`

## Segment Anything (Click to Mask)

Needs about 350 MB for the Python packages and 45 MB for the model.

```bash
cd /path/to/your/project
mkdir -p plugin models/sam && cd plugin
python3 -m venv sam_venv
source sam_venv/bin/activate
pip install -r /path/to/PolySeg/examples/plugins/requirements/sam.txt
deactivate
cp /path/to/PolySeg/examples/plugins/sam_plugin.py .
cd ../models/sam
url=https://huggingface.co/Acly/MobileSAM/resolve/0d3b403339b4674a82493d5e97964dd78089ddc8
curl -fLO $url/mobile_sam_image_encoder.onnx
curl -fLO $url/sam_mask_decoder_single.onnx
sha256sum -c <<'EOF'
580f5fb648ea1062c0aabc26217aed56921985f03f0cbbd852bba81d760cc749  mobile_sam_image_encoder.onnx
93915fc7c993ab9d59ab8c9ccd3bce37f7509c81ab4150a74abd4d2abbd8570d  sam_mask_decoder_single.onnx
EOF
```

```
Interpreter: plugin/sam_venv/bin/python
Script Path: plugin/sam_plugin.py
Serve Args:  serve --encoder {encoder} --decoder {decoder}

Settings:
  encoder: models/sam/mobile_sam_image_encoder.onnx
  decoder: models/sam/sam_mask_decoder_single.onnx
```

Leave Detect Args and Train Args empty: the plugin only answers clicks (Selection Assistant > Click to Mask),
so Auto Detect and Batch Detect report an error with it. The first click on an image takes longest,
because the image is encoded then (below a second on a current CPU); the next ones reuse that.

The files are [MobileSAM](https://github.com/ChaoningZhang/MobileSAM) in ONNX format. The plugin
also accepts larger Segment Anything models: a decoder exported by `export_onnx_model.py` of
Segment Anything, and an encoder that takes the RGB image (height x width x 3, values 0..255, longer
side 1024) and normalizes and pads it itself.

## SMP (Segmentation Models PyTorch)

```bash
cd /path/to/your/project
mkdir -p plugin && cd plugin
python3 -m venv smp_venv
source smp_venv/bin/activate
pip install -r /path/to/PolySeg/examples/plugins/requirements/smp.txt
deactivate
cp /path/to/PolySeg/examples/plugins/smp_plugin.py .
```

```
Interpreter: plugin/smp_venv/bin/python
Script Path: plugin/smp_plugin.py
Detect Args: detect --image {image} --architecture {architecture} --encoder {encoder} --weights {model} --conf {confidence} --classes {classes} --img-size {img_size}
Train Args:  train --dataset {data_yaml} --output {train_output} --architecture {architecture} --encoder {encoder} --epochs {epochs} --batch-size {batch_size} --lr {lr} --img-size {img_size} --classes {classes} --num-workers {num_workers}
Serve Args:  serve --architecture {architecture} --encoder {encoder} --weights {model} --conf {confidence} --classes {classes} --img-size {img_size}

Settings:
  architecture: Unet
  encoder:      resnet34
  model:        models/smp/best.pt
  train_output: models/smp/best.pt
  confidence:   0.5
  classes:      1
  epochs:       50
  batch_size:   4
  lr:           0.0001
  img_size:     512
  num_workers:  2
```

The model has one output channel per class id and finds each class independently, so overlapping
polygons of different classes are allowed. `classes` is the highest class id + 1 (the number of
project classes unless a class was deleted); training refuses another value. Detection resizes
images to `img_size` (a multiple of 32), which must be the size the model was trained with.
Training reads `data.yaml`, the `train`/`val` split files and `labels/`; it saves the best
validation model to `train_output` and the last epoch next to it as `last.pt`. Use
`num_workers: 0` in containers with a small `/dev/shm` (Docker default 64 MB).

Architectures: Unet, UnetPlusPlus, MAnet, Linknet, FPN, PSPNet, DeepLabV3, DeepLabV3Plus, PAN.
Encoders: resnet18/34/50/101, efficientnet-b0 to b7, mobilenet_v2, timm-mobilenetv3_large_100 and
others supported by SMP.
