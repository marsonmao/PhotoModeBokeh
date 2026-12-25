# Hair in front of lights in the live view

**Problem:** with an upscaler the depth map has 1/2 or 1/3 of the width of the picture, and see-through hair is in it only as random dots,
other ones in every frame. Blurred light was painted over strands that fell between the dots, and blocks and white holes were left.
All versions before had this.

**Decision:** while the picture stands still, how much a pixel is hair is averaged over up to 31 frames. While it moves, it is decided from
one frame.

- Three shares per pixel: sharp, slightly blurred, background. In a close-up the hair at the side of the head is a little behind the focus, with
  a small blur of its own. With two shares it was cut into hair and background texel by texel, and the light filled the holes.
- Slightly blurred hair is a layer of its own over the background (the near layer). It is soft but whole, like in a real lens.
- Background needs more than half of the largest blur. Without that, hair at blur 7 behind hair at blur 2 counted as background in frames
  without a real background sample, and the next real one filled it with light: rows of coloured dots inside the hair.
- The hair layer goes on a few texels past the edge, where the kept shares of the neighbours say that background is near.
- One frame: how much of the 6x6 depth samples around is hair, then the colour. Does the pixel look like the hair or like the background
  nearby, measured in stops, so dark hair and a dark street still differ.
- One depth sample may have the wrong label, because depth is jittered and the colour is not. So a perfect colour match counts only up to a
  limit, and a pixel doesn't count as its own neighbour. Before, one such sample left sharp dark dots along a shoulder.
- Background colour next to hair is kept for the blur only if it is clearly brighter than the brightest hair nearby (0.5 to 1.5 stops) and the
  averaged mask agrees, or if it is 4 to 5 stops brighter. Otherwise light hair spread over the dark background as grey haze.
  Once the average is settled (8 frames), it alone decides, so a lamp as bright as the hair stays whole beside it.
- Hair and light are mixed as in a photo, with the light compressed. Otherwise 5 % of a bright lamp is already white.
- Photos keep their mask. Their pictures are the same as before, bit by bit.

**How the average is kept:** the prep pass writes it to a buffer of ours, and the far fill pass packs it for the four colour pixels of its
texel into the alpha of the far layer, which the live view did not use. The composite reads it there. A negative alpha says that it is packed.
So only compute passes get a new root signature, as the exposure pass already does, and if any part is missing the alpha stays positive and the
composite decides from one frame.

**When it starts again**

- In the plugin: camera, focus, look or size changed, a photo, Photo Mode left. While the camera moves, the same passes run, but every frame
  stands alone (`g_look[3].y` is 0). It counts as still from the fourth equal frame on.
- In the shader: a pixel whose brightness changed by half a stop, or a block of 32x32 pixels with 20 such pixels. This covers poses, swinging
  hair and lights, in the same frame.
- 5 % per frame towards the range of this frame's depth, for changes that the colour does not show.

**One frame is what a moving camera shows,** so it has its own rules. A plain blurred disc at a shoulder must not be read as "partly hair" (that
drew a false hair line into the light), and one bright sample must not light a whole dark disc. The shares get more contrast there, less than
needed to look perfectly clean: more makes thin dark strands disappear. Slightly blurred hair gets less of it, its blur hides the
grain. None at all made blurred shoulders flicker more than the game does.

**Without the mask buffer** (the first frames, or if the buffer can't be set up) four light-hair scenes have limits of their own in
`tests/strands.sh`: measured value plus about 5 %. The haze rule costs a little there. The older rule keeps the old limits but its grey haze is
9 to 12 instead of 2.4 to 3.7 (1.3.1: 2.2), and that is what one sees. All other limits stay.

| Scene, depth 1/3 | Number | Old limit | Measured | New limit | 1.3.1 | f9abedb |
|---|---|---|---|---|---|---|
| light hair over lights | flicker | 15 | 15.58 | 16.4 | 19.47 | 13.85 |
| light see-through hair edge | flicker | 2.8 | 2.85 | 3.0 | 2.37 | 2.34 |
| lamps as bright as the hair | flicker | 12 | 12.71 | 13.3 | 15.97 | 10.77 |
| same | error in light | 24 | 26.2 | 27.5 | 51.1 | 19.1 |
| lamps as bright as the see-through edge | flicker | 1.8 | 2.00 | 2.1 | 2.35 | 1.43 |
| same | error at lamps | 14 | 17.1 | 18 | 17.0 | 11.8 |

In the game this lasts a few frames: in five recorded starts the log line `hair: running` came 0.06 to 0.16 s after the first blur pass.

**Cost:** settled blocks are worked out every fifth frame, and the composite saves what prep did. Whole blur at 4K on an RX 7900 XTX, in ms:

| | 1.3.1 | still | something moves |
|---|---|---|---|
| recorded close-ups | 2.0 | 1.8 | 1.9 |
| hair over the whole screen | 1.9 | 2.75 | 3.0 |

Four colour pixels share one depth window, all depth comes from nine reads, and slightly blurred hair up to a radius of 3 is gathered with
37 taps instead of 127. They are still less than a texel apart.

**Rejected**

- A softer contrast curve for one frame: thin strands vanish.
- A looser colour match: fewer specks in light hair, but dark strands in front of a dark street get lost.
- Fewer colour neighbours, a cheaper colour distance: more specks.
- For speed, without any gain: half precision, a colour cache per thread group, a loop with a variable number of rings.
- One bit per texel for the layer: noise at every pixel of the edge.
- One frame alone: strands without a hit in the depth map nearby are missing in that frame, so the edge flickers.
- The buffer read by the composite: seven more hooks for the graphics root arguments.
- A texture and draw of our own: another pass over the full picture.

**Test:** `tests/strands.sh`, the real shaders against a picture with full coverage, still, swinging, jumping and with lights coming on, and
with hair that has a blur of its own (`@own`), light hair (`@light`)
and lamps as bright as the hair (`@lamp`). The rows of dots do not show up there, only in recorded game frames.
`tests/history.sh`, the plugin with a small Direct3D 12 frame.
