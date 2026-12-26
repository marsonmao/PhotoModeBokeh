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
| 16 to 31 | unused | look settings, `g_look`, last one 1 = valid. Live: 29 = the last frame's hair mask still counts, 30 = pixels in its buffer |

- The limits are 20 % before and behind the focus. Their ratio is then 1.5. When the autofocus has lost its target they are equal.
- `parse_dof` rejects changed constants, so they are changed once. The game writes fresh ones for every frame.
- Other passes have 256 bytes that start with a texel size too, one of them only ones after it. The blur's own have float 9 times float 1,
  divided by float 13, equal to 0.008. While those are around (3 s), nothing else is read or changed.
  Later, floats 2 and 3 must be 0: the lens flare and the glow have a second texel size there. Its block of ones made photos weak, and our lens
  in it gave green flashes, most without an upscaler.
- The buffers are found by their mapped address. An object attached to each buffer removes the entry when the game frees it.
- Look settings reach only the first and last pass. The passes in between read them from 6 texels of the layers, divided by 1024 and with
  alpha -1, so that they never count as a colour.

## Passes

- **Prep:** the game labels a 4x4 block of colour with one depth sample, which smears the colour of sharp edges into the background.
  Here every sample gets its own CoC, and each layer takes only its own samples.
- **Gather:** a fixed lattice of rings, 61, 91 or 127 taps. The number is compiled in, a loop of unknown length takes a third longer. One texel
  per tap, because a filtered tap mixes sharp and blurred across an edge. Behind the focus every pixel blurs with its own size.
- **Fill:** a small disc of one lattice cell closes the gaps between the taps, weighted by how much light each neighbour collected.
- **Composite:** in the live view depth is coarser than colour and jittered. Its mask is scaled up along the edges of the colour
  picture (hair coverage around the pixel, then the closest colour), or hair in front of lights breaks up. Photo frames have full-resolution depth.
- **Hair mask:** averaged over frames while the picture stands still, one frame each while it moves (`HISTORY`, `History.h`). Every
  colour pixel has three shares: sharp, slightly blurred, background. Buffer: 16 bytes with the picture size and a frame counter, then per colour pixel 9 bits sharp, 9 bits slightly
  blurred, 2 bits edge, 7 bits brightness, 5 bits age. Edge 0 = no edge here, the second field then holds the pixel's own blur / 80. The far
  layer's alpha carries four codes of 0 to 12, base 13, as a negative half float. Code 0 = no edge, the composite uses the pixel's own depth.
  Code 1 = stays sharp. See `docs/decisions/20261225-hair-over-lights.md`.
- **Slightly blurred hair** goes into the near layer, over the blurred background. The low 5 bits of its CoC are its share there, 31 = really in
  front of the focus. The near layer's alpha is negative where this hair lies: it may not cover sharp pixels. Only while depth is coarser than colour.
  They make the radius up to 3 % wrong, so radii within 3 % of the largest nearby count as equal to it (`RadiusOf`), or the near layer never covers fully.
- **Hidden background:** under a near object the live far layer looks for background up to 2.2 times the near radius + 3 texels away, but not much further than the nearest it finds. Whatever is blurred at most half as much counts as background too, also in front of the focus; skipping it lets a sign behind it shine onto the person. Photos: radius + 3, and nothing in front of the focus counts.
- Background is only what has more than half of the largest blur (`Deep`), so twice the focus distance or further.
- `RUN` writes a pass out twice. The compiler removes all disc shaping from the copy for plain round discs.
- Clean edges off = `EDGE_FIX 0` and `PREP_SPLIT 0`: the game's own rules.

## Photos

- 8 warm-up frames, then 25 that count. Lens points must not start in the warm-up, the game's lights still settle there. Up to 8 s can
  pass between the two.
- `lens_order` in `MultiView.h` and `LENS_ORDER` in the shader must match, and so must `cell_samples` and `CellProfile`.
- Every frame fills its own share of the disc. Without that, 22 soft spots add up to a disc with a soft rim.
- A frame's sharp zone is moved back into place (`ZoneUv`), otherwise the moving camera blurs it.
- A spark that only one lens point saw counts at most twice the next brightest frame. Sharp things are averaged as seen on screen, so one odd
  frame changes a pixel by 1/22 of white at most.
- Settings and shaders stay as they are while a photo is taken.
- The cover is a separate click-through window with its own thread, because the game's UI and CET stand still during a photo. Its darkness and fade are
  measured from the game's "photo saved" screen.
- The three places in the game's code (camera update, frame adder, finish) are found by byte patterns. All three or none.

## Plugin

- A game shader is recognised by bytes 4 to 19 of its container. All passes must be found and rebuilt, or none is replaced.
- Replaced pipelines are released with a delay, the graphics card may still use them.
- File times move in steps of up to 16 ms. A settings file younger than that is read again, or the second of two fast clicks is lost.
- The averaging and the exposure pass run between the game's own compute passes. They put its root arguments back afterwards.
- **Glow** (`Bloom.h`): the game makes smaller and smaller copies of the picture, 9 samples each, and limits the brightest channel (`kBloomHash`).
  `bloom_take` reads the picture after the composite and compares it with a sharp copy (`Meter.h`), both under the game's own limit: a small lamp loses much of
  its light there, a large disc does not. In cells of 15x15 it adds up the light the discs gained and the
  lamps lost, in a window as wide as the blur, and keeps only that share of the gain. `bloom_put` scales the largest of the game's copies. Pixels that the
  blur did not change stay exactly the same. In photos the sharp copy is averaged over the lens points. If the game's shader is not found, the glow stays as it is and
  the log says so once; the blur does not depend on it.
- If the averaging in real light fails once, photos use the game's averaging until the next start.

## Panel

- CET has no eye positions. The eyes are at a fixed place on the head slot. There is no slot at the knee, so legs are halfway between hips and foot.
- The game hides the focus distance row while its autofocus is on. That is how the panel knows.
- Live state (`photo_mode`, `focus_view`, `bodies`, `autofocus`) is written to `settings.json` but never restored from it.

## Hidden settings

For tests, added by hand to `settings.json`:

| Key | Meaning |
|---|---|
| `debug_view` | 1 = own CoC, 2 = tile CoC, 3 = no blur |
| `edge_fix`, `prep_split` | -1 = follow Clean edges, else 0 or 1 |
| `gap_fill`, `gap_edge`, `gap_gain`, `gap_cells` | size, disc edge, highlight boost and disc sharing of a photo frame's own blur |
| `mv_light` | 0 = the game's own averaging |
| `mv_light_gpu` | 0 = average the finished pictures |
| `mv_calm` | 0 = keep sparks |
| `mv_lag` | frames that drawing runs behind the camera update |
| `meter` | 0 = the game's exposure, and the glow is not corrected either |
| `hair` | 0 = the hair mask comes from one frame |
| `log_frame_time` | 1 = log the mean frame time |

`METER_SHADER` in `local.env` can point to the game's own exposure shader, then `tests/meter.sh` checks against that one too.
