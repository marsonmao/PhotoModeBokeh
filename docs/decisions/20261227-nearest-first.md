# The nearest things fill the lens first

**Problem:** the near layer added up everything in front of the focus and divided by the sum. Ground a little blurred took its full share, so a
strongly blurred person in front of it kept 44 % where a lens gives 66 %: a dark hole beside the arm, a visible outline.

**Decision:** each point of the lens sees only the nearest thing. If the shares add up to more than the lens, the excess is taken from what is
further away: a tap gives up a part that grows with (1 - its blur / the largest blur nearby) squared. No threshold, and nothing changes where
the shares fit.

**Rejected:** a fixed border between near and far, equally good but one more number to choose.

**How it is measured:** `tests/person.cpp` compares the share of a made-up person with a calculated lens. A recorded frame can't show what is
behind a person. A calculation that leaves this hole empty and divides by what it did see makes the person solid up to a sharp outline, which
looked like a second defect of the mod.
