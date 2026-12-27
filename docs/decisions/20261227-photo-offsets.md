# Sub-pixel offsets of a photo stay inside the game's range

**Decision:** the 22 lens points use offsets from 0 to 0.8 pixel, the range of the game's own 25 photo frames. They used -0.08 to 0.88; what lies outside is moved to the end of the range.

**Why:** with DLSS Ray Reconstruction two players got white lines in photos. In their pictures the lines lie on the seams of 64 and 768 pixel
blocks, which nothing in this mod uses. In a player's video all lines appear at once, in both rounds, 7 to 8 frames after the start: frame 7
has the largest offset of all, 0.88.

**Not proven:** that this removes the lines. No NVIDIA card here, so a player has to confirm it.

**Cost:** an edge in the outer 0.1 of a pixel is drawn up to 0.1 pixel off, like in the game's own photos (steps of 0.2). Scaling the offsets to
the range instead would shift every edge a little.
