# One file for game 2.31, 2.5 and 2.51

**Decision:** the plugin knows all three versions and picks the right one by itself. There is no download per version.

**Why:** the blur is the same in all three. The first and last pass have new hashes only because a block of shared constants changed its size,
after the values we read. The camera code was moved and compiled differently; the camera has the same layout at another place in 2.31.

**How a version is recognised:** five code places, each found exactly once, and all from the same entry of `src/game/Games.h`. One wrong place
and the mod changes nothing.

**Trade-off:** one entry per version to keep. A new version is first checked offline, on its program file and its shader cache.

**Photo steps:** 2.51 spreads the 25 frames of a photo around the middle of a pixel (-0.4 to 0.4), 2.31 and 2.5 start at its corner (0 to 0.8).
`tests/run.sh` runs each game's own step list and compares it with `firstStep`.
