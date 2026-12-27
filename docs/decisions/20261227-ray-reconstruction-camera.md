# Photos with ray reconstruction: the camera stands still

**Decision:** when the game renders a photo twice, the camera stands still in the second round, the one that is kept. The photo gets the
live view's full blur. The mod looks at the second round, not at the graphics card.

**Why:** 1.3.2 moved the camera there, and two players got rows of coloured dots in their photos. Likely, not proven: ray reconstruction
compares frames and can't follow a camera that jumps between lens points. We have no NVIDIA card to test on, so the version that does
the least new there ships.

**Trade-off:** hair and edges in these photos are as in the live view, not as clean as with a moving camera. With ray reconstruction off
nothing changes.

**Later:** visit the lens points in small steps, once it can be tested on an NVIDIA card. Only `photo_camera` and `lens_order` would change.
