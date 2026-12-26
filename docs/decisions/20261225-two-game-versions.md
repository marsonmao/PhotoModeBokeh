# One file for game 2.5 and 2.51

**Decision:** the plugin knows both game versions and picks the right one by itself. There is no separate download per version.

**Why:** the blur did not change in 2.51. Two shaders got a new hash only because an unrelated block of shared constants grew by one
matrix, and the camera code was moved and compiled differently with the same data layout.

**Trade-off:** one set of byte patterns and up to one extra shader hash per version to keep. A new game version is first checked
offline, on its exe, static shader cache and scripts.
