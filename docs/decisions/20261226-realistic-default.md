# A default like a real lens (2026-12-26)

**Decision:** the default is Strength 1.5 and Highlight boost 0. Stronger looks stay as presets and on the sliders. The old default
(4 and 8) is the preset "Big discs".

**Why:** at Strength 4 the lens opening is about 17 cm with the focus at 2 m and 37 cm at 4 m. Fast real lenses have about 4 to 10 cm.
A person close to the camera dissolved, lights lost their colour, and photo and live view drifted apart.

Share of the picture where live view and photo are more than 30 of 255 apart (4K, one night scene):

| Setting | V close, out of focus | Portrait, V in focus |
|---|---|---|
| Vanilla | 10 % | 11 % |
| Strength 4, boost 8 | 19 % | 16 % |
| Strength 1.5, boost 8 | 13 % | 12 % |
| Strength 1.5, boost 0 | 11 % | 11 % |

**Saved settings:** the panel saves every value at each start of the game, so nobody's look changes with the update. Who used the old
default finds it as "Big discs". `tests/lua_check.py` holds this with the settings of 1.3.1.

**Cost:** Dreamy glow needs some Highlight boost, so it is greyed out in the default look.
