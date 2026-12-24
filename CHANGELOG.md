# Changelog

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
