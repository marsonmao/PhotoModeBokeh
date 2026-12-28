import pathlib, re, sys
LAYERS = ["base", "lens", "game", "photo", "passes", "hooks", "plugin"]
SRC, bad = pathlib.Path("src").resolve(), 0
for file in sorted(SRC.glob("*/*.h")):
    layer = file.parent.name
    for name in re.findall(r'^#include "([^"]+)"', file.read_text(encoding="utf-8"), re.M):
        used = (file.parent / name).resolve()
        if name == "MinHook.h":
            continue
        if LAYERS.index(used.parent.name) > LAYERS.index(layer):
            bad = 1
            print(f"FAIL {layer}/{file.name} uses {used.parent.name}/{used.name}, a layer above it")
print("FAIL" if bad else "ok  ", "each layer uses only those below it:", " < ".join(LAYERS))
sys.exit(bad)
