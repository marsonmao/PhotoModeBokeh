# A plugin instead of a ReShade shader

**Decision:** swap the game's own blur shaders from a RED4ext plugin, with a Cyber Engine Tweaks panel.

**Why:** ReShade effects don't appear in photos taken with the game's photo key. Inside the game's own blur pass the effect is in the
live view and in the photo, and the user installs one mod.

**Trade-off:** the shaders are recognised by their hash, so each game version needs a check. If one is not found, the game's own blur stays.
