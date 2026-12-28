# Bugs that must not come back

Every bug gets a line before it is fixed. `Offline`: the test in `tests/all.sh` that failed before the fix. `In game`: a check below, done on the
exact files of a release. `unchecked`: never looked at in the game. `tests/release_check.py` blocks a release while a bug is open or unchecked
(unless accepted by name) or a check is missing.

| Id | Bug | Offline | In game | Status |
|---|---|---|---|---|
| half-blur | Photo has less blur than live | run: random photos | photo-normal, photo-twice | fixed |
| wrong-hint | Unsupported game version: the panel asks for Photo Mode or depth of field although both are on | run: unknown game version | | fixed |
| false-ready | Plugin not loaded, but the panel says "Ready" | lua; run: status | plugin-off | fixed |
| pass-again | The game repeats a blur pass during a photo, its own blur gets the mod's numbers (never seen in the game) | run: frames with the moving camera on the game's own blur | | fixed |
| aperture-text | Texts say 1 to 100; the slider is 1.2 to 16 without other mods | lua | texts | fixed |
| wrapped-device | Crash on start with ReShade | wrapped | with-reshade | fixed |
| foreign-constants | 1 photo in 20 far too weak: another pass's constants taken for the blur's | run: constants of another pass | many-photos | fixed |
| long-session | After long in Photo Mode photos lose the light average or the whole mod, live hair flickers | run: minutes in Photo Mode | many-photos | fixed |
| black-photo | A photo more than 10 s after the last one could be black (never seen in the game) | light: the new memory was at the old address | many-photos | fixed |
| near-pattern | An object far in front of the focus breaks into patterned discs in the photo, the background shows through | foreground: photo, light on an object far over the blur limit | near-photo | fixed |
| hair-light | Live with an upscaler: thin hair in front of bright lights breaks into blocks and holes | strands: hair over lights | live-hair, live-motion | fixed |
| green-flash | Live, upscaler off: short green flashes, our blur in the lens flare's constants | run: constants of another pass | upscaler-off | fixed |
| slow-quality | A change of quality takes 6 s instead of 1.5 s, a photo taken at once has no moving camera | hlsl: a new quality compiles only the shaders that use it | quality-photo | fixed |
| first-quality | First use of a quality after an install: the driver needs up to 13 s, the photo comes out without the mod | wait: shaders not ready in time: the photo takes the set before | first-quality | fixed |
| solid-off-black | Solid discs off, nothing strongly blurred in front: the photo's far background is black | foreground: Solid discs off, lights far behind | solid-off | fixed |
| solid-off-live | Solid discs off, upscaler on: near objects have a hard outline and a dotted body live, the photo is soft. Also in 1.3.1 | history: Solid discs off: nothing is stored | solid-off-near | open |
| mixed-shaders | After a change of Quality, Clean edges or Solid discs the live view mixes old hair passes with new ones (never released) | wait: the old hair passes are off until the new ones fit | quality-photo | fixed |
| near-after-wait | A photo that waits over 3 s for its shaders, or is rendered twice, has the patterned discs again (never released) | run: something near is remembered when a photo waits | near-after-wait | fixed |
| near-head | Live: a close, blurred person in front of bright lights has a dark core with a stepped edge in the head | strands: blurred head in front of signs | near-head | fixed |
| wrong-shaders | Game code known, but its blur shaders are not: the panel asks to open Photo Mode, also inside it (never seen in the game) | run: shaders of another game version | | fixed |
| launch-build | Our shaders were built while the game prepared its own at launch, which made that slower. Found while looking at a player's frozen launch; not shown to be its cause | wait: no shader of ours is built while the game prepares its own | launch-order | fixed |
| hair-squares | Live with an upscaler: tiny square outlines at the thinnest hair tips, mostly while the camera moves | strands: uneven blur, posts as dark as the hair | live-hair, live-motion | fixed |
| live-sparkle | Live with path tracing: a one-frame spark flashes as a light disc (1 in 24 frames) | | | open |
| rim-glint | Tiny glint (about 30 px at 4K) where a rim light meets the edge of a slightly blurred object | | | open |
| scan-lines | Photo on an RTX 5070 Ti with 1.3.2: a row of coloured noise every 64 rows, already in the picture before the blur. Not seen on AMD, cause unknown | | | open |
| gold-sparkle | Photo only: golden sparkles on light, blurred hair tips at Highlight boost 8. Also in 1.3.1 | highlights: glints on hair | bright-lamps | fixed |
| lamp-discs | Photo only: small lamps on a blurred person become bright white discs; gone with Highlight boost 0. Also in 1.3.1 | highlights: a small lamp on a blurred person | bright-lamps | fixed |
| lamp-specks | Photo: faint dots inside the blur where a strongly blurred person wears tiny, very bright lamps. Hidden by the large discs of Highlight boost 8 before | highlights: tiny lamps on a strongly blurred person | bright-lamps | fixed |
| cyan-patch | A blurred person in front of a wall and a bright sign further away: a patch in the colour of the sign on the shoulder, live and in the photo (1.3.1: only live) | strands: sign above a wall; foreground: blurred object in front of a wall | near-head | fixed |
| near-share | Photo with something at a slightly different distance beside a strongly blurred person in front: up to 15 % of the background shows through solid parts, with faint steps | | | open |
| near-order | Ground, a wall or a fence that is a little blurred itself shines through a strongly blurred person in front of it: a dark hole between arm and body, a visible outline. Live worse than the photo | person: in front of slightly blurred ground | near-photo | fixed |
| sign-over-face | A bright sign right behind the head of a strongly blurred person shines over the face, much more in the photo than live. Seen in one view, upscaler off. Also in 1.3.1 | | | open |
| rail-edge | Photo at Big discs and Night lights: a slightly blurred railing in front of a bright sign has a hard, jagged edge. Fine at Highlight boost 0; live and 1.3.1 not checked | | | open |
| people | Other characters and male V: autofocus only tested offline | | | unchecked |
| close-up | Autofocus very close to the face aimed behind the eyes | run: close-up at 12 cm | close-up | fixed |
| hotkeys | The three hotkeys: only tested offline | | | unchecked |
| real-rr | A ray reconstruction photo on a real NVIDIA card: only imitated on AMD | | | unchecked |

Closed without a cause: soft grey smears in the bangs of one photo (grey-smear), not seen since 1.2.3.

## In-game checks

- **photo-normal:** path tracing, 4K, live screenshot and photo from the same place: light discs of the same size.
- **photo-twice:** the photo rendered twice, first round over 3 s, as with ray reconstruction. Log: "photo starts again (second pass), on". Same
  picture as photo-normal.
- **texts:** every text and tooltip of the panel fits the game's own aperture slider.
- **game-2.31:** the same zip on 2.31. Log: "ready, game 2.31", both composites, the exposure and glow pass. photo-normal and close-up are good there.
- **plugin-off:** the mod used once, then a start without the DLL: after about 20 s the panel says "Plugin not running".
- **many-photos:** 80 photos in one visit of at least 25 minutes, two characters known, aperture 4: all as strong as the live view. Not in the log:
  "not known", "older than the photo", "still not ready", "game 1.000 m" by itself.
- **upscaler-off:** upscaler off, a dark part of the view for 90 s: no green flash.
- **quality-photo:** a quality not used since the start, then a photo at once. Log: "photo starts, on", waited less than 3 s.
- **first-quality:** a shader file new to the driver (one constant changed a little), an unused quality, then a photo at once. Log: "the set before is
  used" and "photo starts, on". The photo looks like the live view, the next one has the new quality.
- **solid-off:** Solid discs off, V in focus, nothing near: same background live and in the photo, twice.
- **solid-off-near:** Solid discs off, upscaler on, V blurred in front: as blurred live as in the photo.
- **near-after-wait:** V blurred at about 1 m, a quality never used, then a photo at once. Log: "waited" more than 3000 ms and "something near". No
  patterned discs.
- **launch-order:** log: "the game draws" comes after every "found" of the start and before the first "built"; "photo: built" long before Photo
  Mode can be opened.
- **with-reshade:** ReShade as `dxgi.dll`: the game starts, log "working on the device beneath it", live view and photo as without ReShade.
- **photo-vanilla:** the same place with the mod off: every preset differs clearly from it.
- **close-up:** face at about 20 cm, autofocus on: eyes sharp in the photo. Log: "on an eye".
- **near-photo:** focus 8 m, V at 1, 2 and 3 m, lights behind: photo like live, no petals, no signs through V. V sharp with a wall near the camera:
  hair edge as without the wall.
- **live-hair:** thin hair in front of a bright light, upscaler at its lowest quality and off, face and full body: not worse than vanilla or the last
  release.
- **live-motion:** the same view while V changes the pose, while the camera moves, and one second after: no traces of old hair, no square
  outlines at the tips.
- **bright-lamps:** Big discs and Night lights, V with light hair blurred in front of and behind the focus, small lamps on and behind her: lamps as bright in
  the photo as live, no white discs or fine dots on V, no golden sparkles.
- **near-head:** live, V close and strongly blurred, neon signs behind, upscaler on and off: head smooth from rim to middle, no darker shape with an
  edge. With a dark thing between V and the focus (a barrel) and a sign above it: no patch of the sign on either,
  also in a photo at 4 / 8.
