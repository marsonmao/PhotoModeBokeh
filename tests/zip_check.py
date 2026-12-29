import glob, os, re, sys, zipfile
src = open("src/base/Version.h", encoding="utf-8").read(); bad = False
def check(ok, what):
    global bad; print("ok   " if ok else "FAIL ", what); bad |= not ok
ver = ".".join(re.search(r"#define PB_VERSION_%s (\d+)" % k, src)[1] for k in ("MAJOR", "MINOR", "PATCH"))
top = re.search(r"^## (\d\S*)", open("CHANGELOG.md", encoding="utf-8").read(), re.M)[1]; check(top == ver, "newest version in the changelog is %s (%s)" % (ver, top))
newest = max(os.path.getmtime(f) for f in glob.glob("src/**/*.cpp", recursive=True) + glob.glob("src/**/*.h", recursive=True))
check(os.path.getmtime("build/PhotoBokeh.dll") >= newest, "the DLL is newer than its sources")
R, C = "red4ext/plugins/PhotoBokeh/", "bin/x64/plugins/cyber_engine_tweaks/mods/PhotoBokeh/"
want = {R + "PhotoBokeh.dll": "build/PhotoBokeh.dll", R + "PhotoBokeh.hlsl": "build/PhotoBokeh.hlsl", R + "LICENSE": "LICENSE", **{C + f[8:].replace("\\", "/"): f for f in glob.glob("src/cet/**/*.lua", recursive=True)},
        R + "THIRD_PARTY_MinHook_LICENSE.txt": None, R + "THIRD_PARTY_MinGW-w64_LICENSE.txt": None}
path = "dist/PhotoModeBokeh_v%s.zip" % ver
if not os.path.exists(path): print("      no zip for %s yet" % ver); sys.exit(bad)
z = zipfile.ZipFile(path); check(set(z.namelist()) == set(want), "%s has exactly the %d files of a release" % (path, len(want)))
old = [n for n, f in want.items() if f and n in z.namelist() and z.read(n) != open(f, "rb").read()]; check(not old, "and they are the current ones %s" % old); sys.exit(bad)
