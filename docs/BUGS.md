# Bugs that must not come back

Every bug found by a user or by us gets a line here before it is fixed. `Offline` is the test that failed before the fix and runs with
`tests/all.sh`. `In game` is a check on the exact DLL of a release. `tests/release_check.py` blocks a release while a bug is open or a
check is missing.

| Id | Bug | Offline | In game | Status |
|---|---|---|---|---|
| half-blur | Photo has less blur than the live view: the moving camera is off, but its half-strength look is on | run: random photos | photo-normal, photo-twice | fixed |
| wrong-hint | Unsupported game version: the panel says "Open Photo Mode" inside Photo Mode | run: unknown game version | | fixed |
| hair-light | Live view with an upscaler: thin hair disappears in front of bright lights | | live-hair | open |

## In-game checks

- **photo-normal:** path tracing, 4K. Live screenshot and Space photo from the same place: light discs have the same size.
- **photo-twice:** the same with the photo rendered twice, first round longer than 3 s, as with ray reconstruction. Log: "photo starts again
  (second pass), on". Same picture as photo-normal.
- **photo-vanilla:** the same place with the mod off. Every preset has to differ clearly from it.
- **live-hair:** thin hair in front of a bright light, upscaler at its lowest quality and off, next to vanilla. Not worse than vanilla.
