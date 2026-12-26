# Compare every change on fixed scenes from the game

**Decision:** `tests/scenes.sh` renders captured game frames with the last release's shader and the current one and compares them.

- **Why:** a change could pass every test for known bugs and still alter the whole picture (issue 4).
- **Scenes:** five portraits and a moving camera, 12 frames each, at the default and the old strong look; three also with V very blurred.
- **Rule:** photo frames must be bit-identical. Live, under 0.001 % of the values may differ: hair memory is read while it is written, so even
  the same shader varies (measured: up to 0.0003 %).
- **Proof:** v1.3.1 is told apart in all 34 comparisons, and four of five tiny edits to one constant are caught.
- **Not covered:** photo against live view on a real scene. That needs all 22 frames of one photo.
