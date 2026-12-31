#!/usr/bin/env python3
"""
SMP (Segmentation Models PyTorch) Plugin for PolySeg
License: MIT
Repository: https://github.com/qubvel/segmentation_models.pytorch

Supports 500+ model combinations (9 architectures × 60+ encoders × 5 tasks)
Architectures: Unet, UnetPlusPlus, MAnet, Linknet, FPN, PSPNet, DeepLabV3, DeepLabV3Plus, PAN
"""

import sys
import os
import json
import argparse
import cv2
import numpy as np
from pathlib import Path
import yaml

try:
    import torch
    from torch.utils.data import Dataset, DataLoader
    import segmentation_models_pytorch as smp
    import albumentations as A
    from albumentations.pytorch import ToTensorV2
except ImportError as e:
    message = f"Missing dependencies: {str(e)}. Run: pip install segmentation-models-pytorch albumentations"
    # stderr too: in serve mode stdout carries protocol lines only
    print(message, file=sys.stderr)
    print(json.dumps({"success": False, "error": message}))
    sys.exit(1)


def get_device():
    """Get best available device: CUDA > MPS (Apple Silicon) > CPU"""
    if torch.cuda.is_available():
        return torch.device("cuda")
    elif hasattr(torch.backends, "mps") and torch.backends.mps.is_available():
        return torch.device("mps")
    return torch.device("cpu")


def resolve_split_image(base_path, line):
    """Image path of one line of a split file (absolute, ./relative or relative)."""
    if line.startswith('./'):
        return base_path / line[2:]
    path = Path(line)
    return path if path.is_absolute() else base_path / line


def labels_to_mask(label_path, img_height, img_width, num_classes):
    """Rasterize a PolySeg label file into a multilabel mask of shape (H, W, num_classes).

    Channel c is 1 inside every polygon of class c. Polygons of classes outside
    [0, num_classes) are skipped.
    """
    channels = [np.zeros((img_height, img_width), dtype=np.uint8) for _ in range(num_classes)]

    if label_path is not None and label_path.exists():
        with open(label_path, 'r', encoding='utf-8') as f:
            for line in f:
                parts = line.strip().split()
                if len(parts) < 7:  # class_id + at least 3 points (6 coords)
                    continue

                class_id = int(parts[0])
                if not 0 <= class_id < num_classes:
                    print(f"Skipped polygon of class {class_id} in {label_path}: "
                          f"the model has {num_classes} class(es)", file=sys.stderr)
                    continue
                coords = list(map(float, parts[1:]))

                # Convert normalized coords to pixel coords
                points = [[int(coords[i] * img_width), int(coords[i + 1] * img_height)]
                          for i in range(0, len(coords) - 1, 2)]
                cv2.fillPoly(channels[class_id], [np.array(points, dtype=np.int32)], 1)

    return np.stack(channels, axis=-1)


class YOLOSegmentationDataset(Dataset):
    """Dataset that reads PolySeg labels and converts them to multilabel masks"""

    def __init__(self, data_yaml_path, num_classes, split='train', transform=None):
        self.transform = transform
        self.num_classes = num_classes

        # Parse data.yaml
        with open(data_yaml_path, 'r', encoding='utf-8') as f:
            data_config = yaml.safe_load(f)

        self.base_path = Path(data_config.get('path', Path(data_yaml_path).parent))

        # Get split file path
        split_file = data_config.get(split, f'splits/{split}.txt')
        split_path = self.base_path / split_file

        # Load image list from split file
        self.images = []
        self.labels = []

        if split_path.exists():
            with open(split_path, 'r', encoding='utf-8') as f:
                for line in f:
                    line = line.strip()
                    if line:
                        img_path = resolve_split_image(self.base_path, line)
                        if img_path.exists():
                            # Find corresponding label file
                            label_path = self.base_path / 'labels' / (img_path.stem + '.txt')
                            self.images.append(img_path)
                            self.labels.append(label_path if label_path.exists() else None)

        print(f"Loaded {len(self.images)} images for {split} split")

    def __len__(self):
        return len(self.images)

    def __getitem__(self, idx):
        # Load image
        img_path = self.images[idx]
        image = read_image(str(img_path))
        if image is None:
            raise RuntimeError(f"Could not load image: {img_path}")
        image = cv2.cvtColor(image, cv2.COLOR_BGR2RGB)
        h, w = image.shape[:2]

        mask = labels_to_mask(self.labels[idx], h, w, self.num_classes)

        # Apply transforms; ToTensorV2(transpose_mask=True) gives a (C, H, W) mask
        if self.transform:
            transformed = self.transform(image=image, mask=mask)
            image = transformed['image']
            mask = transformed['mask']

        return image, mask.float()


def get_transforms(img_size, is_train=True):
    """Get augmentation transforms"""
    if is_train:
        return A.Compose([
            A.Resize(img_size, img_size),
            A.HorizontalFlip(p=0.5),
            A.VerticalFlip(p=0.5),
            A.RandomRotate90(p=0.5),
            A.ShiftScaleRotate(shift_limit=0.1, scale_limit=0.1, rotate_limit=15, p=0.5),
            A.RandomBrightnessContrast(p=0.3),
            A.Normalize(mean=(0.485, 0.456, 0.406), std=(0.229, 0.224, 0.225)),
            ToTensorV2(transpose_mask=True),
        ])
    else:
        return A.Compose([
            A.Resize(img_size, img_size),
            A.Normalize(mean=(0.485, 0.456, 0.406), std=(0.229, 0.224, 0.225)),
            ToTensorV2(transpose_mask=True),
        ])


def load_model(architecture="Unet", encoder="resnet34", weights_path=None, classes=1):
    """Create the model and load its weights. Returns (model, device, error)."""
    if not weights_path or not Path(weights_path).exists():
        return None, None, f"Weights file not found: {weights_path}"

    device = get_device()
    try:
        model_class = getattr(smp, architecture)
        model = model_class(
            encoder_name=encoder,
            encoder_weights=None,
            in_channels=3,
            classes=classes
        )
        model.load_state_dict(torch.load(weights_path, map_location=device))
    except Exception as e:  # wrong architecture/encoder/classes for these weights
        return None, device, f"Could not load weights {weights_path}: {e}"

    model.to(device)
    model.eval()
    return model, device, None


def detect(image_path, architecture="Unet", encoder="resnet34", weights_path=None,
           conf_threshold=0.5, classes=1, img_size=512):
    """Run SMP model inference on image"""
    model, device, error = load_model(architecture, encoder, weights_path, classes)
    if error:
        return {"success": False, "error": error}
    return run_model(model, device, image_path, conf_threshold, classes, img_size)


def read_image(image_path):
    """cv2.imread that also reads paths cv2 cannot open itself (non-ASCII on Windows).

    Returns None when the file cannot be read or decoded.
    """
    try:
        data = np.fromfile(image_path, dtype=np.uint8)
    except (OSError, ValueError):
        return None
    if data.size == 0:
        return None
    return cv2.imdecode(data, cv2.IMREAD_COLOR)


def run_model(model, device, image_path, conf_threshold=0.5, classes=1, img_size=512):
    """Run a loaded model on one image"""

    # Load image
    image = read_image(image_path)
    if image is None:
        return {"success": False, "error": f"Could not load image: {image_path}"}

    h, w = image.shape[:2]
    image_rgb = cv2.cvtColor(image, cv2.COLOR_BGR2RGB)

    # Same input size and normalization as validation during training
    transform = get_transforms(img_size, is_train=False)
    transformed = transform(image=image_rgb)
    image_tensor = transformed['image'].unsqueeze(0)

    # Run inference
    with torch.no_grad():
        image_tensor = image_tensor.to(device)
        output = model(image_tensor)
        probs = torch.sigmoid(output).cpu().numpy()[0]

    # Resize probability map back to original size
    probs_resized = np.zeros((classes, h, w))
    for c in range(classes):
        probs_resized[c] = cv2.resize(probs[c], (w, h))

    # Convert to PolySeg format
    result = {
        "success": True,
        "detections": []
    }

    # Process each class channel
    for class_id in range(classes):
        prob_mask = probs_resized[class_id]

        # Threshold
        binary_mask = (prob_mask > conf_threshold).astype(np.uint8)

        # Find contours
        contours, _ = cv2.findContours(binary_mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)

        for contour in contours:
            # Filter small contours
            if cv2.contourArea(contour) < 100:
                continue

            # Simplify polygon
            epsilon = 0.005 * cv2.arcLength(contour, True)
            approx = cv2.approxPolyDP(contour, epsilon, True)

            # Get average confidence for this region
            mask_region = np.zeros_like(binary_mask)
            cv2.drawContours(mask_region, [contour], -1, 1, -1)
            confidence = float(np.mean(prob_mask[mask_region > 0]))

            # Convert to normalized coordinates
            points = []
            for point in approx:
                x, y = point[0]
                points.extend([x / w, y / h])

            if len(points) >= 6:  # At least 3 points
                result["detections"].append({
                    "class_id": class_id,
                    "confidence": confidence,
                    "points": points
                })

    return result


def class_count(data_config):
    """Number of model classes for a data.yaml: nc, or more when class ids have gaps
    (ids of deleted classes are not reused)."""
    names = data_config.get('names') or {}
    highest = max((int(i) for i in names), default=-1) if isinstance(names, dict) else -1
    return max(int(data_config.get('nc', 1)), highest + 1)


def train(dataset_path, output_path, architecture="Unet", encoder="resnet34",
          classes=None, epochs=10, batch_size=4, learning_rate=1e-4, img_size=512,
          num_workers=2):
    """Train SMP model on a PolySeg dataset (data.yaml + splits/*.txt + labels/)

    classes defaults to the class count of data.yaml. Each class gets its own output
    channel (multilabel masks, sigmoid per channel), which is what detect expects.
    """
    try:
        with open(dataset_path, 'r', encoding='utf-8') as f:
            nc = class_count(yaml.safe_load(f) or {})
    except (OSError, ValueError, TypeError, yaml.YAMLError) as e:
        return {"success": False, "error": f"Could not read {dataset_path}: {e}"}
    if classes is None:
        classes = nc
    elif classes != nc:
        return {"success": False,
                "error": f"--classes {classes} does not match the {nc} class(es) of "
                         f"{dataset_path}; set the classes setting to {nc}"}

    device = get_device()
    print(f"Using device: {device}")

    # Create datasets
    train_dataset = YOLOSegmentationDataset(
        dataset_path, classes, split='train',
        transform=get_transforms(img_size, is_train=True)
    )
    val_dataset = YOLOSegmentationDataset(
        dataset_path, classes, split='val',
        transform=get_transforms(img_size, is_train=False)
    )

    if len(train_dataset) == 0:
        return {"success": False, "error": "No training images found"}

    # Create dataloaders (num_workers 0 loads in the main process: no /dev/shm needed)
    train_loader = DataLoader(train_dataset, batch_size=batch_size, shuffle=True,
                              num_workers=num_workers)
    val_loader = None
    if len(val_dataset) > 0:
        val_loader = DataLoader(val_dataset, batch_size=batch_size, shuffle=False,
                                num_workers=num_workers)

    # Create model
    model_class = getattr(smp, architecture)
    model = model_class(
        encoder_name=encoder,
        encoder_weights='imagenet',
        in_channels=3,
        classes=classes
    )
    model.to(device)

    # Setup training
    optimizer = torch.optim.AdamW(model.parameters(), lr=learning_rate, weight_decay=1e-4)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=epochs)

    # Loss: combination of Dice and BCE
    mode = smp.losses.BINARY_MODE if classes == 1 else smp.losses.MULTILABEL_MODE
    dice_loss = smp.losses.DiceLoss(mode, from_logits=True)
    bce_loss = smp.losses.SoftBCEWithLogitsLoss()

    def criterion(pred, target):
        return 0.5 * dice_loss(pred, target) + 0.5 * bce_loss(pred, target)

    # Training loop
    best_val_loss = float('inf')
    Path(output_path).parent.mkdir(parents=True, exist_ok=True)

    for epoch in range(epochs):
        # Training
        model.train()
        train_loss = 0.0

        for batch_idx, (images, masks) in enumerate(train_loader):
            images = images.to(device)
            masks = masks.to(device)

            optimizer.zero_grad()
            outputs = model(images)
            loss = criterion(outputs, masks)
            loss.backward()
            optimizer.step()

            train_loss += loss.item()

            if batch_idx % 10 == 0:
                print(f"Epoch {epoch+1}/{epochs}, Batch {batch_idx}/{len(train_loader)}, Loss: {loss.item():.4f}")

        train_loss /= len(train_loader)

        # Validation
        val_loss = 0.0
        if val_loader:
            model.eval()
            with torch.no_grad():
                for images, masks in val_loader:
                    images = images.to(device)
                    masks = masks.to(device)
                    outputs = model(images)
                    loss = criterion(outputs, masks)
                    val_loss += loss.item()
            val_loss /= len(val_loader)

            print(f"Epoch {epoch+1}/{epochs} - Train Loss: {train_loss:.4f}, Val Loss: {val_loss:.4f}")

            # Save best model
            if val_loss < best_val_loss:
                best_val_loss = val_loss
                torch.save(model.state_dict(), output_path)
                print(f"Saved best model with val_loss: {val_loss:.4f}")
        else:
            print(f"Epoch {epoch+1}/{epochs} - Train Loss: {train_loss:.4f}")
            # Save every epoch if no validation
            torch.save(model.state_dict(), output_path)

        scheduler.step()

    # Save final model
    final_path = str(Path(output_path).parent / 'last.pt')
    torch.save(model.state_dict(), final_path)

    return {
        "success": True,
        "message": f"Training complete. Best model saved to {output_path}",
        "best_val_loss": best_val_loss if val_loader else None,
        "epochs_trained": epochs
    }


def serve(architecture, encoder, weights_path, conf_threshold, classes, img_size=512):
    """Serve mode, PolySeg protocol v1 (docs/plugins.md, "Serve Mode").

    Loads the model once, then answers JSON-line requests on stdin with
    JSON lines on stdout. Logs go to stderr. Exits on "shutdown" or EOF.
    """
    # Requests and answers are UTF-8 whatever the locale (image paths may be non-ASCII)
    sys.stdin.reconfigure(encoding="utf-8")
    # The protocol gets its own copy of stdout; fd 1 then points to stderr, so stray output of
    # libraries (Python prints and native writes alike) cannot reach the protocol channel
    sys.stdout.flush()
    protocol_out = os.fdopen(os.dup(1), "w", encoding="utf-8", newline="\n")
    os.dup2(2, 1)
    sys.stdout = sys.stderr

    def send(message):
        protocol_out.write(json.dumps(message) + "\n")
        protocol_out.flush()

    model, device, error = load_model(architecture, encoder, weights_path, classes)
    if error:
        print(f"smp plugin: {error}", file=sys.stderr)
        return 1
    send({"type": "ready", "protocol": 1, "name": "smp"})

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            request = json.loads(line)
        except ValueError:
            print(f"smp plugin: ignored request that is not JSON: {line[:200]}", file=sys.stderr)
            continue
        if not isinstance(request, dict):
            print(f"smp plugin: ignored request that is not a JSON object: {line[:200]}",
                  file=sys.stderr)
            continue
        if request.get("type") == "shutdown":
            break
        if request.get("type") != "detect":
            print(f"smp plugin: ignored request type {request.get('type')!r}", file=sys.stderr)
            continue
        try:
            result = run_model(model, device, request.get("image", ""), conf_threshold, classes,
                               img_size)
        except Exception as e:  # one bad image must not end the session
            result = {"success": False, "error": str(e)}
        if result.get("success"):
            send({"type": "result", "id": request.get("id"), "status": "success",
                  "detections": result["detections"]})
        else:
            send({"type": "result", "id": request.get("id"), "status": "error",
                  "message": result.get("error", "unknown error")})
    return 0


def multiple_of_32(value):
    """argparse type: SMP encoders need input sizes divisible by 32."""
    size = int(value)
    if size <= 0 or size % 32 != 0:
        raise argparse.ArgumentTypeError(f"must be a positive multiple of 32, got {value}")
    return size


def positive_int(value):
    """argparse type: an integer of at least 1 (e.g. a class count)."""
    try:
        number = int(value)
    except ValueError:
        raise argparse.ArgumentTypeError(f"must be an integer >= 1, got {value}") from None
    if number < 1:
        raise argparse.ArgumentTypeError(f"must be an integer >= 1, got {value}")
    return number


def build_parser():
    parser = argparse.ArgumentParser(description='SMP Plugin for PolySeg')
    parser.add_argument('action', choices=['detect', 'train', 'serve'],
                       help='Action to perform')
    parser.add_argument('--image', help='Path to input image (for detect)')
    parser.add_argument('--dataset', help='Path to data.yaml (for train)')
    parser.add_argument('--output', help='Path to save trained model')
    parser.add_argument('--architecture', default='Unet',
                       choices=['Unet', 'UnetPlusPlus', 'MAnet', 'Linknet',
                               'FPN', 'PSPNet', 'DeepLabV3', 'DeepLabV3Plus', 'PAN'],
                       help='Model architecture')
    parser.add_argument('--encoder', default='resnet34',
                       help='Encoder backbone (e.g., resnet34, efficientnet-b0, timm-mobilenetv3_large_100)')
    parser.add_argument('--weights', '--model', dest='weights', help='Path to model weights')
    parser.add_argument('--conf', type=float, default=0.5,
                       help='Confidence threshold')
    parser.add_argument('--classes', type=positive_int, default=None,
                       help='Number of classes, one output channel each '
                            '(detect/serve default: 1, train default: from data.yaml)')
    parser.add_argument('--epochs', type=int, default=10,
                       help='Training epochs')
    parser.add_argument('--batch-size', type=int, default=4,
                       help='Batch size for training')
    parser.add_argument('--lr', type=float, default=1e-4,
                       help='Learning rate')
    parser.add_argument('--img-size', type=multiple_of_32, default=512,
                       help='Model input size; detect must use the size the model was trained with')
    parser.add_argument('--num-workers', type=int, default=2,
                       help='DataLoader worker processes for training (0: none, for containers '
                            'with a small /dev/shm)')
    return parser


def fail(message):
    """Print the error reply and exit non-zero."""
    print(json.dumps({"success": False, "error": message}))
    sys.exit(1)


def main(argv=None):
    args = build_parser().parse_args(argv)

    if args.action == 'detect':
        if not args.image:
            fail("--image required for detect")

        try:
            result = detect(args.image, args.architecture, args.encoder, args.weights,
                            args.conf, 1 if args.classes is None else args.classes, args.img_size)
        except Exception as e:  # report every failure in the documented error format
            result = {"success": False, "error": str(e)}
        print(json.dumps(result, indent=2))
        if not result.get("success", False):
            sys.exit(1)

    elif args.action == 'serve':
        sys.exit(serve(args.architecture, args.encoder, args.weights, args.conf,
                       1 if args.classes is None else args.classes, args.img_size))

    elif args.action == 'train':
        if not args.dataset or not args.output:
            fail("--dataset and --output required for train")

        result = train(
            args.dataset,
            args.output,
            args.architecture,
            args.encoder,
            args.classes,
            args.epochs,
            args.batch_size,
            args.lr,
            args.img_size,
            args.num_workers
        )
        print(json.dumps(result, indent=2))
        if not result.get("success", False):
            sys.exit(1)


if __name__ == '__main__':
    main()
