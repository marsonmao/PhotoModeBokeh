# Look settings are values, not shader variants

**Decision:** size, shape and highlights are passed to the shader as values. Only quality, clean edges and solid discs are compiled in
(the last two are [no options any more](20261228-no-clean-edges-option.md)).

**Why:** compiled settings took half a second to a second to show, and a photo right after a change had to wait. Now the next frame has them.

**Trade-off:** the values travel behind the game's own constants and in six hidden pixels, which is harder to follow than a
compiled setting. The three compiled ones still take a few seconds the first time.
A photo in that time may have the quality chosen before: better than a photo without the mod.
