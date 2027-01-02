# Internals

Facts about the game and the code that are not visible in the code itself. Start with [HOW_IT_WORKS](HOW_IT_WORKS.md).

## Units

- `max_radius`, `EDGE_SOFT`, `SMALL_BLUR`: texels of the half-resolution blur layer. `strength`: blur relative to the game's own.
- `sharp_depth`: percent of the focus distance on each side, at aperture 16. Each doubling of the aperture value adds the same amount.
- CoC (circle of confusion) = blur size of a pixel. A pixel's own CoC is in the layer's alpha. The tile CoC is the largest one nearby.

## The game's blur constants

Each pass gets 256 bytes, of which the game uses 14 floats:

| Float | Game | After `set_lens` |
|---|---|---|
| 0, 1 | texel size in uv | same |
| 4 to 7 | near slope, near limit, far slope, far limit | shift x, focus, blur at infinity, shift y |
| 8, 9 | largest CoC, CoC to texels | blur at infinity, same |
| 10 | not needed by us | sharp zone, part of the focus distance |
| 11 | 0 | -1 = live view, -2 - n = photo frame n |
| 12, 13 | used part of the buffer | same |
| 16 to 31 | unused | look settings, `g_look`, in the order of `LOOK_` in `Look.h` |

- The limits lie 20 % before and behind the focus (ratio 1.5). They are equal when the autofocus has lost its target.
- The game writes fresh constants every frame. `parse_dof` rejects changed ones, so they are changed once.
- **Telling them from other passes,** which also have 256 bytes starting with a texel size: float 9 x float 1 / float 13 = 0.008. For 3 s after
  such a block nothing else is touched; later, floats 2 and 3 must also be 0 (lens flare and glow have a second texel size there). A wrong
  match gave weak photos and green flashes.
- Buffers are found by their mapped address. An object attached to each one removes the entry when the game frees it.
- The passes in between read the look settings from 6 texels of the layers, divided by 1024 and with alpha -1, so they never count as a colour.

## Passes

| File in `src/shaders` | Job |
|---|---|
| `settings` | switches, the constants, the look sent along in the layers |
| `lens` | shape and brightness of a light disc |
| `gather` | collects the light of a disc, in front of and behind the focus |
| `fill` | closes the gaps between taps |
| `blur_size` | how much a depth is blurred, and where it lands |
| `hair` | hair share of a pixel, from this frame and the last ones |
| `first_pass` | the picture into a near and a far layer |
| `last_pass` | layers and sharp picture together again |
| `see_through` | holograms: apart from the background, blurred on their own |

They are joined in this order (`SHADER_PARTS` in `env.sh`); a file only uses the ones above it. An error names a line of `build/PhotoBokeh.hlsl`.

- **Prep:** the game gives a 4x4 block of colour one depth sample, which smears sharp edges into the background. Here every sample has its own
  CoC, and each layer takes only its own samples.
- **Gather:** rings of 61, 91 or 127 taps, compiled in (a loop of unknown length takes a third longer). One texel per tap: a filtered tap mixes
  sharp and blurred. Behind the focus every pixel blurs with its own size.
  In front of the focus the nearest things fill the lens first. What is further away gets only the part they leave open, not its full share.
- **Fill:** a disc of one lattice cell closes the gaps between taps, weighted by the light each neighbour collected.
- **Composite:** live, depth is coarser than colour and jittered, so its mask is scaled up along the edges of the colour picture. Photo frames
  have full-resolution depth.
- **Hair mask** (`HISTORY`, `History.h`; why: [hair over lights](decisions/20261225-hair-over-lights.md)): one word per colour pixel, packed and read
  only by `HAIR_WORD` and the `HAIR_` names. Edge 0 = no edge here, soft is then the pixel's own blur / 80. The far layer's alpha carries four codes
  (`FarOfCodes`): 0 = no edge, use the pixel's own depth; 1 = stays sharp.
- **Slightly blurred hair** is in the near layer, only while depth is coarser than colour. `HairCoc` packs its share into the CoC; `NearCoc` =
  really in front of the focus. The radius is then up to 3 % wrong, so radii that close to the largest nearby count as equal (`RadiusOf`), or the
  near layer never covers fully. `HairCover` = may not cover sharp pixels.
- **Hidden background** under a near object: live, the far layer searches up to 2.2 times the near radius + 3 texels, but not much further than
  the nearest it finds. Anything blurred at most half as much counts, also in front of the focus, or a sign behind it shines onto the person. If it
  finds none, the object's own colour stands in, averaged over its blur: sharp, tiny lamps on it would show through as dots.
  Photos: radius + 3, and in front of the focus only if the camera moves less because of something near; else its movement shows what is there.
  The less blurred counts more: a wall hides a sign further away. A few sharp samples alone change nothing. At the outline itself the
  background gets the blur right beside it.
- Background has more than half of the largest blur (`Deep`): twice the focus distance or further.
- `RUN` writes a pass out twice; the compiler removes all disc shaping from the copy for plain round discs.

## Photos

- 8 warm-up frames, then 25 that count, up to 8 s apart. No lens points in the warm-up: the lights still settle.
- Must match: `lens_order` in `Lens.h` and `LENS_ORDER` in the shader; `cell_samples` and `CellProfile`.
- Every frame fills its own share of the disc, or 22 soft spots add up to a soft rim.
- A frame's sharp zone is moved back into place (`ZoneUv`), or the moving camera blurs it.
- A spark seen by one lens point counts at most twice the next brightest frame. Sharp things are averaged as seen on screen, so one odd frame
  changes a pixel by at most 1/22 of white.
- The cover is a click-through window with its own thread, because the game's UI and CET stand still during a photo. Its darkness and fade are
  measured from the game's "photo saved" screen.

## Plugin

- A game shader is recognised by bytes 4 to 19 of its container. All passes are replaced, or none.
- Replaced pipelines are released later, the graphics card may still use them.
- File times move in steps of up to 16 ms. A settings file younger than that is read again, or the second of two fast clicks is lost.
- What the plugin remembers about a command list (pipeline, render target) ends when that list starts again: `OnList` in `Commands.h`.
- Averaging and exposure run between the game's own compute passes and put its root arguments back.
- If averaging in real light fails, that photo uses the game's averaging. After three failures in a row it stays off until the next start.

## Panel

- A new setting = one field and one row in `Settings.h`, one row in `SECTIONS` and its text in `TEXT` in `init.lua`. `tests/lua.sh` fails if the
  two sides differ in names, types or defaults.
- CET has no eye positions: the eyes are at a fixed place on the head slot. There is no knee slot: legs are halfway between hips and foot.
- The game hides the focus distance row while its autofocus is on. That is how the panel knows.
- `photo_mode`, `focus_view`, `bodies` and `autofocus` are live state: written to `settings.json`, never restored from it.

## Hidden settings

For tests, added by hand to `settings.json`:

| Key | Meaning |
|---|---|
| `gap_fill`, `gap_edge`, `gap_cells` | size, disc edge and disc sharing of a photo frame's own blur |
| `mv_light` | 0 = the game's own averaging |
| `mv_light_gpu` | 0 = average the finished pictures |
| `mv_calm` | 0 = keep sparks |
| `mv_lag` | frames that drawing runs behind the camera update |
| `meter` | 0 = the game's exposure |
| `hair` | 0 = the hair mask comes from one frame |
| `log_frame_time` | 1 = log the mean frame time |

`local.env` can point to files of the game versions, then the tests use those too: `METER_SHADER_25` and `METER_SHADER_231` (exposure shaders,
`tests/meter.sh`), `GAME_231_EXE` and `GAME_251_EXE` (program files, `tests/run.sh`).

`tests/see_through.sh photo card` compares photos with a calculated lens, `tests/see_through.sh card` measures the time at 4K (a number after it: how
much smaller the game's picture is). Both need the graphics card and the game closed.

`tests/guard.h` checks the Direct3D calls of the `light`, `meter`, `history` and `see_through` tests: states, barriers, copies, ends of buffers.
