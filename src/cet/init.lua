local DEFAULTS = {
    enabled = true,
    strength = 1.5,
    max_radius = 80,
    blades = 0,
    blade_rotation = 0,
    highlight_gain = 0.0,
    highlight_threshold = 0.2,
    glow = 0.0,
    quality = 128,
    smooth = true,
    clean_edges = true,
    cat_eye = 0.0,
    anamorphic = 0.0,
    disc_edge = 0.0,
    fringe = 0.0,
    sharp_depth = 20,
    moving_camera = true,
    eye_focus = true,
}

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

local LOOK_KEYS = { "strength", "max_radius", "blades", "blade_rotation", "highlight_gain", "highlight_threshold", "glow",
                    "cat_eye", "anamorphic", "disc_edge", "fringe" }
local PRESETS = {
    { name = "Default",      hint = "Like a fast real lens: soft background, lights keep their colour.", v = {} },
    { name = "Portrait",     hint = "Creamier background, slight cat-eye, lights stay calm.",
      v = { strength = 2.5, cat_eye = 0.4, disc_edge = -0.5 } },
    { name = "Big discs",    hint = "Big, bright, round discs, more than a real lens can do.\nThe default look up to 1.3.1.",
      v = { strength = 4.0, highlight_gain = 8.0 } },
    { name = "Night lights", hint = "Maximum discs for neon and city lights.",
      v = { strength = 5.0, max_radius = 96, highlight_gain = 8.0, cat_eye = 0.5 } },
    { name = "Cinema",       hint = "Tall oval discs, like an anamorphic film lens.",
      v = { strength = 2.5, anamorphic = 1.0, cat_eye = 0.3 } },
}

local S = {}
local overlayOpen = false
local dirty, lastSave = false, 0
local before = nil
local status, lastStatusRead, statusAsked = {}, -10, 0
local focusView = false
local photoMode = false
local lastModeCheck = -10
local panelY = 0
local autofocus = true

local characters = {}
local bodies, lastBodies = {}, -10
local PARTS = { "Chest", "Hips", "RightHand", "LeftHand", "RightForeArm", "LeftForeArm", "RightLeg", "LeftLeg", "RightFoot", "LeftFoot" }
local EYE = { x = 0.049, y = -0.100, z = 0.033 }

local SHAPES = { "Round", "5 blades", "6 blades", "7 blades", "8 blades", "9 blades" }
local SHAPE_VALUE = { 0, 5, 6, 7, 8, 9 }
local QUALITIES = { "Fast (48)", "Normal (96)", "High (128)" }
local QUALITY_VALUE = { 48, 96, 128 }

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
            S.photo_mode, S.focus_view, S.eyes, S.bodies, S.autofocus = nil, nil, nil, nil, nil
        end
    end
end

local function save()
    local f = io.open("settings.json", "w")
    if f then
        local out = {}
        for k, v in pairs(S) do out[k] = v end
        out.photo_mode = photoMode
        out.focus_view = focusView and overlayOpen
        out.autofocus = autofocus
        if #bodies > 0 then out.bodies = bodies end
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
    if on ~= autofocus then autofocus = on; dirty = true end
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
    local moved = #out ~= #bodies
    for i = 1, #out do moved = moved or math.abs(out[i] - bodies[i]) > 0.001 end
    if moved then bodies = out; dirty = true end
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

registerForEvent("onOverlayOpen", function() overlayOpen = true; if focusView then save() end end)
registerForEvent("onOverlayClose", function() overlayOpen = false; if focusView or dirty then save() end end)

local function inPhotoMode()
    local ok, on = pcall(function() return GetSingleton("gamePhotoModeSystem"):IsPhotoModeActive() end)
    return ok and on == true
end

registerForEvent("onUpdate", function(dt)
    if os.clock() - lastModeCheck > 0.1 then
        lastModeCheck = os.clock()
        local on = inPhotoMode()
        if on ~= photoMode then
            photoMode = on
            if not on then focusItem = nil; characters, bodies = {}, {} end
            save()
        end
        if on then readAutofocus() end
    end
    if photoMode and S.eye_focus and os.clock() - lastBodies > 0.2 then lastBodies = os.clock(); readBodies() end
    if focusItem and photoMode and not pcall(speedUpFocus, dt) then focusItem = nil end
    if dirty and os.clock() - lastSave > 0.03 then save() end
end)

local function hotkey(id, text, change)
    registerHotkey(id, text, function() if photoMode then change(); save() end end)
end
hotkey("pb_toggle", "Toggle bokeh (compare with vanilla)", function() S.enabled = not S.enabled end)
hotkey("pb_stronger", "Bokeh: stronger", function() S.strength = math.min(6.0, S.strength + 0.25) end)
hotkey("pb_weaker", "Bokeh: weaker", function() S.strength = math.max(0.25, S.strength - 0.25) end)

local function changed(c) if c then dirty = true end end

local function hovered() return ImGui.IsItemHovered(ImGuiHoveredFlags.AllowWhenDisabled) end

local function help(text)
    ImGui.SameLine()
    ImGui.TextDisabled("(?)")
    if hovered() then ImGui.SetTooltip(text) end
end

local function stepper(label, value, lo, hi, step, fmt, isInt, hint)
    local id = "##" .. label
    local nudged, c, v = false, false, value
    ImGui.PushButtonRepeat(true)
    if ImGui.ArrowButton(id .. "_dec", ImGuiDir.Left) then v = value - step; nudged = true end
    ImGui.SameLine()
    ImGui.PushItemWidth(ImGui.GetFontSize() * 10)
    if isInt then
        local nv, ch = ImGui.SliderInt(id, value, lo, hi); if ch then v = nv; c = true end
    else
        local nv, ch = ImGui.SliderFloat(id, value, lo, hi, fmt); if ch then v = nv; c = true end
    end
    ImGui.PopItemWidth()
    ImGui.SameLine()
    if ImGui.ArrowButton(id .. "_inc", ImGuiDir.Right) then v = value + step; nudged = true end
    ImGui.PopButtonRepeat()
    ImGui.SameLine()
    ImGui.Text(label)
    help(hint)
    if nudged then v = math.floor(v / step + 0.5) * step end
    if nudged or c then
        v = math.min(hi, math.max(lo, v))
        dirty = true
    end
    return v
end

local function combo(label, value, names, values, hint)
    ImGui.PushItemWidth(ImGui.GetFontSize() * 10.85 + 2 * ImGui.GetFrameHeight())
    local index, c = ImGui.Combo(label, indexOf(values, value) - 1, names, #names)
    ImGui.PopItemWidth()
    changed(c); help(hint)
    return c and values[index + 1] or value
end

local HINTS = {
    enabled     = "Off = the game's own depth of field.\nHandy for quick before/after comparisons.",
    strength    = "Blur size compared with vanilla: x1 = vanilla amount, x1.5 = default, above x2 = more than a real lens.\nPhoto Mode's aperture still sets the base (lowest = most blur).",
    limit       = "Caps the biggest discs; only matters when blur would exceed it.\nLower it if far lights look too big or grainy.",
    shape       = "Shape of the light discs.\nRound = modern lens; blades give polygon discs like a stopped-down lens.",
    rotation    = "Turns the polygon discs. Only for shapes with blades.",
    hl_gain     = "Makes bright lights stay crisp, punchy discs instead of fading into the blur.\n0 = plain average.",
    hl_thresh   = "How bright a light must be to get the boost.\nLower = more lights turn into bright discs.",
    glow        = "Lets the light discs spread a soft haze over the picture, hair and face too.\n0 = clean, 1 = full haze. Needs some Highlight boost.",
    cat_eye     = "Squashes the discs towards the corners of the picture, like a fast lens wide open.",
    anamorphic  = "Tall oval discs, the look of anamorphic film lenses. 1 = half as wide as tall.",
    disc_edge   = "How each disc is filled.\nBelow 0: fades towards the rim (creamy). Above 0: bright rim (soap bubbles).",
    fringe      = "Warm rim and bluish centre on the light discs, like an old lens.\nSubtle; pairs well with a bright disc edge. 0 = off.",
    sharp_depth = "Makes the sharp range around the focus wider or thinner, in the live view and in photos.\nPhoto Mode's aperture sets the range itself: lowest = razor thin with the biggest blur, higher = more in focus,\nslider at its maximum = everything sharp. Raise this if the nose or hair goes soft; 0 = a pure lens at every aperture.",
    focus_view  = "Shows in green what is in focus.\nOnly visible while this overlay is open, so it never ends up in a photo.",
    quality     = "Samples per pixel. Higher = smoother discs, slightly slower.\nA new choice takes a few seconds the first time.",
    moving_camera = "Space photos only: the camera moves a few centimetres between the frames of a photo, like light\nthrough a real lens. Cleaner hair and edges, no extra photo time. The live view stays the same.",
    eye_focus   = "Photo Mode's autofocus lands behind V, more so near the edge of the picture. This puts it on the nearest eye,\non the back of the head if V looks away, or on the body if the head is not in the picture.\nWith Photo Mode's autofocus off, your own focus distance is used.",
    smooth      = "Fills discs so they look solid instead of grainy.\nLeave on; off gives slightly crisper but speckled discs.",
    clean_edges = "Stops sharp subjects leaking a pale ghost outline into the blurred background.\nVanilla has this flaw too.",
}

registerForEvent("onDraw", function()
    if not overlayOpen then return end
    if os.clock() - lastStatusRead > 0.1 then readStatus(); lastStatusRead = os.clock() end

    local _, screen = GetDisplayResolution()
    ImGui.SetNextWindowSizeConstraints(0, 0, 10000, math.max(screen * 0.3, screen * 0.93 - panelY))
    if ImGui.Begin("3 Background Problem", ImGuiWindowFlags.AlwaysAutoResize) then
        _, panelY = ImGui.GetWindowPos()
        local c
        S.enabled, c = ImGui.Checkbox("Bokeh on  (off = vanilla DoF)", S.enabled); changed(c); help(HINTS.enabled)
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
        S.strength = stepper("Strength", S.strength, 0.25, 6.0, 0.25, "x%.2f", false, HINTS.strength)

        ImGui.Spacing()
        ImGui.Text("Focus")
        ImGui.Separator()
        S.sharp_depth = stepper("Sharp depth", S.sharp_depth, 0, 40, 5, "%.0f %%", false, HINTS.sharp_depth)
        focusView, c = ImGui.Checkbox("Show what is in focus", focusView); changed(c); help(HINTS.focus_view)
        S.eye_focus, c = ImGui.Checkbox("Autofocus on the eyes", S.eye_focus); changed(c); help(HINTS.eye_focus)
        S.moving_camera, c = ImGui.Checkbox("Real lens blur in Space photos", S.moving_camera); changed(c); help(HINTS.moving_camera)

        ImGui.Spacing()
        ImGui.Text("Light discs")
        ImGui.Separator()
        S.highlight_gain = stepper("Highlight boost", S.highlight_gain, 0.0, 8.0, 0.5, "%.1f", false, HINTS.hl_gain)
        ImGui.BeginDisabled(S.highlight_gain == 0)
        S.highlight_threshold = stepper("Highlight threshold", S.highlight_threshold, 0.2, 4.0, 0.1, "%.2f", false, HINTS.hl_thresh)
        S.glow = stepper("Dreamy glow", S.glow, 0.0, 1.0, 0.05, "%.2f", false, HINTS.glow)
        ImGui.EndDisabled()
        S.blades = combo("Aperture shape", S.blades, SHAPES, SHAPE_VALUE, HINTS.shape)
        ImGui.BeginDisabled(S.blades == 0)
        S.blade_rotation = stepper("Blade rotation", S.blade_rotation, 0, 360, 5, "%.0f deg", false, HINTS.rotation)
        ImGui.EndDisabled()
        S.cat_eye    = stepper("Cat-eye", S.cat_eye, 0.0, 1.0, 0.1, "%.1f", false, HINTS.cat_eye)
        S.anamorphic = stepper("Anamorphic", S.anamorphic, 0.0, 1.0, 0.1, "%.1f", false, HINTS.anamorphic)
        S.disc_edge  = stepper("Disc edge", S.disc_edge, -1.0, 1.0, 0.1, "%.1f", false, HINTS.disc_edge)
        S.fringe     = stepper("Colour fringe", S.fringe, 0.0, 1.0, 0.1, "%.1f", false, HINTS.fringe)

        ImGui.Spacing()
        if ImGui.CollapsingHeader("Advanced") then
            S.clean_edges, c = ImGui.Checkbox("Clean edges (no ghost halo)", S.clean_edges); changed(c); help(HINTS.clean_edges)
            S.quality = combo("Quality", S.quality, QUALITIES, QUALITY_VALUE, HINTS.quality)
            S.smooth, c = ImGui.Checkbox("Solid discs", S.smooth); changed(c); help(HINTS.smooth)
            S.max_radius = stepper("Blur size limit", S.max_radius, 16, 96, 4, nil, true, HINTS.limit)
        end
        ImGui.EndDisabled()

        ImGui.Spacing()
        ImGui.BeginDisabled(before == nil)
        if ImGui.Button("Undo") then before, S = S, before; dirty = true end
        ImGui.EndDisabled()
        if hovered() then ImGui.SetTooltip("Back to your own settings from before the last preset or reset.\nPress again to compare.") end
        ImGui.SameLine()
        if ImGui.Button("Reset to defaults") then remember(true); S = copyDefaults(); focusView = false; dirty = true end

        ImGui.Separator()
        if status.state == "building" then ImGui.TextColored(state[2][1], state[2][2], state[2][3], 1.0, state[1])
        else ImGui.TextDisabled("Photo Mode's aperture still sets the blur: lowest = most.") end
        ImGui.TextDisabled("For a photo, close this overlay and press Space.")
    end
    ImGui.End()
end)
