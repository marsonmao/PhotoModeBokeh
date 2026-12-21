"""Loads the panel with a stand-in for CET and plays a photo: syntax, all widgets, the cover comes and goes."""
import json, sys, lupa
L = lupa.LuaRuntime(unpack_returned_tuples=True); src = open(sys.argv[1], encoding="utf-8").read()
state = {"photo": 0, "state": "active", "version": "x"}
L.globals().py_status = lambda: json.dumps(state)
def table(o): return L.table_from({k: table(v) for k, v in o.items()}) if isinstance(o, dict) else o
L.globals().json = L.table_from({"decode": lambda t: table(json.loads(t)), "encode": lambda t: "{}"})
L.execute('''
now, texts, events, windows, depth, alpha = 0, {}, {}, 0, 0, 0
os.clock = function() return now end
io.open = function(name, mode) if mode == "r" and name ~= "status.json" then return nil end
    return { read = function() return py_status() end, write = function() end, close = function() end } end
registerForEvent = function(n, f) events[n] = f end
registerHotkey = function() end; ObserveAfter = function() end; Override = function() end
GetDisplayResolution = function() return 3840, 2160 end
GetSingleton = function() return { IsPhotoModeActive = function() return true end } end
local any = setmetatable({}, { __index = function() return 1 end })
ImGuiWindowFlags, ImGuiStyleVar, ImGuiDir = any, any, any
ImGuiCol = { WindowBg = "bg", Text = "text" }
local fns = { Begin = function(n) windows = windows + 1; depth = depth + 1; return true end, End = function() depth = depth - 1 end,
    PushStyleColor = function(k, r, g, b, a) if k == "bg" then alpha = a end end,
    Text = function(t) texts[#texts + 1] = t end, CalcTextSize = function() return 400, 40 end, GetFontSize = function() return 18 end,
    Checkbox = function(l, v) assert(type(v) == "boolean", l); return v, false end, SliderInt = function(i, v) return v, false end, SliderFloat = function(i, v) return v, false end,
    Combo = function(l, v) return v, false end, CollapsingHeader = function() return true end }
local none = { Button = 1, ArrowButton = 1, IsItemHovered = 1 }
ImGui = setmetatable(fns, { __index = function(_, k) return function() if none[k] then return false end end end })
function frame(dt) now = now + dt; texts = {}; events.onUpdate(dt); events.onDraw(); return table.concat(texts, "|") end
''')
r = L.eval('function(s) local f,e=(loadstring or load)(s) if not f then return e end f() events.onInit() return "syntax OK" end')(src); print(r)
f = L.globals().frame; bad = r != "syntax OK"
def check(ok, what):
    global bad; print("ok   " if ok else "FAIL ", what); bad |= not ok
f(1); check(f(.05) == "", "nothing on the screen in Photo Mode")
state["photo"] = 1; first = f(.05); a0 = L.eval("alpha")
check(first == "Shaking...hold up" and 0 < a0 < .15, "photo starts: fades in, only the words")
a = [a0]
for n in range(2, 27): state["photo"] = n; f(.05); a.append(L.eval("alpha"))
check(abs(a[-1] - .7) < 1e-6 and a == sorted(a), "rises evenly to the game's 70 %, not more")
state["photo"] = 0; f(.05); a = L.eval("alpha"); check(.55 < a < .7, "photo done: fades out")
for _ in range(12): t = f(.05)
check(t == "", "gone after the photo")
state["photo"] = 5; f(.05); f(16)
for _ in range(12): t = f(.05)
check(t == "", "never stuck")
state["photo"] = 0
L.execute("events.onOverlayOpen()"); t = f(.05); check("Focus" in t and L.eval("depth") == 0, "panel draws")
sys.exit(bad)
