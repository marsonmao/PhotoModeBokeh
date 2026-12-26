# Hair in front of lights in the live view

**Problem:** with an upscaler the depth map has 1/2 or 1/3 of the picture's width, and see-through hair is in it only as random dots, new ones
every frame. Blurred light was painted over strands between the dots: blocks and white holes. All versions before had this.

**Decision:** while the picture stands still, how much a pixel is hair is averaged over up to 31 frames. While it moves, one frame decides.

- **Three shares per pixel:** sharp, slightly blurred, background. In a close-up the hair at the side of the head is a little behind the focus;
  with two shares it was cut up texel by texel and light filled the holes.
- **Slightly blurred hair is its own layer** over the background (the near layer): soft but whole, like in a real lens. It goes on a few texels past
  the edge, where the neighbours' kept shares say that background is near.
- **Background needs more than half of the largest blur.** Otherwise hair at blur 7 behind hair at blur 2 counted as background, and light filled
  it: rows of coloured dots.
- **One frame** looks at how much of the 6x6 depth samples around is hair, then whether the colour is closer to the hair or to the background
  nearby, in stops, so dark hair and a dark street still differ. Depth is jittered and colour is not, so one sample may be wrong: a perfect
  match counts only up to a limit, and a pixel is not its own neighbour. Otherwise sharp dark dots stay along a shoulder.
- **Light next to hair** is kept for the blur only if it is clearly brighter than the brightest hair nearby (0.5 to 1.5 stops) and the average
  agrees, or 4 to 5 stops brighter. Otherwise it is left out and filled from around, never blurred as little as the hair: that
  drew square outlines. Without this rule light hair spreads as grey haze. After 8 frames the average alone decides, so a lamp as bright
  as the hair stays whole.
- Hair and light are mixed with the light compressed, as in a photo. Otherwise 5 % of a bright lamp is already white.
- Photos keep their own mask and are the same as before, bit by bit.

**Where the average is kept:** the prep pass writes it to our buffer, the far fill pass packs it into the far layer's alpha, unused live until
then, and the composite reads it there (negative = packed). So only compute passes need a new root signature. If a part is missing, the alpha
stays positive and one frame decides.

**When it starts again**

- Plugin: camera, focus, look or size changed, a photo, Photo Mode left. The picture counts as still from the fourth equal frame on; until then
  every frame stands alone (`HAIR_STILL` is false).
- Shader, in the same frame: a pixel whose brightness changed by half a stop, or a 32x32 block with 20 such pixels (poses, swinging hair, lights).
- 5 % per frame towards this frame's depth, for changes that the colour does not show.

**Moving camera:** the shares get more contrast, so a plain blurred shoulder is not read as "partly hair" (a false hair line in the light) and one
bright sample does not light a whole disc. More contrast would look cleaner but loses thin dark strands. Slightly blurred hair gets less, its
blur hides the grain; with none, blurred shoulders flickered more than in the game.

**Without the buffer** (the first 0.06 to 0.16 s in five recorded starts, or if it can't be set up) four light-hair scenes in `tests/strands.sh`
have wider limits, measured value plus about 5 %: the haze rule puts them up to 0.7 (flicker) and 3.1 (error) over the old ones. The older rule kept the old
limits, but its grey haze is 9 to 12 instead of 2.4 to 3.7 (1.3.1: 2.2), and haze is what one sees.

**Cost:** whole blur at 4K on an RX 7900 XTX, in ms:

| | 1.3.1 | still | something moves |
|---|---|---|---|
| recorded close-ups | 2.0 | 1.8 | 1.9 |
| hair over the whole screen | 1.9 | 2.75 | 3.0 |

Settled blocks are worked out every fifth frame. Four colour pixels share one depth window from nine reads, and slightly blurred hair up to a
radius of 3 takes 37 taps instead of 127, still less than a texel apart.

**Rejected**

- Softer contrast for one frame: thin strands vanish.
- Looser colour match: fewer specks in light hair, but dark strands in front of a dark street get lost.
- Fewer colour neighbours or a cheaper colour distance: more specks.
- Half precision, a colour cache per thread group, a variable number of rings: no faster.
- One bit per texel for the layer: noise along the edge.
- One frame alone: strands without a depth hit are missing in that frame, the edge flickers.
- The composite reads the buffer: seven more hooks. A texture and draw of our own: another pass over the full picture.

**Tests:** `tests/strands.sh`, the real shaders against a picture with full coverage: still, swinging, jumping, lights coming on, blurred hair
(`@own`), light hair (`@light`), lamps as bright as hair (`@lamp`). The rows of dots show up only in recorded game frames. `tests/history.sh`: the
plugin with a small Direct3D 12 frame.
