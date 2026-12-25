# Work beneath programs that wrap the graphics device

**Decision:** at start the plugin asks the graphics device for the device its own children belong to, until nothing lies deeper, and
places its hooks there. Own objects are always created through the device itself, never through a stored function pointer.

**Why:** ReShade as `dxgi.dll` hands out its own device object with the real one inside, but its pipeline library answers with the real
one. The plugin took the function from the first and the object from the second. ReShade then read its own fields from an object that is
not its own: crash on start with 44 of 48 ReShade versions from 5.9.2 to 6.9.1.

**Trade-off:** ReShade add-ons don't see the few passes the plugin adds. Whoever wraps the device after the start makes no difference.
If the device cannot be followed, or a function the plugin needs cannot be hooked, the plugin removes its hooks and the panel says
"Can't work with this graphics setup".

**Rejected:** only calling through the object (hooks would still sit in the wrapper's code, and wrapped and real objects would mix), and
recognising ReShade by name or by its private interface (other programs wrap too).
