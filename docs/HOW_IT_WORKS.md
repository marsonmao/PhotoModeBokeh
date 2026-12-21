# How it works

**Swapping the blur.** The plugin hooks Direct3D 12 pipeline creation and recognises the game's depth-of-field passes by
their shader hash. For each one it builds a twin with the same inputs and our own shader, and uses the twin while Photo
Mode's blur runs. Nothing on disk is changed. If a hash is not found (another game version), the vanilla blur stays.

**Settings.** The CET panel writes `settings.json`. The plugin watches that file, recompiles the shader with the
system's `d3dcompiler_47.dll` and swaps it in.

**Lens.** Focus distance and aperture are read from the constants the game passes to its blur, and replaced by one lens
formula, the same in the live view and in photos (`set_lens` in `src/DofConstants.h`).

**Photos.** The game renders a photo as 25 frames and averages them. For each frame the plugin moves the camera to
another point of the lens and shifts the view so that the focus plane stays still. Each frame's blur fills only its own
share of the disc, so the average has the same disc as the live view (`src/MultiView.h`). Frames are averaged as light,
not as display values, so bright discs stay bright.

**Finding game code.** The hooks for the photo camera are found by byte patterns at start-up, all or nothing. If one is
missing, photos use the normal blur.
