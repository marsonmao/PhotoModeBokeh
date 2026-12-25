# Hair in front of lights in the live view

**Problem:** with an upscaler the depth map has 1/2 or 1/3 of the width of the picture, and see-through hair is in it only as random dots,
other ones in every frame. Blurred light was painted over strands that fell between the dots, and blocks and white holes were left.
All versions before had this.

**Decision:** while the picture stands still, how much a pixel is hair is averaged over up to 31 frames. While it moves, it is decided from
one frame.

- One frame: how much of the 6x6 depth samples around is hair, then the colour. Does the pixel look like the hair or like the background
  nearby, measured in stops, so dark hair and a dark street still differ.
- Hair and light are mixed as in a photo, with the light compressed. Otherwise 5 % of a bright lamp is already white.
- Photos keep their mask. Their pictures are the same as before, bit by bit.

**How the average is kept:** the prep pass writes it to a buffer of ours, and the far fill pass packs it for the four colour pixels of its
texel into the alpha of the far layer, which the live view did not use. The composite reads it there. A negative alpha says that it is packed.
So only compute passes get a new root signature, as the exposure pass already does, and if any part is missing the alpha stays positive and the
composite decides from one frame.

**When it starts again**

- In the plugin: camera, focus, look or size changed, a photo, Photo Mode left. The first two still frames after that are not stored at all.
- In the shader: a pixel whose brightness changed by half a stop, or a block of 32x32 pixels with 20 such pixels. This covers poses, swinging
  hair and lights, in the same frame.
- 5 % per frame towards the range of this frame's depth, for changes that the colour does not show.

**Cost:** settled blocks are worked out every fifth frame, and the composite saves what prep did. At 4K the whole blur costs as much as in 1.3.1,
up to 0.8 ms more in the first 8 frames after a stop.

**Rejected**

- One frame alone: strands without a hit in the depth map nearby are missing in that frame, so the edge flickers.
- The buffer read by the composite: seven more hooks for the graphics root arguments.
- A texture and draw of our own: another pass over the full picture.

**Test:** `tests/strands.sh`, the real shaders against a picture with full coverage, still, swinging, jumping and with lights coming on.
`tests/history.sh`, the plugin with a small Direct3D 12 frame.
