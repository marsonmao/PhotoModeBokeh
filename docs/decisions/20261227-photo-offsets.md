# Sub-pixel offsets of a photo stay inside the game's range

**Decision:** the 22 lens points use offsets from 0 to 0.8 pixel, the range of the game's own 25 photo frames. They used -0.08 to 0.88.

**Why:** with DLSS Ray Reconstruction two players got white lines in photos. In their pictures the lines lie on the seams of 64 and 768 pixel
blocks, which nothing in this mod uses, and about 2 of the 22 frames are damaged. Exactly 2 frames had an offset above 0.8 and exactly 2
one below 0.

**Not proven:** that this removes the lines. No NVIDIA card here, so a player has to confirm it.

**Cost:** a photo's edges are averaged over 0.8 instead of 1 pixel. The average offset stays the same.
