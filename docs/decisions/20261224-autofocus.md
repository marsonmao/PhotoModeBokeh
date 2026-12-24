# Autofocus on what the picture shows

**Decision:** focus on the nearest visible eye, else the back of the head, else the body parts in the picture. With nobody in the
picture the game's distance is kept. Manual focus is never changed.

**Why:** the game focuses at the straight-line distance to the head, but blur goes by depth. That put the focus 0.4 to 1 m behind a
character away from the middle of the picture.

**Trade-off:** the panel has to send the positions of the characters to the plugin all the time, and the order of the points must match
on both sides (`tests/lua.sh` checks it).
