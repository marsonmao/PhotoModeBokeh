# Starburst: the light an aperture with blades really sends out (2026-12-29)

**Decision:** the slider "Starburst" (0 to 8, 0 = off, 1 = a real lens) draws rays around everything brighter than white, with one rule for all
pixels, as the last step of the blur. The same in the live view and in the finished average of a photo.

**From the lens:** light bends at the straight edges of the blades. Each edge gives two rays, at right angles to it: as many rays as
blades if their number is even, twice as many if it is odd. A round aperture spreads the same light evenly, so it shows no rays.
The part of a light that lands further than r away is 2 x wavelength x f-number / (pi^2 x r). For full frame (24 mm high) and green light that is
0.000074 / r at f/16, with r in picture heights. So the rays grow with the aperture value and fade with the square of the distance. Red
spreads a little further than blue.

**How it is drawn:** 1 / r^2 is the sum of five fading trails, 4 % off up to the full width of the picture. A trail needs one step per
pixel however long the ray is. Lines are cut into blocks of 64 steps that run side by side: first each block alone, then the light arriving from the
blocks before it. The rays are drawn at about 720 lines, live and in photos: 1080 lines look the same.

**Cost** on an RX 7900 XTX: 1.4 ms per frame at 2560 x 1440 with 6 blades, 2.8 ms with 9. Nothing at 0.

**Rejected:**
- The game's own glow as the source: its first step cuts lights off at 7, so a lamp and the sun would get the same star.
- Rays by lamp size or distance: a lens knows neither.

**Limits:** at 1 only very bright, small lights show a star, as in a photo. Rays of lights outside the picture are missing.
