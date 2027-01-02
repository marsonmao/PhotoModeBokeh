# Changelog

## Next
- Holograms you look through, such as glowing cat ears or wings, are now in focus when they are at the focus distance, and blur by their own
  distance otherwise. Before, they always got the blur of what is behind them. The same live and in the photo.

## 1.6.1
- Fixed: a picture the game or another program draws right after the blur could be replaced by the mod's own. Not seen in a real game so far.

## 1.6.0
- New slider "Starburst": rays around bright lights, for shapes with blades. 1 = like a real lens, stronger the higher Photo Mode's aperture is.
  Off by default. The same live and in the photo.
- Fixed: if the game keeps the picture in its small 4-byte colour format, a photo could read past the end of its own memory at some render sizes,
  2560 x 1440 for example. Not seen in a real game so far.

## 1.5.0
- One file for game versions 2.31, 2.5 and 2.51.
- On a game version the mod does not know, it no longer touches the graphics functions at all.

## 1.4.1
- New slider "Bloom strength": the soft glow around everything bright. 1 = the game's own glow, 0 = none. The same live and in the photo.
- "Clean edges" and "Solid discs" are gone from Advanced: both are always on, as they were by default. Off only brought back the pale outline
  or speckled discs.

## 1.4.0
- New slider "Highlights" instead of Highlight boost and Highlight threshold. 1 = lights as a real lens shows them, higher = brighter light
  discs, lower = dimmer ones. The same live and in the photo.
- Your saved settings are converted: Highlight boost 0 becomes 1, boost 8 becomes 2.5. "Big discs" and "Night lights" use 2.5 and look a
  little different from before.
- Fixed in photos: small lamps on a blurred person no longer become white discs or leave faint dots, and light, blurred hair no longer gets
  golden sparkles.
- "Dreamy glow" is gone: the game's own glow now follows Highlights. Above 1, a face in front of bright lights can get some haze.
- Fixed: ground, walls or fences close behind a strongly blurred person no longer shine through, for example as a dark hole beside an arm.

## 1.3.4
- Fixed: white lines in photos on some NVIDIA setups with DLSS Ray Reconstruction. Photos now use only sub-pixel offsets the game uses too.
- Fixed: with Highlight boost above 0, a photo could free graphics memory for the glow while the graphics card was still using it. The glow of a
  photo is now also right from its first frame, not only after a second.

## 1.3.3
- Fixed: a bright sign no longer leaves a patch of its colour on the shoulder of a blurred person in front of it.
- The mod now builds its shaders after the game has finished preparing its own, so it no longer slows down that part of the start.
- Fixed: in the live view with an upscaler, thin hair no longer has tiny square outlines around its tips.
- Known issue since 1.3.2, fixed in 1.3.4: some NVIDIA players get horizontal white lines in saved photos.

## 1.3.2
- New default look, close to a real fast lens: Strength 1.5 and no Highlight boost. Lights keep their colour, a person close to the camera
  stays recognisable, and the photo is closer to the live view. Your saved settings stay as they are: click "Default" to get the new look.
- New presets: the old default is now "Big discs". Portrait and Cinema are calmer, "Subtle" is gone because the new default is close to it.
- Fixed: the game crashed on start with most versions of ReShade. If another program changes the
  graphics in a way the mod can't follow, the mod changes nothing and the panel says so.
- Fixed: a saved photo could have about half the blur seen live. It happens when the game renders the photo twice, for example with DLSS
  Ray Reconstruction, and the first round takes more than 3 seconds.
- Fixed: now and then a photo had far too little blur, because the mod read the numbers of another effect of the game.
- Fixed: a photo taken some time after the last one could, in rare cases, come out black.
- Fixed: after a long time in Photo Mode, photos could lose part of the mod's look until the next start of the game.
- The weaker blur that belongs to the moving camera can no longer be used without it, whatever goes wrong during a photo.
- If the game makes a blur pass again during a photo, its own blur no longer gets the mod's numbers.
- On a game version the mod does not know, the mod changes nothing and the panel says so. It used to say "Open Photo Mode to see changes",
  also inside Photo Mode.
- Texts about the aperture no longer name 1 and 100: the range depends on the player's other mods.
- Light discs no longer put a haze over hair and faces, in photos and live. The glow around lights now gets about as much light as in the game
  without the mod. The new slider "Dreamy glow" brings the haze back, from 0 (none) to 1 (as in 1.3.1).
- Fixed: photos with something very near the camera and out of focus look like the live view. Its light discs were twice as wide and patterned,
  and the background showed through it. Photos without such a thing are made as before.
- Fixed: with Solid discs off, the background of a photo came out black when nothing in front was strongly blurred.
- Fixed: short green flashes in the live view with the upscaler off.
- Live view with an upscaler: hair in front of bright lights no longer breaks into blocks and holes.
- Live view: a person blurred close to the camera stays solid and smooth in front of bright lights.

## 1.3.1
- The panel window is now called "3 Background Problem", like the Nexus page.

## 1.3.0
- Presets and sliders act at once. The picture used to follow half a second to a second later, and a photo right after a change had
  to wait. Only Quality, Clean edges and Solid discs still take a moment the first time.
- Clicking fast is safe: the last click counts.
- The panel answers: the active preset is lit, a coloured line says what is going on ("Ready", "Getting ready...", "Turn on depth of
  field in Photo Mode"), and what has no effect right now is greyed out.
- Undo: back to your own settings after trying presets or a reset. Press again to compare.
- Hold an arrow to keep changing a value.
- Autofocus fixed. The game's own autofocus lands behind V, up to a metre when V is near the edge of the picture, and the mod
  corrected that only for eyes well inside it. Now it focuses on the nearest eye, on the back of the head when V looks away, and
  on the body around the middle when the head is not in the picture.
- The mod no longer drops out when V is not in the picture. Presets, aperture and the lens blur of photos had no effect there.
- The panel stays on the screen: with Advanced open it scrolls instead of covering CET's buttons.
- The mod's hotkeys only work in Photo Mode, so a slip elsewhere no longer changes the look unnoticed.

## 1.2.7
- Strong blur no longer darkens the picture. The game measures its automatic exposure after the blur, so lights that were spread
  out pulled the brightness down, by up to half. It is now measured from the sharp picture: every preset is as bright as with the
  mod off, in the live view and in photos.
- Press Space at any time: a photo taken right after a change waits for its shaders behind the "Shaking...hold up" cover.
  Before, it was taken without the lens blur. Building the shaders is also twice as fast, and presets used before are ready at once.
- Changing settings while a photo is taken no longer spoils it. The change is used after the photo.
- Things much nearer than the focus blur like through a real lens, and bright spots on them are clean discs in photos.
  They fell apart into dots.
- The settings no longer jump to the defaults if their file is read while it is being written.

## 1.2.6
- Photos average the light itself instead of finished pictures: light discs are as bright as in the live view, and hair in front
  of lights is clean.
- Small lights are solid discs in photos. They had a dark centre.
- Fewer sparks from ray tracing in photos.

## 1.2.5
- While a Space photo is taken, the shaking picture is dimmed like in the game's own "photo saved" message.

## 1.2.4
- Photos no longer have small white or coloured sparks in hair, lashes and eyes.

## 1.2.3
- Blurred objects in the foreground (a gun, a hand) keep a clean soft edge in front of bright lights. It was ragged.
- Autofocus on the eyes also works in extreme close-ups.

## 1.2.2
- Photos show the same light discs as the live view: size, rim, cat-eye and blades.

## 1.2.0
- The aperture slider sets the sharp range as well as the blur, 1 to 100, in the live view and in photos.
- Follows Photo Mode's autofocus on/off state.
- No more stair steps on edges in the live view at low aperture.

## 1.1.0
- Photos blend 25 camera positions across the lens.
- Autofocus on the nearest eye.
- No more ghost line around sharp subjects.

## 1.0.0
- The vanilla focus distance slider starts at 0.10 m.
- Presets, cat-eye, oval discs, disc edge, colour fringe.

## 0.1.4 to 0.1.6
- First test versions.
