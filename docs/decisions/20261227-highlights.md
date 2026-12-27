# Highlights: one slider that starts at a real lens (2026-12-27)

**Decision:** the slider "Highlights" (0 to 8) replaces Highlight boost and Highlight threshold. Before the blur, every pixel follows one rule
(`Raise`): t = its brightest channel; above 1 (white) the colour is multiplied by (1 + (t - 1) x slider) / t. The blur and the photo are plain
averages. So the picture is always that of a real lens, looking at a scene with brighter or dimmer lamps. 1 = the lamps as the game has them.

**Why not the old boost:** it gave bright samples more weight inside the blur. The brighter a sample, the less of its surroundings
was left, live differently from the photo. Small lamps on a blurred person became white discs, glints on hair golden sparkles.

**Rejected:** a boost only for small lamps behind the focus. It has to guess what a lamp is, from size and depth. The player should decide.

| Test scenes against a calculated lens | Old boost 8 | Highlights 2.5 | Highlights 1 |
|---|---|---|---|
| Light of a small lamp, live | 25 times too much | 1.03 | 1.03 |
| Light of a small lamp, photo against live | 0.03 | 0.97 | 0.97 |
| Bright spots on hair in front of the focus, photo (lens: 12.1 % at 2.5, 6.5 % at 1) | 14.3 % | 12.1 % | 5.1 % |

**Saved settings:** boost 0 to 8 becomes Highlights 1 to 2.5 when the panel loads them (`load`). 2.5 gives lamps up to 1.8 times
the light of a real lens in recorded game scenes. Big discs and Night lights use it, the other presets 1.

**Cost:** the strong presets look different from 1.3: lamps in focus get brighter too, large signs no longer spread as far.

**Glow:** the correction of the game's glow (1.3.2) and its slider Dreamy glow are gone. They only worked above 1, where the player asks
for brighter lamps, and those glow more in a real lens too. The price: more haze over a face in front of bright lights at high values.
