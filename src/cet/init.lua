local SECTIONS = {
    switch = {
        { key = "enabled", default = true },
    },
    size = {
        { key = "strength", default = 1.5, lo = 0.25, hi = 6.0, step = 0.25, format = "x%.2f", look = true },
    },
    focus = {
        { key = "sharp_depth", default = 20, lo = 0, hi = 40, step = 5, format = "%.0f %%" },
        { key = "focus_view", live = true },
        { key = "eye_focus", default = true },
        { key = "moving_camera", default = true },
    },
    discs = {
        { key = "highlights", default = 1.0, lo = 0.0, hi = 8.0, step = 0.1, format = "%.1f", one = "1.0 = real lens", look = true },
        { key = "bloom", default = 1.0, lo = 0.0, hi = 8.0, step = 0.1, format = "%.1f", one = "1.0 = the game", look = true },
        { key = "blades", default = 0, values = { 0, 5, 6, 7, 8, 9 }, look = true },
        { key = "blade_rotation", default = 0, lo = 0, hi = 360, step = 5, format = "%.0f deg", needs = "blades", look = true },
        { key = "starburst", default = 0.0, lo = 0.0, hi = 8.0, step = 0.1, format = "%.1f", one = "1.0 = real lens", needs = "blades", look = true },
        { key = "cat_eye", default = 0.0, lo = 0.0, hi = 1.0, step = 0.1, format = "%.1f", look = true },
        { key = "anamorphic", default = 0.0, lo = 0.0, hi = 1.0, step = 0.1, format = "%.1f", look = true },
        { key = "disc_edge", default = 0.0, lo = -1.0, hi = 1.0, step = 0.1, format = "%.1f", look = true },
        { key = "fringe", default = 0.0, lo = 0.0, hi = 1.0, step = 0.1, format = "%.1f", look = true },
    },
    advanced = {
        { key = "quality", default = 128, values = { 48, 96, 128 } },
        { key = "max_radius", default = 80, lo = 16, hi = 96, step = 4, look = true },
    },
}

local TEXT = {
    enabled = { "Bokeh on  (off = vanilla DoF)",
        "Off = the game's own depth of field.\nHandy for quick before/after comparisons." },
    strength = { "Strength",
        "Blur size compared with vanilla: x1 = vanilla amount, x1.5 = default, above x2 = more than a real lens.\nPhoto Mode's aperture still sets the base (lowest = most blur)." },
    sharp_depth = { "Sharp depth",
        "Makes the sharp range around the focus wider or thinner, in the live view and in photos.\nPhoto Mode's aperture sets the range itself: lowest = razor thin with the biggest blur, higher = more in focus,\nslider at its maximum = everything sharp. Raise this if the nose or hair goes soft; 0 = a pure lens at every aperture." },
    focus_view = { "Show what is in focus",
        "Shows in green what is in focus.\nOnly visible while this overlay is open, so it never ends up in a photo." },
    eye_focus = { "Autofocus on the eyes",
        "Photo Mode's autofocus lands behind V, more so near the edge of the picture. This puts it on the nearest eye,\non the back of the head if V looks away, or on the body if the head is not in the picture.\nWith Photo Mode's autofocus off, your own focus distance is used." },
    moving_camera = { "Real lens blur in Space photos",
        "Space photos only: the camera moves a few centimetres between the frames of a photo, like light\nthrough a real lens. Cleaner hair and edges, no extra photo time. The live view stays the same." },
    highlights = { "Highlights",
        "How bright lights are in the picture, sharp or blurred.\n1 = like a real lens. More: brighter discs. Less: lights fade into the blur." },
    bloom = { "Bloom strength",
        "The soft glow around everything bright, sharp or blurred.\n1 = the game's own glow, 0 = none." },
    blades = { "Aperture shape",
        "Shape of the light discs.\nRound = modern lens; blades give polygon discs like a stopped-down lens.",
        { "Round", "5 blades", "6 blades", "7 blades", "8 blades", "9 blades" } },
    blade_rotation = { "Blade rotation",
        "Turns the polygon discs. Only for shapes with blades." },
    starburst = { "Starburst",
        "Rays around bright lights, one for each blade, two with 5, 7 or 9 blades. Only for shapes with blades.\n1 = like a real lens. Stronger the higher Photo Mode's aperture is, as in a real lens." },
    cat_eye = { "Cat-eye",
        "Squashes the discs towards the corners of the picture, like a fast lens wide open." },
    anamorphic = { "Anamorphic",
        "Tall oval discs, the look of anamorphic film lenses. 1 = half as wide as tall." },
    disc_edge = { "Disc edge",
        "How each disc is filled.\nBelow 0: fades towards the rim (creamy). Above 0: bright rim (soap bubbles)." },
    fringe = { "Colour fringe",
        "Warm rim and bluish centre on the light discs, like an old lens.\nSubtle; pairs well with a bright disc edge. 0 = off." },
    quality = { "Quality",
        "Samples per pixel. Higher = smoother discs, slightly slower.\nA new choice takes a few seconds the first time.",
        { "Fast (48)", "Normal (96)", "High (128)" } },
    max_radius = { "Blur size limit",
        "Caps the biggest discs; only matters when blur would exceed it.\nLower it if far lights look too big or grainy." },
}

local ROWS, DEFAULTS, LOOK_KEYS = {}, {}, {}
for _, section in pairs(SECTIONS) do
    for _, row in ipairs(section) do
        ROWS[row.key] = row
        if not row.live then DEFAULTS[row.key] = row.default end
        if row.look then LOOK_KEYS[#LOOK_KEYS + 1] = row.key end
    end
end

local GOOD, BUSY, NOTE = { 0.55, 0.85, 0.55 }, { 1.0, 0.85, 0.35 }, { 1.0, 0.65, 0.35 }
local STATES = {
    ready       = { "Ready", GOOD },
    building    = { "Getting ready, a few seconds...", BUSY },
    asked       = { "Waiting for the plugin...", BUSY },
    off         = { "Off: this is the game's own blur", NOTE },
    closed      = { "Open Photo Mode to see changes", NOTE },
    waiting     = { "Open Photo Mode to see changes", NOTE },
    no_dof      = { "Turn on depth of field in Photo Mode", NOTE },
    unsupported = { "Not made for this version of the game", NOTE },
    blocked     = { "Can't work with this graphics setup", NOTE },
    error       = { "Error, using the game's own blur", NOTE },
    stopped     = { "Plugin not running: is RED4ext installed?", NOTE },
}

local PRESETS = {
    { name = "Default",      hint = "Like a fast real lens: soft background, lights keep their colour.", v = {} },
    { name = "Portrait",     hint = "Creamier background, slight cat-eye, lights stay calm.",
      v = { strength = 2.5, cat_eye = 0.4, disc_edge = -0.5 } },
    { name = "Big discs",    hint = "Big, bright, round discs, more than a real lens can do.",
      v = { strength = 4.0, highlights = 2.5 } },
    { name = "Night lights", hint = "Maximum discs for neon and city lights.",
      v = { strength = 5.0, max_radius = 96, highlights = 2.5, cat_eye = 0.5 } },
    { name = "Cinema",       hint = "Tall oval discs, like an anamorphic film lens.",
      v = { strength = 2.5, anamorphic = 1.0, cat_eye = 0.3 } },
}

local S = {}
local overlayOpen = false
local dirty, lastSave = false, 0
local before = nil
local status, lastStatusRead, statusAsked = {}, -10, 0
local live = { photo_mode = false, focus_view = false, autofocus = true, bodies = {} }
local lastModeCheck = -10
local panelY = 0

local characters = {}
local lastBodies = -10
local PARTS = { "Chest", "Hips", "RightHand", "LeftHand", "RightForeArm", "LeftForeArm", "RightLeg", "LeftLeg", "RightFoot", "LeftFoot" }
local EYE = { x = 0.049, y = -0.100, z = 0.033 }

local function copyDefaults()
    local t = {}
    for k, v in pairs(DEFAULTS) do t[k] = v end
    return t
end

local function load()
    S = copyDefaults()
    local f = io.open("settings.json", "r")
    if f then
        local ok, data = pcall(function() return json.decode(f:read("*a")) end)
        f:close()
        if ok and type(data) == "table" then
            for k, v in pairs(data) do
                if DEFAULTS[k] == nil or type(v) == type(DEFAULTS[k]) then S[k] = v end
            end
            if type(S.highlight_gain) == "number" then S.highlights = 1 + S.highlight_gain * 1.5 / 8 end
            for k in pairs(live) do S[k] = nil end
            for _, k in ipairs({ "eyes", "highlight_gain", "highlight_threshold", "glow", "smooth", "clean_edges" }) do S[k] = nil end
        end
    end
end

local function save()
    local f = io.open("settings.json", "w")
    if f then
        local out = {}
        for k, v in pairs(S) do out[k] = v end
        for k, v in pairs(live) do out[k] = v end
        out.focus_view = live.focus_view and overlayOpen
        if #live.bodies == 0 then out.bodies = nil end
        f:write(json.encode(out))
        f:close()
    end
    dirty, lastSave = false, os.clock()
end

local function readStatus()
    local f = io.open("status.json", "r")
    if not f then status = { state = "stopped" } return end
    local ok, data = pcall(function() return json.decode(f:read("*a")) end)
    f:close()
    if ok and type(data) == "table" then status = data end
    if status.state == "asked" and os.clock() - statusAsked > 20 then status = { state = "stopped" } end
end

local function askStatus()
    local f = io.open("status.json", "w")
    if f then f:write(json.encode({ state = "asked" })); f:close() end
    statusAsked = os.clock()
end

local function presetValue(p, k) if p.v[k] ~= nil then return p.v[k] end return DEFAULTS[k] end
local function isActive(p)
    for _, k in ipairs(LOOK_KEYS) do if math.abs(S[k] - presetValue(p, k)) > 0.001 then return false end end
    return true
end
local function remember(always)
    for _, p in ipairs(PRESETS) do if isActive(p) and not always then return end end
    before = {}
    for k, v in pairs(S) do before[k] = v end
end

local function indexOf(list, value)
    for i, v in ipairs(list) do if v == value then return i end end
    return 1
end

local FOCUS_ATTRIBUTE = 3
local FOCUS_MIN = 0.1
local focusItem = nil

local function readAutofocus()
    local on = true
    if focusItem then
        local ok, visible = pcall(function() return focusItem:GetRootWidget():IsVisible() end)
        if ok then on = not visible end
    end
    if on ~= live.autofocus then live.autofocus = on; dirty = true end
end

local function readBodies()
    local out = {}
    for _, component in ipairs(characters) do
        local one = {}
        local function add(p) for _, k in ipairs({ "x", "y", "z" }) do one[#one + 1] = math.floor(p[k] * 10000 + 0.5) / 10000 end end
        local ok = pcall(function()
            local slots = component.fakePuppet:FindComponentByName("Item_Attachment_Slot")
            local function slot(name)
                local found, t = slots:GetSlotTransform(name)
                if found then return WorldPosition.ToVector4(WorldTransform.GetWorldPosition(t)), t end
            end
            local p, head = slot("Head")
            local q = WorldTransform.GetOrientation(head)
            local r, f, u = Quaternion.GetRight(q), Quaternion.GetForward(q), Quaternion.GetUp(q)
            local function at(x, y, z)
                local v = {}
                for _, k in ipairs({ "x", "y", "z" }) do v[k] = p[k] + r[k] * x + f[k] * y + u[k] * z end
                return v
            end
            add(at(EYE.x, EYE.y, -EYE.z)); add(at(EYE.x, EYE.y, EYE.z)); add(p); add(at(0, -1, 0))
            local hips = slot("Hips") or p
            for _, name in ipairs(PARTS) do
                local foot = name:match("^(%a+)Leg$")
                if foot then
                    local e = slot(foot .. "Foot") or hips
                    add({ x = (hips.x + e.x) / 2, y = (hips.y + e.y) / 2, z = (hips.z + e.z) / 2 })
                else add(slot(name) or hips) end
            end
        end)
        if ok then for _, v in ipairs(one) do out[#out + 1] = v end end
        if #out >= 8 * 42 then break end
    end
    local moved = #out ~= #live.bodies
    for i = 1, #out do moved = moved or math.abs(out[i] - live.bodies[i]) > 0.001 end
    if moved then live.bodies = out; dirty = true end
end

registerForEvent("onInit", function()
    load()
    save()
    askStatus()

    ObserveAfter("PhotoModePlayerEntityComponent", "SetupInventory", function(component)
        for _, c in ipairs(characters) do if c == component then return end end
        characters[#characters + 1] = component
    end)

    Override("gameuiPhotoModeMenuController", "OnSetupScrollBar",
        function(this, attribute, start, lo, hi, step, display, wrapped)
            if attribute == FOCUS_ATTRIBUTE and lo > FOCUS_MIN then
                lo = FOCUS_MIN
                pcall(function() focusItem = this:GetMenuItem(attribute) end)
            end
            return wrapped(attribute, start, lo, hi, step, display)
        end)
end)

local function speedUpFocus(dt)
    local dir = focusItem.inputDirection
    if dir == 0 or focusItem.inputHoldTime < 1.0 then return end
    local v = focusItem.SliderValue
    focusItem:ForceValue(math.max(FOCUS_MIN, math.min(100.0, v + dir * v * 0.8 * dt)), true)
end

registerForEvent("onOverlayOpen", function() overlayOpen = true; if live.focus_view then save() end end)
registerForEvent("onOverlayClose", function() overlayOpen = false; if live.focus_view or dirty then save() end end)

local function inPhotoMode()
    local ok, on = pcall(function() return GetSingleton("gamePhotoModeSystem"):IsPhotoModeActive() end)
    return ok and on == true
end

registerForEvent("onUpdate", function(dt)
    if os.clock() - lastModeCheck > 0.1 then
        lastModeCheck = os.clock()
        local on = inPhotoMode()
        if on ~= live.photo_mode then
            live.photo_mode = on
            if not on then focusItem = nil; characters, live.bodies = {}, {} end
            save()
        end
        if on then readAutofocus() end
    end
    if live.photo_mode and S.eye_focus and os.clock() - lastBodies > 0.2 then lastBodies = os.clock(); readBodies() end
    if focusItem and live.photo_mode and not pcall(speedUpFocus, dt) then focusItem = nil end
    if dirty and os.clock() - lastSave > 0.03 then save() end
end)

local function hotkey(id, text, change)
    registerHotkey(id, text, function() if live.photo_mode then change(); save() end end)
end
hotkey("pb_toggle", "Toggle bokeh (compare with vanilla)", function() S.enabled = not S.enabled end)
local function nudgeStrength(direction)
    local row = ROWS.strength
    S.strength = math.min(row.hi, math.max(row.lo, S.strength + direction * row.step))
end
hotkey("pb_stronger", "Bokeh: stronger", function() nudgeStrength(1) end)
hotkey("pb_weaker", "Bokeh: weaker", function() nudgeStrength(-1) end)

local function hovered() return ImGui.IsItemHovered(ImGuiHoveredFlags.AllowWhenDisabled) end

local function help(text)
    ImGui.SameLine()
    ImGui.TextDisabled("(?)")
    if hovered() then ImGui.SetTooltip(text) end
end

local function drawSwitch(value, label)
    return (ImGui.Checkbox(label, value))
end

local function drawChoice(value, label, values, names)
    ImGui.PushItemWidth(ImGui.GetFontSize() * 10.85 + 2 * ImGui.GetFrameHeight())
    local index, chosen = ImGui.Combo(label, indexOf(values, value) - 1, names, #names)
    ImGui.PopItemWidth()
    return chosen and values[index + 1] or value
end

local function drawNumber(value, label, row)
    local id, new, changed, step = "##" .. label, value, false, 0
    ImGui.PushButtonRepeat(true)
    if ImGui.ArrowButton(id .. "_dec", ImGuiDir.Left) then step = -row.step end
    ImGui.SameLine()
    ImGui.PushItemWidth(ImGui.GetFontSize() * 10)
    if row.format then new, changed = ImGui.SliderFloat(id, value, row.lo, row.hi, value == 1 and row.one or row.format)
    else new, changed = ImGui.SliderInt(id, value, row.lo, row.hi) end
    ImGui.PopItemWidth()
    ImGui.SameLine()
    if ImGui.ArrowButton(id .. "_inc", ImGuiDir.Right) then step = row.step end
    ImGui.PopButtonRepeat()
    ImGui.SameLine()
    ImGui.Text(label)
    if step ~= 0 then new = math.floor((value + step) / row.step + 0.5) * row.step
    elseif not changed then return value end
    return math.min(row.hi, math.max(row.lo, new))
end

local function drawRow(row)
    local store, text = row.live and live or S, TEXT[row.key]
    local label, hint, names = text[1], text[2], text[3]
    local value, new = store[row.key], nil
    if row.needs then ImGui.BeginDisabled(S[row.needs] == 0) end
    if row.values then new = drawChoice(value, label, row.values, names)
    elseif row.step then new = drawNumber(value, label, row)
    else new = drawSwitch(value, label) end
    help(hint)
    if row.needs then ImGui.EndDisabled() end
    if new ~= value then store[row.key] = new; dirty = true end
end

local function drawSection(name, title)
    if title then
        ImGui.Spacing()
        ImGui.Text(title)
        ImGui.Separator()
    end
    for _, row in ipairs(SECTIONS[name]) do drawRow(row) end
end

registerForEvent("onDraw", function()
    if not overlayOpen then return end
    if os.clock() - lastStatusRead > 0.1 then readStatus(); lastStatusRead = os.clock() end

    local _, screen = GetDisplayResolution()
    ImGui.SetNextWindowSizeConstraints(0, 0, 10000, math.max(screen * 0.3, screen * 0.93 - panelY))
    if ImGui.Begin("3 Background Problem", ImGuiWindowFlags.AlwaysAutoResize) then
        _, panelY = ImGui.GetWindowPos()
        drawSection("switch")
        local state = STATES[status.state] or STATES.stopped
        ImGui.TextColored(state[2][1], state[2][2], state[2][3], 1.0, state[1])
        if status.error and status.error ~= "" then help(status.error .. "\n\nMore in red4ext/plugins/PhotoBokeh/PhotoBokeh.log") end
        ImGui.Separator()

        ImGui.BeginDisabled(not S.enabled)
        for i, p in ipairs(PRESETS) do
            if i > 1 then ImGui.SameLine() end
            local active = isActive(p)
            if active then for _, part in ipairs({ ImGuiCol.Button, ImGuiCol.ButtonHovered, ImGuiCol.ButtonActive }) do ImGui.PushStyleColor(part, 0.20, 0.55, 0.35, 1.0) end end
            if ImGui.Button(p.name) and not active then
                remember()
                for _, k in ipairs(LOOK_KEYS) do S[k] = presetValue(p, k) end
                dirty = true
            end
            if active then ImGui.PopStyleColor(3) end
            if hovered() then ImGui.SetTooltip(p.hint) end
        end
        drawSection("size")
        drawSection("focus", "Focus")
        drawSection("discs", "Light discs")
        ImGui.Spacing()
        if ImGui.CollapsingHeader("Advanced") then drawSection("advanced") end
        ImGui.EndDisabled()

        ImGui.Spacing()
        ImGui.BeginDisabled(before == nil)
        if ImGui.Button("Undo") then before, S = S, before; dirty = true end
        ImGui.EndDisabled()
        if hovered() then ImGui.SetTooltip("Back to your own settings from before the last preset or reset.\nPress again to compare.") end
        ImGui.SameLine()
        if ImGui.Button("Reset to defaults") then remember(true); S = copyDefaults(); live.focus_view = false; dirty = true end

        ImGui.Separator()
        if status.state == "building" then ImGui.TextColored(state[2][1], state[2][2], state[2][3], 1.0, state[1])
        else ImGui.TextDisabled("Photo Mode's aperture still sets the blur: lowest = most.") end
        ImGui.TextDisabled("For a photo, close this overlay and press Space.")
    end
    ImGui.End()
end)
