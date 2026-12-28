# How changes get in

**`main` is the one shared line.** It always builds, passes the tests and could be released.

**One branch, one change, one small pull request:** `feature/<name>` or `fix/<name>`, started from `main`, merged when done, then deleted.
Fix one bug at a time. Another bug you find goes on the list, unless the branch caused it. (1.3.2 held over ten fixes: slow, hard to review,
easy to break.)

| Change | Needed to get into `main` |
|---|---|
| Docs only | the docs review below, then push directly |
| Tests or tools (docs may be included) | pull request, offline tests pass |
| Anything the player gets | the same, seen working in the game, and the maintainer's yes |

**Docs review, before every push that touches docs:** is each fact in one place only, and is every word needed? Aim for half the length with
no meaning or goal lost. Deleting or rewording usually beats adding.

**A pull request says** what the player notices, which [requirement](docs/REQUIREMENTS.md) it serves, what it could make worse, and the test
results with the before/after pictures. It is a draft until that is complete.

**Before/after pictures,** one per fix:
- A number and the plain name of the fix on top; the text uses the same numbers. No file or build codes.
- Columns Vanilla, Before (last release), After. Rows live view, photo. Same camera place and settings in all six; a missing one says
  "no picture".
- Red box: the problem in Before. Green box: the same spot in After, only if it is fixed; if not, the title says so.

**Done means:** no requirement is harmed, a bug fix has a test that failed before, the code is DRY and lean, formatted
(`python tests/format.py <clang-format>`), and `CHANGELOG.md` says what the
player notices.

**A release** is a tag on `main` (`v1.3.1`), whenever the maintainer decides; one fix is enough. The exact zip is first compared in the game
with vanilla and the last release, live view and photo, for each requirement. `tests/release_check.py` checks that proof. Last number of the
version: fixes. Middle: features.
