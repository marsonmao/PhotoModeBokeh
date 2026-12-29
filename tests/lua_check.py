import glob, json, os, random, subprocess, sys, lupa
L = lupa.LuaRuntime(unpack_returned_tuples=True); src = open(sys.argv[1], encoding="utf-8").read(); bad = False
def check(ok, what):
    global bad; print("ok   " if ok else "FAIL ", what); bad |= not ok
def table(o): return L.table_from({k: table(v) for k, v in o.items()}) if isinstance(o, dict) else o
state, files = {"state": "ready", "version": "x"}, {}
act, seen, disabled, hot, highlighted, texts = {}, {}, [], {}, [], []
def plain(t): return {k: (list(v.values()) if lupa.lua_type(v) == "table" else v) for k, v in t.items()}
def write(name, t): files[name] = t
language, glyphs = ["en-us"], [True]
G = L.globals(); G.py_language = lambda: language[0]; G.py_text = lambda name: open(os.path.join(os.path.dirname(sys.argv[1]), name + ".lua"), encoding="utf-8").read()
G.py_status = lambda: json.dumps(state); G.py_write = write
G.json = L.table_from({"decode": lambda t: table(json.loads(t)), "encode": lambda t: json.dumps(plain(t))})
stack = {"disabled": 0, "color": 0, "width": 0, "repeat": 0, "window": 0}; off = []; photo = [True]; G.py_photo = lambda: photo[0]
def push(k): stack[k] += 1
def pop(k): stack[k] -= 1; assert stack[k] >= 0, k
def control(kind, name): seen[name] = kind; (disabled.append(name) if any(off) else None); return act.pop(name, None) if not any(off) else None
def button(n): a = control("button", n); stack["color"] and highlighted.append(n); return a is not None
def slider(n, v, lo, hi, *_): a = control("slider", n); return (v, False) if a is None else (a(lo, hi), True)
def combo(n, i, names, cnt): a = control("combo", n); assert len(names) == cnt; return (i, False) if a is None else (a % cnt, True)
def checkbox(n, v): assert isinstance(v, bool), n; return (v, False) if control("checkbox", n) is None else (not v, True)
def dis(v): off.append(bool(v)); push("disabled")
def undis(): off.pop(); pop("disabled")
real = {"Begin": lambda *a: (push("window"), True)[1], "End": lambda: pop("window"), "Button": button, "ArrowButton": lambda n, d: button(n), "SliderFloat": slider, "SliderInt": slider, "Combo": combo, "Checkbox": checkbox,
        "CollapsingHeader": lambda *a: True, "BeginDisabled": dis, "EndDisabled": undis, "PushStyleColor": lambda *a: push("color"), "PopStyleColor": lambda n=1: [pop("color") for _ in range(int(n))] and None, "PushItemWidth": lambda *a: push("width"), "PopItemWidth": lambda: pop("width"),
        "PushButtonRepeat": lambda *a: push("repeat"), "PopButtonRepeat": lambda: pop("repeat"), "GetFontSize": lambda: 18, "CalcTextSize": lambda t: 18 * len(t) if glyphs[0] else 9, "GetFrameHeight": lambda: 24, "IsItemHovered": lambda *a: True, "SetTooltip": lambda t: None, "Text": texts.append, "TextColored": lambda r, g, b, a, t: texts.append(t),
        "TextDisabled": lambda t: None, "SetNextWindowSizeConstraints": lambda *a: None, "GetWindowPos": lambda: (0, 280), "SameLine": lambda *a: None, "Spacing": lambda: None, "Separator": lambda: None}
G.ImGui = L.table_from(real); G.py_hot = lambda i, f: hot.__setitem__(i, f)
L.execute('''
now, events = 0, {}
os.clock = function() return now end
io.open = function(name, mode)
    if mode == "r" and name ~= "status.json" and not py_old then return nil end
    return { read = function() return name == "settings.json" and py_old or py_status() end, write = function(_, t) py_write(name, t) end, close = function() end } end
registerForEvent = function(n, f) events[n] = f end
registerHotkey = function(id, _, f) py_hot(id, f) end; ObserveAfter = function(_, _, f) added = f end; Override = function() end
-- one character: head at 1 2 3, looks along -y; every other slot returns its number in PARTS as x
WorldPosition = { ToVector4 = function(p) return p end }; WorldTransform = { GetWorldPosition = function(t) return t end, GetOrientation = function() return 0 end }
Quaternion = { GetRight = function() return { x = 0, y = 0, z = 1 } end, GetForward = function() return { x = 0, y = 1, z = 0 } end, GetUp = function() return { x = 1, y = 0, z = 0 } end }
local slot = { Head = { x = 1, y = 2, z = 3 }, Chest = { x = 10, y = 0, z = 0 }, Hips = { x = 20, y = 0, z = 0 }, RightHand = { x = 30, y = 0, z = 0 }, RightForeArm = { x = 50, y = 0, z = 0 }, RightFoot = { x = 40, y = 0, z = 0 } }
function person(head) return { fakePuppet = { FindComponentByName = function() return { GetSlotTransform = function(_, n) if n == "Head" and not head then return false end return slot[n] ~= nil, slot[n] end } end } } end
GetDisplayResolution = function() return 1920, 1080 end
GetSingleton = function() return { IsPhotoModeActive = function() return py_photo() end } end
local loaded = {}
require = function(name) loaded[name] = loaded[name] or (loadstring or load)(py_text(name))(); return loaded[name] end
Game = { GetSettingsSystem = function() return { GetVar = function() return { GetValue = function() return { value = py_language() } end } end } end }
local any = setmetatable({}, { __index = function() return 1 end })
ImGuiWindowFlags, ImGuiCol, ImGuiDir, ImGuiHoveredFlags = any, any, any, any
function frame(dt) now = now + dt; events.onUpdate(dt); events.onDraw() end
''')
r = L.eval('function(s) local f,e=(loadstring or load)(s) if not f then return e end f() events.onInit() return "" end')(src); check(r == "", "loads " + r)
def frame(**_):
    texts.clear(); seen.clear(); disabled.clear(); highlighted.clear(); G.frame(.017); assert not any(stack.values()), stack
def saved(): return json.loads(files["settings.json"])
def do(name, value=True, frames=3):
    act.clear(); act[name] = value; frame()
    for _ in range(frames): frame()
    return saved()
check(json.loads(files.get("status.json", "{}")).get("state") == "asked", "a new session throws away the state of the last one")
PRESETS = ["Default", "Portrait", "Big discs", "Night lights", "Cinema"]
frame(); frame(); check(not seen, "nothing on the screen while the overlay is closed")
L.execute("events.onOverlayOpen()"); frame(); names = dict(seen); print("      %d controls: %s" % (len(names), ", ".join(n.lstrip("#") for n in names)))
base = saved()
plugin = [json.loads(l) for l in subprocess.run([os.path.abspath(sys.argv[2])], capture_output=True, text=True, check=True).stdout.splitlines()]
LIM = {k: lim for k, lim in plugin[0].items() if type(base.get(k)) in (int, float)}
wrong = {k: (v, plugin[1].get(k)) for k, v in base.items() if k != "photo_mode" and plugin[1].get(k) != v}
check(not wrong, "the plugin knows every setting of the panel, with the same default %s" % wrong)
def fine(s): return all(type(s[k]) is type(v) or {type(s[k]), type(v)} <= {int, float} for k, v in base.items()) and all(lo <= s[k] <= hi for k, (lo, hi) in LIM.items()) and s["blades"] in (0, 5, 6, 7, 8, 9) and s["quality"] in (48, 96, 128)
do("Aperture shape", 2)
dead = []
for n, kind in names.items():
    if n == "Undo" or n in PRESETS: continue
    tries = {"slider": [lambda lo, hi: -1e9, lambda lo, hi: lo, lambda lo, hi: 1e9, lambda lo, hi: hi], "combo": [0, 1, 2]}.get(kind, [True, True])
    seen_values = set()
    for v in tries: s = do(n, v); seen_values.add(json.dumps(s)); fine(s) or check(False, "%s out of range: %s" % (n, s))
    if kind == "checkbox" and n.startswith("Bokeh on") or n == "Reset to defaults" or len(seen_values) > 1 or n.endswith(("_dec", "_inc")): continue
    dead.append(n)
check(not dead, "every checkbox, slider and list changes the settings file %s" % dead)
do("Reset to defaults"); do("Aperture shape", 2); dead = []
for n in [n for n in names if n.endswith("_inc")]:
    do(n.replace("_inc", ""), lambda lo, hi: (lo + hi) / 2); a = saved(); b = do(n); c = do(n.replace("_inc", "_dec")); d = do(n.replace("_inc", "_dec"))
    k = [k for k in LIM if a[k] != b[k] or b[k] != c[k] or c[k] != d[k]]
    if len(k) != 1 or not (b[k[0]] > c[k[0]] > d[k[0]]): dead.append(n)
check(not dead, "every arrow moves its own value one step %s" % dead)
do("Reset to defaults"); wrong = []
for p in PRESETS[1:] + PRESETS[:1]:
    act[p] = True; frame(); frame(); frame()
    if highlighted != [p]: wrong.append((p, list(highlighted)))
check(not wrong, "the chosen preset is lit, and only that one %s" % wrong); do("##Strength_inc"); check(highlighted == [], "a changed preset is not lit any more")
own = do("##Fringe_inc" if "##Fringe_inc" in names else "##Colour fringe_inc"); [do(p) for p in PRESETS]; check(do("Undo") == own, "Undo brings your own look back after all presets"); last = do("Undo"); check(last["anamorphic"] == 1, "and once more goes forward again"); do("Undo"); do("Reset to defaults"); check(do("Undo") == own, "Undo after a reset")
t0 = G.now; act["Portrait"] = True; k = 0; files.clear()
while "settings.json" not in files and k < 60: frame(); k += 1
check(k <= 3, "a click is written after %d frames" % k)
s = do([n for n in names if n.startswith("Bokeh on")][0]); check(not s["enabled"] and "Strength" .join(["##", ""]) in disabled and "Portrait" in disabled, "off: the look is greyed out"); check(not any(n.startswith("Bokeh on") for n in disabled), "but it can be switched on again"); do([n for n in names if n.startswith("Bokeh on")][0])
photo[0] = False; [frame() for _ in range(9)]; a = saved(); [f() for f in hot.values()]; [frame() for _ in range(3)]; check(saved() == a, "keys do nothing outside Photo Mode"); photo[0] = True; [frame() for _ in range(9)]; a = saved(); [f() for f in hot.values()]; check(saved()["enabled"] != a["enabled"], "and work in it"); hot["pb_toggle"]()
for _ in range(50): hot["pb_stronger"]()
check(saved()["strength"] == 6, "stronger stops at the end"); lines = {}
for st in ("ready", "building", "off", "closed", "waiting", "no_dof", "unsupported", "blocked", "error", "stopped", "???"): state["state"] = st; [frame() for _ in range(8)]; lines[st] = texts[0]
state["state"] = "asked"; [frame() for _ in range(8)]; early = texts[0]; G.now += 30; [frame() for _ in range(8)]; check(early not in (lines["stopped"], lines["ready"]) and texts[0] == lines["stopped"], "no answer from the plugin: the panel says it is not running")
check(all(lines.values()) and max(map(len, lines.values())) < 46 and lines["???"] == lines["stopped"], "every status has a short text"); state["state"] = "ready"
rnd = random.Random(7); ok = True; samples = []; choices = list(names)
for i in range(6000):
    n = rnd.choice(choices); act.clear(); act[n] = {"slider": lambda lo, hi: rnd.uniform(lo - 1, hi + 1), "combo": rnd.randrange(9)}.get(names[n], True); G.frame(rnd.choice([.004, .017, .05])); ok &= not any(stack.values()) and fine(saved()); seen.clear(); texts.clear(); disabled.clear(); highlighted.clear()
    if i % 100 == 0: samples.append(saved())
check(ok, "6000 random clicks: always valid settings")
act.clear(); do("Reset to defaults"); old = saved(); open("build/old_settings.json", "w").write(json.dumps(old)); r = json.loads(subprocess.run([os.path.abspath(sys.argv[2]), "build/old_settings.json"], capture_output=True, text=True, check=True).stdout); check(r["strength"] == old["strength"], "settings of an older version: read")
old["strength"] = 2.75; old["glow"] = 1.0; G.py_old = json.dumps(old); L.execute("events.onInit()"); G.py_old = None; check("glow" not in saved() and saved()["strength"] == 2.75, "the panel reads them too"); do("Reset to defaults")
LOOK = dict(strength=4.0, max_radius=80, blades=0, blade_rotation=0, highlight_gain=8.0, highlight_threshold=.2, cat_eye=0.0, anamorphic=0.0, disc_edge=0.0, fringe=0.0); changed = []
for name, look in {"Default": {}, "Subtle": dict(strength=1.5, highlight_gain=1.0, highlight_threshold=1.0), "Portrait": dict(strength=3.0, highlight_gain=2.0, highlight_threshold=.6, cat_eye=.4, disc_edge=-.5), "Night lights": dict(strength=5.0, max_radius=96, cat_eye=.5), "Cinema": dict(anamorphic=1.0, cat_eye=.3), "own": dict(strength=3.25, blades=6, fringe=.3)}.items():
    mine = {**saved(), **LOOK, **look, "sharp_depth": 35, "quality": 96}; G.py_old = json.dumps(mine); L.execute("events.onInit()"); G.py_old = None; now = saved(); frame()
    mine["highlights"] = 1 + mine.pop("highlight_gain") * 1.5 / 8; mine.pop("highlight_threshold")
    if any(now.get(k) != v for k, v in mine.items() if k not in ("bodies", "photo_mode")) or {"highlight_gain", "highlight_threshold"} & {*now} or highlighted != {"Default": ["Big discs"], "Night lights": ["Night lights"]}.get(name, []): changed.append((name, list(highlighted)))
check(not changed, "settings saved by 1.3.1, each preset and an own look: Highlight boost 0 to 8 becomes Highlights 1 to 2.5, the rest stays %s" % changed); do("Reset to defaults")
L.execute("added(person(true)); added(person(false))")
for _ in range(20): frame()
b = saved().get("bodies", [])
check(len(b) == 42 and b[:12] == [0.967, 1.9, 3.049, 1.033, 1.9, 3.049, 1, 2, 3, 1, 1, 3] and b[12::3] == [10, 20, 30, 20, 50, 20, 30, 20, 40, 20], "characters: 14 points in the plugin's order, missing slots replaced, one without a head skipped " + str(b[12::3]))
L.execute("added(person(true))"); [frame() for _ in range(20)]; samples.append(saved()); check(len(saved()["bodies"]) == 84, "two characters")
os.makedirs("build/contract", exist_ok=True); paths = ["build/contract/%d.json" % i for i in range(len(samples))]
for f, t in zip(paths, samples): json.dump(t, open(f, "w"))
got = [json.loads(l) for l in subprocess.run([os.path.abspath(sys.argv[2]), *paths], capture_output=True, text=True, check=True).stdout.splitlines()]; lost = set()
def same(a, b): return len(a) == len(b) and all(map(same, a, b)) if isinstance(a, list) else abs(a - b) < 1e-4
for a, b in zip(samples, got): lost |= {k for k in a if b is None or k not in b or not same(a[k], b[k])}
check(len(got) == len(samples) and not lost, "the plugin reads all %d values of %d files as the panel wrote them %s" % (len(samples[-1]), len(samples), sorted(lost)))
import re; named = [q for f in (sys.argv[1], *glob.glob("src/cet/text/*.lua"), "README.md") for q in re.findall(r"[^\n]*aperture[^\n]*", open(f, encoding="utf-8").read()) if re.search(r"\b(1|1\.0|100) = ", q)]
check(not named, "no text names a fixed end of the game's aperture slider %s" % [q[:60] for q in named])
def shape(t): return {k: shape(v) for k, v in t.items()} if lupa.lua_type(t) == "table" else type(t).__name__
def words(t): return [w for v in t.values() for w in words(v)] if lupa.lua_type(t) == "table" else [t]
def shown_in(name): language[0] = name; L.execute("events.onOverlayClose(); events.onOverlayOpen()"); frame(); return dict(seen), list(texts)
english, chinese = L.eval('require("text/en")'), L.eval('require("text/zh-tw")'); before = saved(); zh, zh_texts = shown_in("zh-tw"); own_words = set(words(chinese))
check(shape(english) == shape(chinese), "both languages have the same texts"); check(not [w for w in words(chinese) if w.isascii()], "every text is translated")
check(list(zh.values()) == list(names.values()) and all(re.sub("^##|_(dec|inc)$", "", n) in own_words for n in zh) and {*zh_texts} <= own_words, "game in Traditional Chinese: the same %d controls, all in Chinese" % len(zh))
glyphs[0] = False; check(shown_in("zh-tw")[0] == names, "without a Chinese font: English instead of question marks"); glyphs[0] = True; check(shown_in("jp-jp")[0] == names and shown_in("en-us")[0] == names, "any other language: English"); check(saved() == before, "the language changes no setting")
L.execute("events.onOverlayClose()"); frame(); check(not seen and not saved()["focus_view"], "closed: nothing drawn, no green in photos"); sys.exit(bad)
