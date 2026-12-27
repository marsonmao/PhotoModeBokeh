# The camera of a photo moves as far as the live blur reaches

**Problem:** close to the camera a photo moved its camera only 15 %, long before the live blur reached its limit. Signs behind a person
washed over the head, where a lens shows the head.

**Decision:** the camera moves fully until the nearest thing would blur more than the live view can (80 texels), then `1 / over`: that thing
moves exactly to the edge of the live disc. Each frame's share of the disc uses the way a thing really moves in the picture, so everything
beyond the limit ends there too. No other number, no jump at the limit. What an object hides is guessed as in the live view.

**Rejected:** changing the camera alone. A disc is then `1 + way * (over - 1)` times as wide as live and only fits if the camera stands still.

**Price:** behind a near person a photo shows what the live view can't see, so with bright signs there the two differ, and the photo is right.
Two tests asked for the live view's guess there; they now compare with a calculated lens.
