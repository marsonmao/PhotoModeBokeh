# Bugs that must not come back

Every bug found by a user or by us gets a line here before it is fixed. `Offline` is the test that failed before the fix and runs with
`tests/all.sh`. `In game` is a check on the exact files of a release. `tests/release_check.py` blocks a release while a bug is open or a
check is missing. Anything never looked at in the game is listed too, as `unchecked`: it blocks a release until it is checked or accepted by name.

| Id | Bug | Offline | In game | Status |
|---|---|---|---|---|
| half-blur | Photo has less blur than the live view: the moving camera is off, but its half-strength look is on | run: random photos | photo-normal, photo-twice | fixed |
| wrong-hint | Unsupported game version: the panel says "Open Photo Mode" or "Turn on depth of field" inside Photo Mode | run: unknown game version | | fixed |
| false-ready | Plugin not loaded: the panel still says "Ready", left over from the last session | lua; run: status | plugin-off | fixed |
| pass-again | The game makes a blur pass again during a photo: its own blur gets the mod's numbers (never seen in the game) | run: frames with the moving camera on the game's own blur | | fixed |
| aperture-text | Texts say 1 to 100; without other mods the slider is 1.2 to 16 | lua | texts | fixed |
| wrapped-device | The game crashes on start with ReShade: function of its device called with the real device | wrapped | with-reshade | fixed |
| foreign-constants | About 1 photo in 20 far too weak: the constants of another pass were taken for the blur's. Live, that pass was changed. Also in 1.3.1 | run: constants of another pass | many-photos | fixed |
| photo-glow | Photos put a haze of light over hair and face that vanilla does not have; gone with Highlight boost 0. Live too, most without an upscaler | bloom: glow over the person as in the game | glow | fixed |
| long-session | After a long time in Photo Mode (seen after 19 minutes and 68 photos) the list of the game's command lists is full: photos lose their light average and one was made without the mod, live hair flickers. One failed photo also switched the light average off until the next start | run: minutes in Photo Mode | many-photos | fixed |
| black-photo | A photo more than 10 s after the last one could come out black: the lens weights were not written again when the new memory had the old address. Never seen in the game; also in 1.3.1 | light: the new memory was at the old address | many-photos | fixed |
| near-pattern | An object far in front of the focus breaks into patterned discs in the photo, twice as wide as live, and the background shows through it. The photo's camera moved fully where the live blur stops at its limit | foreground: photo, light on an object far over the blur limit | near-photo | fixed |
| hair-light | Live view with an upscaler: thin hair in front of bright lights breaks into blocks and holes (vanilla: fine dots) | strands: hair over lights | live-hair, live-motion | fixed |
| green-flash | Live view with the upscaler off: short green flashes over the picture, vanilla has none; also in 1.3.1. The mod wrote its blur into the lens flare's constants | run: constants of another pass | upscaler-off | fixed |
| slow-quality | After a change of the quality it took 6 s until live view and photo were ready (1.3.1: 1.5 s); a photo taken at once came without the moving camera. Shaders that don't depend on the quality were compiled again | hlsl: a new quality compiles only the shaders that use it | quality-photo | fixed |
| first-quality | The first time a quality is chosen after an install, the graphics driver needs up to 13 s for the photo's shaders (1.3.1: up to 5.6 s). A photo waits 6 s, then came out without the mod | wait: shaders not ready in time: the photo takes the set before | first-quality | fixed |
| solid-off-black | Solid discs off and nothing strongly blurred in front: the photo's far background is black, live is fine; also in 1.3.1. The far layer said "nothing known here" everywhere, so the light average left it out | foreground: Solid discs off, lights far behind | solid-off | fixed |
| solid-off-live | Solid discs off, upscaler on: near objects in the live view have a hard outline and a dotted body, the photo is soft; also in 1.3.1. The part never released, where they stayed fully sharp, is fixed | history: Solid discs off: nothing is stored | solid-off-near | open |
| mixed-shaders | After a change of Quality, Clean edges or Solid discs the live view used the old hair passes with the new ones until the photo's shaders were ready, up to 23 s (never released) | wait: the old hair passes are off until the new ones fit | quality-photo | fixed |
| near-after-wait | A photo that waits more than 3 s for its shaders forgets that something is near, the same when the game renders the photo twice: its camera moves fully and the patterned discs are back (never released) | run: something near is remembered when a photo waits | near-after-wait | fixed |
| near-head | Live view: a person close to the camera and out of focus has a dark core with a hard, stepped edge inside the head, with bright lights behind. The hair share stored in the near radius made it up to 3 % too large, so light leaked in, and the hidden background was only known to a little more than the blur radius from the outline (never released this strong; faint in 1.3.1) | strands: blurred head in front of signs; sign above a wall | near-head | fixed |
| hair-squares | Live view with an upscaler, camera moving: tiny square outlines at the thinnest hair tips | | | open |
| live-sparkle | Live view with path tracing: a one-frame spark flashes as a light disc (1 in 24 frames) | | | open |
| rim-glint | Tiny glint, about 30 px at 4K, where a rim light meets the edge of a slightly blurred object | | | open |
| grey-smear | One photo had soft grey smears in the bangs, cause unknown | | | open |
| two-people | With two characters the autofocus on the eyes takes V, also when the game focuses on the other one; also in 1.3.1 | | | open |
| gold-sparkle | Photo: golden sparkles on light hair tips that are out of focus, not in the live view; also in 1.3.1 | | | open |
| lamp-discs | Small lamps on a blurred person turn into bright white discs in the photo and stay dim live; gone with Highlight boost 0; also in 1.3.1 | | | open |
| cyan-patch | A person dissolved by a very strong blur in front of a bright sign: a cyan patch with a hard lower edge, live and in the photo; 1.3.1 has it only live | | | open |
| sign-over-face | Photo: a bright sign right behind the head of a strongly blurred person shines over the face much more than in the live view. Seen in one view, upscaler off; also in 1.3.1 | | | open |
| people | Other characters and male V: autofocus only tested offline | | | unchecked |
| close-up | Autofocus very close to the face aimed behind the eyes | run: close-up at 12 cm | close-up | fixed |
| hotkeys | The three hotkeys: only tested offline | | | unchecked |
| real-rr | A real ray reconstruction photo on an NVIDIA card: only imitated on AMD | | | unchecked |

## In-game checks

- **photo-normal:** path tracing, 4K. Live screenshot and Space photo from the same place: light discs have the same size.
- **photo-twice:** the same with the photo rendered twice, first round longer than 3 s, as with ray reconstruction. Log: "photo starts again
  (second pass), on". Same picture as photo-normal.
- **texts:** every text and tooltip of the panel fits the game's own aperture slider.
- **plugin-off:** the mod used once, then a start without the DLL: about 20 s later the panel says "Plugin not running", not "Ready".
- **many-photos:** 80 Space photos in one Photo Mode visit of at least 25 minutes, two characters known, aperture 4: no "not known", no "older
  than the photo", no "still not ready" in the log; the log never says "game 1.000 m" by itself, every photo as
  strong as the live view.
- **upscaler-off:** upscaler off, a dark part of the view watched for 90 s with glow at 1: no green flash.
- **quality-photo:** a quality not used since the start, then Space at once: log says "photo starts, on", waited less than 3 s.
- **first-quality:** a shader file the driver has never seen (one constant changed a little), a quality not used before, then Space at once: log says "the set
  before is used" and "photo starts, on"; the photo looks like the live view, the next one has the new quality.
- **solid-off:** Solid discs off, V in focus, nothing near: live view and photo have the same background, twice.
- **solid-off-near:** Solid discs off, upscaler on, V blurred in front: V as blurred live as in the photo.
- **near-after-wait:** V blurred at about 1 m, a quality never used before, Space at once: the log says "waited" more than 3000 ms and "something near";
  no patterned discs.
- **with-reshade:** ReShade installed as `dxgi.dll`: the game starts, the log says "working on the device beneath it", live view and photo
  look the same as without ReShade.
- **photo-vanilla:** the same place with the mod off. Every preset has to differ clearly from it.
- **close-up:** face at about 20 cm, autofocus on: eyes sharp in the photo. Log: "on an eye".
- **near-photo:** focus 8 m, V 1 m, 2 m and 3 m from the camera, lights behind: photo and live alike, no petals, no signs through V; V sharp with a wall near the camera: hair edge as without it
- **live-hair:** thin hair in front of a bright light, upscaler at its lowest quality and off, face close up and full body. Next to vanilla and the
  previous release: not worse than either.
- **glow:** V in front of neon signs, Portrait and Default, live and photo, next to vanilla: face as in vanilla, no visible haze on the hair, lamps
  keep a halo. Log: "glow: running". "Dreamy glow" at 0.5 and 1: the haze comes back, live and in the photo alike.
- **near-head:** V close to the camera and strongly blurred, neon signs behind, upscaler on and off, live: head smooth from the rim to the middle, no
  darker shape with an edge in it. The same with a dark thing between V and the focus (a barrel) and a sign above it: no patch of the sign on V or on the barrel.
- **live-motion:** the same view while V changes the pose, while the camera moves, and one second after: no traces of old hair.
