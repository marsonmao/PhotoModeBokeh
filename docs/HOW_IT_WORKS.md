# How it works

**Swapping the blur.** The plugin hooks Direct3D 12 pipeline creation and recognises the game's depth-of-field passes by
their shader hash. For each one it builds a twin with the same inputs and our own shader, and uses the twin while Photo
Mode's blur runs. Building starts when the game first draws, so it doesn't slow down the game's own shader preparation. Nothing on disk is changed. If a hash is not found (another game version), the vanilla blur stays.

**Settings.** The CET panel writes `settings.json`, the plugin reads it within a few hundredths of a second. The look (blur size, disc
shape ...) is not compiled into the shader: the plugin writes it behind the game's own constants of the first and last pass (`set_look`),
and the first pass hands it to the passes in between in six hidden pixels. So a change shows in the next frame, and a photo right
after it does not wait. Quality, Clean edges and Solid discs do need other shaders: they are compiled with the system's
`d3dcompiler_47.dll` and kept. A photo waits for them (6 s at most, `photo_wait` in `src/MultiView.h`), then
it takes the shaders of the choice before; new ones are put in after the photo. Settings stay as they are
while a photo is taken. The plugin reports its state in `status.json` for the panel.

**Lens.** Focus distance and aperture are read from the constants the game passes to its blur, and replaced by one lens
formula, the same in the live view and in photos (`set_lens` in `src/DofConstants.h`).

**Autofocus.** The game's autofocus uses the straight-line distance to the head bone, but blur goes by depth, so it lands behind V,
more so away from the middle of the picture. The panel writes where the characters' eyes, head and body are, and the plugin takes
the depth of what the picture shows: the nearest eye, else the head, else the body (`photo_focus` in `src/MultiView.h`). Without
anybody in the picture the game's distance is kept.

**Photos.** The game renders a photo as 25 frames and averages them. For each of the first 22 frames the plugin moves the camera to
another point of the lens and shifts the view so that the focus plane stays still. Each frame's blur fills only its own
share of the disc, so the average has the same disc as the live view (`src/MultiView.h`). The last 3 frames
show the finished average, and only those go into the photo.

`photo_camera` alone decides whether the camera moves. A still camera gives the photo the live view's blur.

| Photo | Camera |
|---|---|
| Rendered once: AMD, NVIDIA without ray reconstruction | moves |
| Rendered twice, the game keeps the second: NVIDIA with ray reconstruction | stands still in the second ([why](decisions/20261227-ray-reconstruction-camera.md)) |
| "Real lens blur" off, photo shaders not ready, or focus unknown | stands still |

**Exposure.** The game sets the exposure from the average (logarithmic) brightness of the picture after the blur. Large light discs cover
dark areas, so the average goes up and the picture gets darker. The plugin draws the picture without blur into a small copy
first, and the game's exposure pass measures that one (`src/Meter.h`).

**Glow.** The game adds a glow around lights after the blur. It takes the whole picture, so the brighter light discs would
lay a haze over hair and faces. The plugin compares the blurred picture with the sharp one and gives the glow only as much light as the lamps
had before the blur. The picture itself stays as it is (`src/Bloom.h`). "Dreamy glow" lets a part of the haze through; at 1 the
plugin leaves the glow alone.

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
| Glow over a person in front of lights, against the game's own | 0.8 to 1.1 times | 0.99 to 1.02 (without the correction 6 to 12) |
| Glow around the lamps, against the game's own | 0.8 to 1.2 times | 0.98 to 1.01 |
| Exposure with strong blur against no blur | 0.03 stops | 0.004 |
| A ray-tracing spark in one frame, far out of focus | 60 on a base of 48 | 52 |
| The same on something sharp or nearly sharp | 80 (120 nearly sharp) on a base of 48 | 79 |

The lens points are taken in a mixed order, because many lights get brighter in the first frames after a camera move.

**Finding game code.** The hooks for the photo camera are found by byte patterns at start-up, all or nothing. If one is
missing, the mod changes nothing and the panel says so.

**Other programs around the graphics device.** ReShade and similar programs hand the game a wrapped device. The plugin works on the
real one beneath it (`src/Wrapped.h`), so its hooks and objects always belong together. If that is not possible it changes nothing.
