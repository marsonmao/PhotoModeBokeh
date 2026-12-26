# Compare every change on fixed scenes from the game

**Decision:** `tests/scenes.sh` renders captured game frames with the last release's shader and the current one and compares the pictures.

- **Why:** the other tests check known bugs on drawn scenes. A change could pass all of them and still alter the whole picture (issue 4).
- **Scenes:** five portraits and one moving camera, 12 frames each. Three of them again with the focus far behind V, so V is very blurred.
  Each at the default look and at the old strong one.
- **Rule:** photo frames must be bit-identical. The live view may differ in under 0.001 % of the values: hair memory is read while it is
  written, so two runs of the same shader are never quite equal (measured: up to 0.0003 %).
- **Proof that it notices:** four of five tiny edits to one constant are caught; the fifth changes less than the noise in the scenes tried.
  v1.3.1 is told apart in all 34 comparisons.
- **Not covered:** photo and live view against each other on a real scene. That needs a capture of all 22 frames of one photo.
