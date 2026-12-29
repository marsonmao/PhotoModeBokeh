import glob, hashlib, json, os, re, sys
bad = False
def check(ok, what):
    global bad; print("ok   " if ok else "FAIL ", what); bad |= not ok
text = open("docs/BUGS.md", encoding="utf-8").read(); rows = [[c.strip() for c in l.strip("|\n").split("|")] for l in text.splitlines() if l.startswith("| ")][1:]
known = set(re.findall(r"^- \*\*([\w-]+):\*\*", text, re.M)); sha = hashlib.sha256(b"".join(open(f, "rb").read() for f in ("build/PhotoBokeh.dll", "build/PhotoBokeh.hlsl", *sorted(glob.glob("src/cet/**/*.lua", recursive=True))))).hexdigest()[:16]
tests = "".join(open(f, encoding="utf-8").read() for f in glob.glob("tests/*.cpp") + glob.glob("tests/*.py") + glob.glob("tests/*.sh")); accepted = set(sys.argv[2:]); path = sys.argv[1]; done = json.load(open(path, encoding="utf-8")) if os.path.exists(path) else {}
check(done.get("build") == sha, "in-game results are for this DLL, shader and panel (%s)" % sha)
for need in ("req-1-same", "req-2-simple", "req-3-lens"):
    r = done.get(need, {}); check(r.get("pass") is True and bool(r.get("note")) and os.path.exists(r.get("picture", "")), "requirement seen in game, no worse than the last release: " + need)
for id, bug, offline, game, status in rows:
    check(status == "fixed" or id in accepted, "%s: %s%s" % (id, status, ", accepted for this release" if status != "fixed" and id in accepted else ""))
    check(offline.split(": ")[-1] in tests if offline else status != "fixed", "%s: offline test %s" % (id, offline or "still missing"))
    if status == "fixed":
        for g in filter(None, re.split(r",\s*", game)): check(g in known and done.get(g, {}).get("pass") is True and os.path.exists(done[g].get("picture", "")), "%s: seen good in game (%s)" % (id, g))
sys.exit(bad)
