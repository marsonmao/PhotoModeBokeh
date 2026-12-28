# Clean edges and Solid discs are always on

**Decision:** the two checkboxes under Advanced are gone, with the hidden settings behind them (`edge_fix`, `prep_split`, `debug_view`).
The mod always draws clean edges and solid discs, which was the default in every release.

**Why they existed:** to compare by eye, in the running game, while the live blur was being built. That is done: tests and recorded scenes
check it now.

**Why remove them:** off only made the picture worse. No clean edges = the pale outline that vanilla has, no solid discs = speckles. They
caused three bugs, one of them never fixed (close objects wrong in the live view with Solid discs off), and most of the conditions
in the blur shaders existed for them. Fewer combinations = fewer places where a change can break something unseen.

**Trade-off:** who liked the slightly crisper, speckled discs loses them. No player has mentioned using either option.
Old settings files still load; the two values are ignored.
