# Photo Mode Bokeh

Better depth of field for Cyberpunk 2077's Photo Mode: round, clean light discs and crisp hair and edges, live while
you frame the shot and in the photo you save. One mod, no ReShade, and photos are taken with the game's own key.

*Unofficial fan work, not approved or endorsed by CD PROJEKT RED.*

## Features

- Solid light discs instead of the game's soft smear: round or 5 to 9 blades, cat-eye, tall oval (anamorphic),
  soft or bright rim, colour fringe, five presets.
- Starbursts: rays around bright lights, as many as the blades of the aperture give in a real lens.
- Photo Mode's own **aperture** sets the blur and the sharp range: lowest = razor thin, highest = everything sharp.
- Autofocus that lands on V: the nearest eye, the back of the head, or the body when the head is not in the picture. The vanilla **focus distance** slider starts at 0.10 m.
- Photos blend 22 camera positions across the lens, for cleaner hair and edges at no extra photo time.
- No pale ghost outline around sharp subjects.

## Requirements

- Cyberpunk 2077 **2.31**, **2.5** or **2.51** (PC). On other versions the mod changes nothing.
- [RED4ext](https://github.com/WopsS/RED4ext) and
  [Cyber Engine Tweaks](https://github.com/maximegmd/CyberEngineTweaks) for that game version

Tested on an AMD Radeon RX 7900 XTX.

## Install

Install the release zip with Vortex, or extract it into the game folder (the one that contains `bin`).

To uninstall, delete `red4ext/plugins/PhotoBokeh` and `bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh`.

## Use

Open Photo Mode and turn on its depth of field. Open the Cyber Engine Tweaks overlay to see the **3 Background Problem**
panel; every change shows at once. Rest the mouse on a **(?)** for help. Close the overlay and take the photo as usual.

If something goes wrong, look at `red4ext/plugins/PhotoBokeh/PhotoBokeh.log`.

## Build

Needs Git Bash, Python 3 and [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases) (built with 20261215, ucrt, x86_64).

```bash
git clone --recursive <this repo>
echo 'LLVM_MINGW=/c/path/to/llvm-mingw' > local.env   # optional: PYTHON=..., GAME_DIR=..., CLANG_FORMAT=...
bash build.sh       # build/PhotoBokeh.dll
bash package.sh     # release zip in dist/
bash deploy.sh      # copy the build into the game
```

Offline tests: `pip install numpy opencv-python lupa`, then `bash tests/all.sh` (about 2 minutes, reads the installed game's
exe but never changes it).

`bash tests/scenes.sh` shows what changed since the last release on scenes captured from the game (about 2 minutes, real graphics card). A
clean-up must change nothing (`tests/hlsl_check.py NEW OLD` shows whether two shaders compile to the same code); a fix shows its
pictures in the pull request. The captures hold game data, so they are not in this repo: set `SCENES=...` in `local.env`.

The code is built in layers. A layer uses only those below it (`tests/layers.sh` checks this):

| Folder | Content |
|---|---|
| `src/plugin/`, `src/PhotoBokeh.cpp` | start and stop, status, the thread that reads settings and builds shaders |
| `src/hooks/` | where the game's calls arrive and which pass gets them |
| `src/passes/` | what we add to a frame: blur, hair, exposure, bloom, averaging in real light |
| `src/photo/` | a Space photo from the key press to the saved picture |
| `src/game/` | what we know about the game: its versions (`Games.h`), its shaders, its graphics device |
| `src/lens/` | settings, lens maths, autofocus: no game and no graphics card |
| `src/base/` | log, version |
| `src/shaders/` | the blur itself, one file per job; the build joins them into `PhotoBokeh.hlsl`, compiled when the game runs. `light`, `meter` and `near` are built into the DLL |
| `src/cet/init.lua` | the panel and the focus slider |
| `tests/` | offline tests |

How it works: [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md). Details: [docs/INTERNALS.md](docs/INTERNALS.md). Why it is built this way: [docs/decisions](docs/decisions). Versions: [CHANGELOG.md](CHANGELOG.md).

## Credits

- Frans Bouma (Otis) and Pascal Gilcher (Marty McFly): the idea of blending many camera positions across the lens comes
  from their [IGCSDOF](https://opm.fransbouma.com/igcsdof.htm). This mod has its own implementation and shares no code.
- [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu.
- [RED4ext](https://github.com/WopsS/RED4ext) and its SDK by WopsS, for the plugin interface.
- [Cyberpunk Scripts](https://github.com/CDPR-Modding-Documentation/Cyberpunk-Scripts) by the CDPR Modding Documentation
  project, as a reference for Photo Mode's menu.

## License

MIT, see [LICENSE](LICENSE). Third-party parts keep their own licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
