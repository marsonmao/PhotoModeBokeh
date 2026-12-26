# What this mod has to be

1. **What you see is what you get.** Every change shows in the live view right away, and the photo matches it.
   - The same in both: blur size, disc shape, what is sharp, glow, and brightness (apart from the difference the game already has).
   - May be better in the photo: cleaner hair and edges, less noise.
2. **As simple as the game's own Photo Mode.** Install one mod, adjust in the game, press Space. No extra programs, no noticeable slowdown.
3. **Looks like a real camera lens, clearly better than the game's blur.** Natural blur in the background and the foreground, what is in focus
   is crisp, no artifacts.

Every change names the requirement it serves. If it makes one of them worse, even a little, the maintainer decides before it is built.
A test compares the live view with the photo of the same build, and both with the unmodified game. "Same as the last version" is not enough.
`tests/release_check.py` refuses a release without proof from the game for all three: `req-1-same`, `req-2-simple`, `req-3-lens`.
