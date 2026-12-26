# How changes get in

**`main` is the one shared line.** It always builds, passes the tests and could be released. Everything that applies to the whole project
(requirements, rules, docs) lives here, and every new branch starts from here.

**A branch holds one change:** `feature/<name>` for something new a player can see or use, `fix/<name>` for one bug. It is short-lived: merge it
into `main` as soon as it is done, then delete it. Don't collect several changes in one branch, and don't keep shared docs in one.

| Change | How it gets into `main` |
|---|---|
| Docs only | directly |
| Tests or tools only | pull request, offline tests pass |
| Anything the player gets | pull request, offline tests pass and it was seen working in the game |

**A pull request** covers one change and says: what the player notices, which requirement it serves, what it could make worse, and the test
results with pictures of live view, photo and the unmodified game. It is a draft until all of that is there. The maintainer approves the
merge.

**Done means:** it serves one of the [requirements](docs/REQUIREMENTS.md) and harms none, a bug fix has a test that failed before, the code is
DRY and lean, and `CHANGELOG.md` says what the player notices.

**A release** is a tag on `main` (`v1.3.1`), never a branch of its own. The exact zip is tested in the game first: live view, photo,
the unmodified game and the last release side by side, for each requirement (no worse than the last release
in any of them). The maintainer decides when.
**Versions:** the last number for fixes, the middle one for new features.
