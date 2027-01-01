# Batch Detection and Review

## Pending and Approved Labels

```
AI detection -> .meta (pending review) -> .txt (approved)
```

| File | Status | Training | Export | Editable |
|------|--------|----------|--------|----------|
| `.txt` | Approved | Yes | Yes | Yes |
| `.txt` (empty) | Reviewed, no objects | Yes (negative example) | Only as PNG mask | Yes |
| `.meta` | Pending | No | No | Yes, before approval |
| (none) | Not annotated | No | No | Yes |

## Workflow

1. Configure the plugin once (**AI Tools > Plugin Wizard** or the AI / Model tab).
2. **AI Tools > Batch Detect All** (`Ctrl+Shift+D`). Every image without an approved label is
   processed in the background; a non-modal progress window shows the current image and has a
   Cancel button. Results are written to `.meta` files; an image where the plugin now finds
   nothing loses its old `.meta` (a failed run keeps it). Images are assigned to splits if splits
   are enabled.
3. **AI Tools > Next Unreviewed** (`Ctrl+U`) opens the next image without an approved
   label and shows its pending detections, if there are any.
4. Check and edit the polygons, then decide:
   - **Approve & Save** (`Ctrl+Enter`): writes the `.txt` label (an empty one if no polygon is
     left) and removes the `.meta`.
   - **Reject & Clear** (`Ctrl+Backspace`): after a confirmation, removes the pending detections
     and the `.meta`, then moves on to the next image (this cannot be undone). It is enabled only
     for images with detections under review; other polygons are removed with `Del` and restored
     with `Ctrl+Z`.
5. Repeat until all images are reviewed. Only images with a `.txt` file are used for training.

Images approved while a batch runs are skipped. Disabling the plugin, or switching between serve
and one-shot mode, stops the batch before the next image.

Review tips: work in sessions of 50-100 images, use a high confidence threshold for the first pass,
and edit detections before approving rather than after.
