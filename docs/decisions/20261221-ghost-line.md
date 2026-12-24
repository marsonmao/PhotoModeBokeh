# Our own prep and composite passes

**Decision:** replace all of the game's blur passes, not only the blur itself.

**Why:** the pale ghost line around sharp subjects starts before and after the blur. The game gives a block of colour a single depth sample, so
edge colours leak into the background. In the live view it then decides per coarse depth pixel what stays sharp.

**Trade-off:** more passes to recognise per game version, and the live view needs a filter to scale the mask up.
