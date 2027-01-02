# Things you look through get a blur of their own (2027-01-02)

**Decision:** holograms you wear or look through are taken out of the picture before the blur, blurred by their own distance and laid back on
top. The background behind them is blurred by its own. The same in the live view and in photos, no new option.

**Why they were never in focus:** the blur reads one distance per pixel, that of the solid thing behind. The game draws a hologram's own
distance into another picture, which the blur does not read.

**The rule:** a thing belongs to the layer if the game draws it three times over: its distance alone into a picture of its own, then its light with the
blend "light + background x what comes through". Nothing looks at what the thing is, its size or how far it is. Of the game's 381 materials only the
holograms do this. Glass and coloured filters use another blend, cloaks write their distance themselves: both stay as they were.

**How:**
1. Right after the game draws such a thing, the same call is repeated twice: into an empty picture (its light and what comes through)
   and into an empty distance picture (`src/passes/SeeThroughDraws.h`).
2. Background = picture - layer, divided by what comes through. The picture is finer than the layer, so both parts stay within what the 3 x 3
   layer pixels around allow (`src/shaders/see_through.hlsl`).
3. The game's near and far layers get the background, the thing itself is blurred on its own and goes on top. Solid things in front hide it.
4. A photo that has to wait for its shaders waits for the layer's too, and what the layer last saw does not grow old meanwhile. So a wait
   never costs the photo its layer.

**When anything is unknown, the frame stays as it was:** unknown pipeline, target or distance, another program drawing inside one of these
calls (rain mods do), a new size. Before a pipeline is used for the first time, its copy is compared with what the game drew; if they differ by
more than 2 % in over 0.1 % of the pixels, the layer stays off.

**Measured** in four test scenes, as the share of the hologram that is clearly off a calculated lens (more than 20 of 255):

| | Live, before | Live, now | Photo, before | Photo, now |
|---|---|---|---|---|
| Hologram in focus, lights far behind | 7.5 % | 0.4 % | 6.1 % | 0.7 % |
| Background in focus, hologram close | 11.3 % | 0.1 % | 5.0 % | 0.0 % |
| V in focus, hologram in front | 8.4 % | 0.5 % | 0.0 % | 0.0 % |
| V in focus, hologram behind | 0.3 % | 0.2 % | 0.0 % | 0.0 % |

**Cost** at 3840 x 2160 on an RX 7900 XTX, only while a hologram is in view: 0.8 to 0.9 ms for cat ears, 1.2 ms for a third of the picture, if the
game draws 1280 x 720. From 1920 x 1080: 0.9 to 1.6 ms. Without upscaling: 2.5 to 4.4 ms.

**Rejected:**
- The hologram's distance for the whole pixel: the background gets its blur too, so 2 to 20 times as many pixels are wrong.
- All see-through things: glass has no distance of its own in the game.

**Limits:** the light of glass and particles in front of a hologram is blurred like the background. Two holograms behind each other share the
distance of the nearer one. Live, fine lines seen through a blurred hologram can shimmer faintly, and a tiny bright light behind a sharp one can
leave a faint speck.
