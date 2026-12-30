# Source of the screenshot thermogram

| | |
|---|---|
| File | `cow_infrared.jpg` (464x640 JPEG, unchanged copy of the original) |
| Title | Infrared image of a cow with foot-and-mouth disease |
| Page | <https://commons.wikimedia.org/wiki/File:Infrared_image_of_a_cow_with_with_foot-and-mouth_disease.jpg> |
| Download | <https://upload.wikimedia.org/wikipedia/commons/c/c5/Infrared_image_of_a_cow_with_with_foot-and-mouth_disease.jpg> |
| Credit | USDA Agricultural Research Service, photo by Craig Packer |
| Licence | Public domain (work of the United States Department of Agriculture); attribution not required, given anyway |
| SHA-256 | `334b48bb4892b6b6d305da3671aee161dc4d08b024dee023095cd227780b5869` |
| Retrieved | 2026-12-30 |

Description on Commons: a thermography image of a cow infected with foot-and-mouth disease virus;
the red hooves show heat from the inflammation.

## Temperatures

The photo is a false-colour image without a temperature scale, so the matrix written by
`thermogram_from_image.py` is a reconstruction for illustration, not a measurement:

- Each pixel gets a position on the colour ramp of the photo: 0..0.85 along the hue from blue
  (240°) through cyan, green, yellow and orange to red (0°), then up to 1.0 as the reds darken
  towards the hottest spots (eye, ear). The white glint in the eye is set to 1.0.
- The position is mapped linearly to 12..40 °C. This puts the stall floor at about 15-18 °C, the
  stall behind the animal at about 19-21 °C, the lower legs at about 20-23 °C, the body at about
  31-35 °C and the darkest red at about 39-40 °C: plausible values for a calf in a barn, chosen
  for the screenshots, not read from the camera.
- Two 3x3 median filters remove JPEG artefacts and a Gaussian blur (sigma 1.5 px) smooths the
  field; away from the animal the stall is blurred more (sigma 6 px) so that the isotherms there
  stay readable.

The example polygons are traced from the matrix: the cow is the warm region (above 26.5 °C) around
the body plus the lower legs (above 18.5 °C) that touch it, the hooves are the blobs above 28.5 °C
at the bottom of the legs.
