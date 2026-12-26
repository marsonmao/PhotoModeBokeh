# How changes get in

**`main` is the one shared line.** It always builds, passes the tests and could be released. Everything that applies to the whole project
(requirements, rules, docs) lives here, and every new branch starts from here.

**A branch holds one change:** `feature/<name>` for something new a player can see or use, `fix/<name>` for one bug. It is short-lived: merge it
into `main` as soon as it is done, then delete it. Don't collect several changes in one branch, and don't keep shared docs in one.

**One bug fix at a time.** Fix it, test it, merge it, then start the next one.
- Another bug found on the way goes on the list, not into the branch. The only exception: the branch itself caused it.
- Keep a pull request small enough to review in one sitting. If it grows past one fix, split it.
- A release may hold a single fix. Merged fixes go out soon, they don't wait for more to join them.
- Why: 1.3.2 collected over ten fixes in one pull request. That made it slow to finish, hard to review and easy to break.

| Change | How it gets into `main` |
|---|---|
| Docs only | directly |
| Tests or tools only | pull request, offline tests pass |
| Anything the player gets | pull request, offline tests pass and it was seen working in the game |

**A pull request** covers one change and says: what the player notices, which requirement it serves, what it could make worse, and the test
results with pictures of live view, photo and the unmodified game. It is a draft until all of that is there. The maintainer approves the
merge.

**Before/after pictures** always look the same, one picture per fix:
- On top: a number and the plain name of the fix. The text uses the same numbers.
- Columns: Vanilla, Before (last release), After (this fix). Rows: live view, photo. Same camera place and settings in all six.
- A red box marks the problem in Before, a green box the same spot in After. No green box where a gap is left: the title says so.
- Plain words only, no file or build codes. A missing shot says "no picture".

**Done means:** it serves one of the [requirements](docs/REQUIREMENTS.md) and harms none, a bug fix has a test that failed before, the code is
DRY and lean, and `CHANGELOG.md` says what the player notices.

**A release** is a tag on `main` (`v1.3.1`), never a branch of its own. The exact zip is tested in the game first: live view, photo,
the unmodified game and the last release side by side, for each requirement (no worse than the last release
in any of them). `tests/release_check.py` checks that proof. The maintainer decides when.
**Versions:** the last number for fixes, the middle one for new features.
