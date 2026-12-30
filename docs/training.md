# Training

**AI Tools > Train Model** runs the plugin's Train Args:

1. Writes the split lists to `splits/` (see
   [Training Dataset Files](#training-dataset-files-datayaml)).
2. Writes `data.yaml` (project path, split files, class ids and names, number of classes).
3. Asks for confirmation, then removes `images.cache`, `train.cache`, `val.cache` and `test.cache`
   from the project folder, so that the trainer reads the labels again.
4. Starts the training command with its [variables](plugins.md#variable-substitution) replaced, for
   example `train --dataset {data_yaml} --output {train_output} --epochs {epochs}`.

Training runs in the background; **AI Tools > Stop Training** ends it. The output goes to
`tmp/training_output.log` and `tmp/training_error.log` in the project folder.

When training has finished, PolySeg asks whether to register the model. The list in **AI / Model >
Model Versions** keeps track of what was trained on which data.

## Training Dataset Files (data.yaml)

Train Model (re)writes these files before the plugin starts; Train Args usually pass
`{data_yaml}` (or `{project}/data.yaml`):

- **Refresh:** `images/` and the label files are scanned again, so images labeled or deleted since
  the project was opened are taken into account. The current image is saved first.
- **`splits/train.txt`, `val.txt`, `test.txt`:** one absolute image path per line, only images that
  exist and have a label file (`labels/<name>.txt`). With splits enabled each image goes to its
  assigned split. With splits disabled all labeled images go to `train.txt` and `val.txt`/`test.txt`
  are empty. `{train_count}`, `{val_count}` and `{test_count}` are the numbers of lines written.
- **`data.yaml`:** the project `path`, the split files, `names` and `nc`. Names and the path
  are double-quoted YAML strings, so any class name (`:`, `#`, quotes, leading `-`, non-ASCII) is
  read back unchanged. Some trainers stop on an empty validation set, so when `val.txt` is
  empty (for example with splits disabled) `val:` points at `splits/train.txt`; when `test.txt` is
  empty the `test:` entry is left out.
- **Class ids:** label files keep the project's class ids, which have gaps after a class was removed
  (ids are never reused). `nc` is the highest class id + 1, and `names` has an entry for every id
  from 0 to `nc - 1`; an id without a class is named `_unused_<id>`:

```yaml
names:
  0: "leg"
  1: "_unused_1"
  2: "foot"

nc: 3
```
