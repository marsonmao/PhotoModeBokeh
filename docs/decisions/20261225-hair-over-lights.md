# Hair in front of lights in the live view

**Problem:** with an upscaler the depth map has 1/2 or 1/3 of the width of the picture, and see-through hair is in it only as random dots.
Blurred light was painted over strands that fell between the depth samples, and only blocks and white holes were left. At 1/3 small lights
behind hair could disappear.

**Decision:** decide per colour pixel, from this frame only.

- How much of the 6x6 depth samples around is hair gives the first guess, so random dots become a smooth edge.
- Then colour: does the pixel look like the hair or like the background samples nearby? Measured in stops, so dark hair and a dark street
  still differ.
- Hair and light are mixed as in a photo, with the light compressed. Otherwise 5 % of a bright lamp is already white.
- Prep asks the same colour question before it drops a background pixel next to hair.

**Rejected:** collecting the mask over several jittered frames. It needs the game's jitter, an extra texture and a reset for every
movement, and moving hair would leave ghosts.

**Known limit:** a strand with no hit in the depth map nearby still disappears for that frame, and thin strands inside a lamp are hardly
better than in the game's own blur at 1/3. Photos are not affected, their depth is full size.

**Test:** `tests/strands.sh`, the real shaders against a picture with full coverage.
