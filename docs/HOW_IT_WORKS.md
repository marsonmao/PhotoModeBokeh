# How it works

**Swapping the blur.** The plugin hooks Direct3D 12 pipeline creation and recognises the game's depth-of-field passes by
their shader hash. For each one it builds a twin with the same inputs and our own shader, and uses the twin while Photo
Mode's blur runs. Nothing on disk is changed. If a hash is not found (another game version), the vanilla blur stays.

**Settings.** The CET panel writes `settings.json`. The plugin watches that file, recompiles the shader with the
system's `d3dcompiler_47.dll` and swaps it in. Shaders are compiled in parallel and kept, so a preset used before is ready at once.
A photo waits for its shaders (6 s at most, `photo_wait` in `src/MultiView.h`), and settings stay as they are until it is done.

**Lens.** Focus distance and aperture are read from the constants the game passes to its blur, and replaced by one lens
formula, the same in the live view and in photos (`set_lens` in `src/DofConstants.h`).

**Photos.** The game renders a photo as 25 frames and averages them. For each of the first 22 frames the plugin moves the camera to
another point of the lens and shifts the view so that the focus plane stays still. Each frame's blur fills only its own
share of the disc, so the average has the same disc as the live view (`src/MultiView.h`). The last 3 frames
show the finished average, and only those go into the photo.

**Exposure.** The game sets the exposure from the average (logarithmic) brightness of the picture after the blur. Large light discs cover
dark areas, so the average goes up and the picture gets darker. The plugin draws the picture without blur into a small copy
first, and the game's exposure pass measures that one (`src/Meter.h`).

**Averaging.** The frames are added up as real light on the graphics card, inside the blur's last pass and before the game limits the
picture to white (`src/Light.h`). In 4K this needs about 500 MB of graphics memory while a photo is taken. If it cannot run, the
finished pictures are averaged instead. The rules, and what the tests in `tests/` hold them to (brightness on a scale of 0 to 255):

| Rule | Limit | Now |
|---|---|---|
| Large lights look like in the live view | 5 off (rms) | 1.2 |
| Light discs: centre / rim like in the live view | 4 / 8 off | 1.8 / 5.1 |
| Disc shape: round, blades, oval, cat-eye | 20 % error | 8.7 to 14.9 % |
| A light that gets brighter during the photo gives no ring | centre 0.9 to 1.1 of the rim | 1.05 |
| Edge of a blurred object in front of a light | 0.25 px off a straight line | 0.08 px |
| Light on a blurred object in front | 94 to 106 % of the live view | 98 % |
| Light much nearer than the focus: full round disc | 250 everywhere in it | 255 |
| Exposure with strong blur against no blur | 0.05 stops | 0.004 |
| A ray-tracing spark in one frame, far out of focus | 60 on a base of 48 | 52 |
| The same on something sharp or nearly sharp | 80 (120 nearly sharp) on a base of 48 | 79 |

The lens points are taken in a mixed order, because many lights get brighter in the first frames after a camera move.

**Finding game code.** The hooks for the photo camera are found by byte patterns at start-up, all or nothing. If one is
missing, photos use the normal blur.
