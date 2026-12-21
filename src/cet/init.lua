-- Photo Mode Bokeh: CET panel. Writes settings.json, which the RED4ext plugin (PhotoBokeh.dll) watches and
-- applies live (it recompiles the bokeh shader in about 0.1 s). Open the CET overlay in Photo Mode to tweak.

local DEFAULTS = {
    enabled = true,
    strength = 4.0,             -- blur size relative to vanilla
    max_radius = 80,            -- cap, half-res pixels
    blades = 0,                 -- 0 = round, 5..9 = polygon
    blade_rotation = 0,         -- degrees
    highlight_gain = 8.0,       -- extra weight for bright pixels (punchier light discs)
    highlight_threshold = 0.2,  -- brightness where the boost starts
    quality = 128,              -- samples per pixel
    smooth = true,              -- solid discs (fills the gaps between samples)
    clean_edges = true,         -- sharp pixels never leak into the background blur (no ghost halo)
    cat_eye = 0.0,              -- 0..1, discs squash towards the frame corners
    anamorphic = 0.0,           -- 0..1, tall oval discs
    disc_edge = 0.0,            -- -1 soft rim .. 0 even .. 1 bright rim
    fringe = 0.0,               -- 0..1, colour fringe on the discs
    sharp_depth = 20,           -- percent of the focus distance that stays fully sharp on each side at aperture 16; aperture scales it
    moving_camera = true,       -- Space photos: real lens blur from 25 camera positions
    eye_focus = true,           -- autofocus goes to the nearest eye
    photo_cover = true,         -- dark screen with a text while a Space photo moves the camera
}

-- looks only: focus and quality stay as they are
local LOOK_KEYS = { "strength", "max_radius", "blades", "blade_rotation", "highlight_gain", "highlight_threshold",
                    "cat_eye", "anamorphic", "disc_edge", "fringe" }
local PRESETS = {
    { name = "Default",      hint = "Big, bright, round discs.", v = {} },
    { name = "Subtle",       hint = "Close to the game's own look, only cleaner and rounder.",
      v = { strength = 1.5, highlight_gain = 1.0, highlight_threshold = 1.0 } },
    { name = "Portrait",     hint = "Creamy background, slight cat-eye, lights stay calm.",
      v = { strength = 3.0, highlight_gain = 2.0, highlight_threshold = 0.6, cat_eye = 0.4, disc_edge = -0.5 } },
    { name = "Night lights", hint = "Maximum discs for neon and city lights.",
      v = { strength = 5.0, max_radius = 96, cat_eye = 0.5 } },
    { name = "Cinema",       hint = "Tall oval discs, like an anamorphic film lens.",
      v = { anamorphic = 1.0, cat_eye = 0.3 } },
}

local S = {}
local overlayOpen = false
local dirty, lastSave = false, 0
local status, lastStatusRead = {}, -10
local focusView = false                 -- tints what is in focus, only while the overlay is open (never in a photo)
local photoMode = false                 -- the plugin replaces the blur only while Photo Mode is open
local lastModeCheck = -10
local autofocus = true                  -- Photo Mode's own autofocus switch

-- Eyes of the photo characters, for the focus of Space photos. The game has no eye position, but it has a slot on the
-- head bone; the eyes sit at a fixed place on it.
local characters = {}                   -- Photo Mode components seen since Photo Mode opened
local eyes, lastEyes = {}, -10          -- world positions, x y z x y z ...
local EYE = { x = 0.049, y = -0.100, z = 0.033 }   -- metres on the slot's axes: x = up, y = back of the head, z = sideways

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
                if DEFAULTS[k] == nil or type(v) == type(DEFAULTS[k]) then S[k] = v end   -- unknown keys kept (test switches)
            end
            S.photo_mode, S.focus_view, S.eyes, S.autofocus = nil, nil, nil, nil   -- live state, never restored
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
        if #eyes > 0 then out.eyes = eyes end
        f:write(json.encode(out))
        f:close()
    end
    dirty, lastSave = false, os.clock()
end

local function readStatus()
    local f = io.open("status.json", "r")
    if not f then status = { state = "plugin not running (is RED4ext installed?)" } return end
    local ok, data = pcall(function() return json.decode(f:read("*a")) end)
    f:close()
    if ok and type(data) == "table" then status = data end
end

local function indexOf(list, value)
    for i, v in ipairs(list) do if v == value then return i end end
    return 1
end

-- Photo Mode's own focus distance slider: the game stops it at 1 m, but its focus works closer than that
local FOCUS_ATTRIBUTE = 3
local FOCUS_MIN = 0.1
local focusItem = nil                   -- the slider's menu row while Photo Mode is open

-- the game hides the focus distance row while its autofocus is on
local function readAutofocus()
    local on = true
    if focusItem then
        local ok, visible = pcall(function() return focusItem:GetRootWidget():IsVisible() end)
        if ok then on = not visible end
    end
    if on ~= autofocus then autofocus = on; dirty = true end
end

local function readEyes()
    local out = {}
    for _, component in ipairs(characters) do
        pcall(function()
            local slots = component.fakePuppet:FindComponentByName("Item_Attachment_Slot")
            local found, head = slots:GetSlotTransform("Head")
            if not found then return end
            local p, q = WorldPosition.ToVector4(WorldTransform.GetWorldPosition(head)), WorldTransform.GetOrientation(head)
            local r, f, u = Quaternion.GetRight(q), Quaternion.GetForward(q), Quaternion.GetUp(q)
            for side = -1, 1, 2 do
                for _, k in ipairs({ "x", "y", "z" }) do
                    out[#out + 1] = math.floor((p[k] + r[k] * EYE.x + f[k] * EYE.y + u[k] * EYE.z * side) * 10000 + 0.5) / 10000
                end
            end
        end)
        if #out >= 48 then break end
    end
    local moved = #out ~= #eyes
    for i = 1, #out do moved = moved or math.abs(out[i] - eyes[i]) > 0.001 end
    if moved then eyes = out; dirty = true end
end

registerForEvent("onInit", function()
    load()
    save()   -- writes defaults on first run; the plugin picks the file up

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

-- the game moves that slider 1 cm per frame, so 8 m to 0.5 m takes 25 s: after a second of holding, speed up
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

-- While a Space photo is taken the game shows all 25 camera positions, which looks like a shaking camera. A dark screen covers
-- that. CET draws on the finished picture on the screen, not in the frames the photo is made of.
local cover = { step = 0, frames = 25, since = 0, read = -10 }
local function readCover()
    cover.read = os.clock()
    local f = io.open("status.json", "r")
    if not f then return end
    local ok, data = pcall(function() return json.decode(f:read("*a")) end)
    f:close()
    if not ok or type(data) ~= "table" then return end          -- the plugin is writing it right now
    local step = tonumber(data.photo) or 0
    if step ~= cover.step then cover.step, cover.since = step, os.clock() end
    cover.frames = tonumber(data.photo_frames) or 25
end

local function drawCover()
    if cover.step == 0 or os.clock() - cover.since > 15 then return end     -- never stay stuck on the screen
    local w, h = GetDisplayResolution()
    ImGui.SetNextWindowPos(0, 0)
    ImGui.SetNextWindowSize(w, h)
    ImGui.PushStyleVar(ImGuiStyleVar.WindowRounding, 0)
    ImGui.PushStyleVar(ImGuiStyleVar.WindowBorderSize, 0)
    ImGui.PushStyleColor(ImGuiCol.WindowBg, 0.02, 0.02, 0.03, 0.95)
    if ImGui.Begin("##PhotoBokehCover", ImGuiWindowFlags.NoDecoration + ImGuiWindowFlags.NoInputs + ImGuiWindowFlags.NoSavedSettings + ImGuiWindowFlags.NoMove) then
        local function line(text, y, scale)
            ImGui.SetWindowFontScale(scale)
            local tw = ImGui.CalcTextSize(text)
            ImGui.SetCursorPos((w - tw) / 2, y)
            ImGui.Text(text)
        end
        local size = h / 1080 * 18 / ImGui.GetFontSize()        -- same size on every screen
        line("Taking photo, hold on...", h * 0.47, size * 2)
        line(string.format("%d / %d", math.min(cover.frames, math.max(0, cover.step - 1)), cover.frames), h * 0.53, size * 1.3)
    end
    ImGui.End()
    ImGui.PopStyleColor()
    ImGui.PopStyleVar(2)
end

registerForEvent("onUpdate", function(dt)
    if os.clock() - lastModeCheck > 0.1 then
        lastModeCheck = os.clock()
        local on = inPhotoMode()
        if on ~= photoMode then
            photoMode = on
            if not on then focusItem = nil; characters, eyes = {}, {} end
            save()
        end
        if on then readAutofocus() end
    end
    if photoMode and S.eye_focus and os.clock() - lastEyes > 0.2 then lastEyes = os.clock(); readEyes() end
    if focusItem and photoMode and not pcall(speedUpFocus, dt) then focusItem = nil end
    -- throttle saves while a slider is dragged (the plugin rebuilds on every save)
    if dirty and os.clock() - lastSave > 0.15 then save() end
end)

registerHotkey("pb_toggle", "Toggle bokeh (compare with vanilla)", function()
    S.enabled = not S.enabled; save()
end)
registerHotkey("pb_stronger", "Bokeh: stronger", function()
    S.strength = math.min(6.0, S.strength + 0.25); save()
end)
registerHotkey("pb_weaker", "Bokeh: weaker", function()
    S.strength = math.max(0.25, S.strength - 0.25); save()
end)

local function changed(c) if c then dirty = true end end

-- grey "(?)" after the previous control; hovering it shows a short hint
local function help(text)
    ImGui.SameLine()
    ImGui.TextDisabled("(?)")
    if ImGui.IsItemHovered() then ImGui.SetTooltip(text) end
end

-- [<] slider [>] Label (?)  : the arrows nudge the value by `step`; the slider still drags
local function stepper(label, value, lo, hi, step, fmt, isInt, hint)
    local id = "##" .. label
    local nudged, c, v = false, false, value
    if ImGui.ArrowButton(id .. "_dec", ImGuiDir.Left) then v = value - step; nudged = true end
    ImGui.SameLine()
    ImGui.PushItemWidth(ImGui.GetFontSize() * 11)
    if isInt then
        local nv, ch = ImGui.SliderInt(id, value, lo, hi); if ch then v = nv; c = true end
    else
        local nv, ch = ImGui.SliderFloat(id, value, lo, hi, fmt); if ch then v = nv; c = true end
    end
    ImGui.PopItemWidth()
    ImGui.SameLine()
    if ImGui.ArrowButton(id .. "_inc", ImGuiDir.Right) then v = value + step; nudged = true end
    ImGui.SameLine()
    ImGui.Text(label)
    help(hint)
    if nudged then v = math.floor(v / step + 0.5) * step end   -- land on clean steps
    if nudged or c then
        v = math.min(hi, math.max(lo, v))
        dirty = true
    end
    return v
end

local HINTS = {
    enabled     = "Off = the game's own depth of field.\nHandy for quick before/after comparisons.",
    strength    = "Blur size compared with vanilla: x1 = vanilla amount, x4 = default.\nPhoto Mode's aperture still sets the base (1.0 = most blur).",
    limit       = "Caps the biggest discs; only matters when blur would exceed it.\nLower it if far lights look too big or grainy.",
    shape       = "Shape of the light discs.\nRound = modern lens; blades give polygon discs like a stopped-down lens.",
    rotation    = "Turns the polygon discs.",
    hl_gain     = "Makes bright lights stay crisp, punchy discs instead of fading into the blur.\n0 = plain average.",
    hl_thresh   = "How bright a light must be to get the boost.\nLower = more lights turn into bright discs.",
    cat_eye     = "Squashes the discs towards the corners of the picture, like a fast lens wide open.",
    anamorphic  = "Tall oval discs, the look of anamorphic film lenses. 1 = half as wide as tall.",
    disc_edge   = "How each disc is filled.\nBelow 0: fades towards the rim (creamy). Above 0: bright rim (soap bubbles).",
    fringe      = "Warm rim and bluish centre on the light discs, like an old lens.\nSubtle; pairs well with a bright disc edge. 0 = off.",
    sharp_depth = "Makes the sharp range around the focus wider or thinner, in the live view and in photos.\nPhoto Mode's aperture sets the range itself: 1 = razor thin with the biggest blur, higher = more in focus,\n100 = everything sharp. Raise this if the nose or hair goes soft; 0 = a pure lens at every aperture.",
    focus_view  = "Shows in green what is in focus.\nOnly visible while this overlay is open, so it never ends up in a photo.",
    quality     = "Samples per pixel. Higher = smoother discs, slightly slower.\nFast is fine for framing; Normal or High for the final shot.",
    moving_camera = "Space photos only: the camera moves a few centimetres between the 25 frames of a photo, like light\nthrough a real lens. Cleaner hair and edges, no extra photo time. The live view stays the same.",
    photo_cover = "Hides the shaking picture while the camera moves for a Space photo.\nOff = watch the camera at work. The photo is the same.",
    eye_focus   = "Photo Mode's autofocus aims a little behind the face. This moves it to the nearest eye in the picture,\nin the live view and in photos. With autofocus off, your own focus distance is used.",
    smooth      = "Fills discs so they look solid instead of grainy.\nLeave on; off gives slightly crisper but speckled discs.",
    clean_edges = "Stops sharp subjects leaking a pale ghost outline into the blurred background.\nVanilla has this flaw too.",
}

registerForEvent("onDraw", function()
    if photoMode and S.photo_cover and S.moving_camera then
        if os.clock() - cover.read > 0.03 then readCover() end
        drawCover()
    else cover.step = 0 end
    if not overlayOpen then return end
    if os.clock() - lastStatusRead > 0.5 then readStatus(); lastStatusRead = os.clock() end

    if ImGui.Begin("Photo Mode Bokeh", ImGuiWindowFlags.AlwaysAutoResize) then
        local c
        S.enabled, c = ImGui.Checkbox("Bokeh on  (off = vanilla DoF)", S.enabled); changed(c); help(HINTS.enabled)
        ImGui.Separator()

        -- most used first: on/off, blur amount
        for i, p in ipairs(PRESETS) do
            if i > 1 then ImGui.SameLine() end
            if ImGui.Button(p.name) then
                for _, k in ipairs(LOOK_KEYS) do S[k] = (p.v[k] ~= nil) and p.v[k] or DEFAULTS[k] end
                dirty = true
            end
            if ImGui.IsItemHovered() then ImGui.SetTooltip(p.hint) end
        end
        S.strength = stepper("Strength", S.strength, 0.25, 6.0, 0.25, "x%.2f", false, HINTS.strength)

        ImGui.Spacing()
        ImGui.Text("Focus")
        ImGui.Separator()
        S.sharp_depth = stepper("Sharp depth", S.sharp_depth, 0, 40, 5, "%.0f %%", false, HINTS.sharp_depth)
        focusView, c = ImGui.Checkbox("Show what is in focus", focusView); changed(c); help(HINTS.focus_view)

        S.eye_focus, c = ImGui.Checkbox("Autofocus on the eyes", S.eye_focus); changed(c); help(HINTS.eye_focus)
        S.moving_camera, c = ImGui.Checkbox("Real lens blur in Space photos", S.moving_camera); changed(c); help(HINTS.moving_camera)
        if S.moving_camera then
            S.photo_cover, c = ImGui.Checkbox("Dark screen while the photo is taken", S.photo_cover); changed(c); help(HINTS.photo_cover)
        end

        -- look of the light discs
        ImGui.Spacing()
        ImGui.Text("Light discs")
        ImGui.Separator()
        S.highlight_gain = stepper("Highlight boost", S.highlight_gain, 0.0, 8.0, 0.5, "%.1f", false, HINTS.hl_gain)
        S.highlight_threshold = stepper("Highlight threshold", S.highlight_threshold, 0.2, 4.0, 0.1, "%.2f", false, HINTS.hl_thresh)
        local si = indexOf(SHAPE_VALUE, S.blades)
        local ni, sc = ImGui.Combo("Aperture shape", si - 1, SHAPES, #SHAPES)
        if sc then S.blades = SHAPE_VALUE[ni + 1]; dirty = true end
        help(HINTS.shape)
        if S.blades > 0 then
            S.blade_rotation = stepper("Blade rotation", S.blade_rotation, 0, 360, 5, "%.0f deg", false, HINTS.rotation)
        end

        S.cat_eye    = stepper("Cat-eye", S.cat_eye, 0.0, 1.0, 0.1, "%.1f", false, HINTS.cat_eye)
        S.anamorphic = stepper("Anamorphic", S.anamorphic, 0.0, 1.0, 0.1, "%.1f", false, HINTS.anamorphic)
        S.disc_edge  = stepper("Disc edge", S.disc_edge, -1.0, 1.0, 0.1, "%.1f", false, HINTS.disc_edge)
        S.fringe     = stepper("Colour fringe", S.fringe, 0.0, 1.0, 0.1, "%.1f", false, HINTS.fringe)

        -- set-and-forget options, collapsed by default
        ImGui.Spacing()
        if ImGui.CollapsingHeader("Advanced") then
            S.clean_edges, c = ImGui.Checkbox("Clean edges (no ghost halo)", S.clean_edges); changed(c); help(HINTS.clean_edges)
            local qi = indexOf(QUALITY_VALUE, S.quality)
            local nq, qc = ImGui.Combo("Quality", qi - 1, QUALITIES, #QUALITIES)
            if qc then S.quality = QUALITY_VALUE[nq + 1]; dirty = true end
            help(HINTS.quality)
            S.smooth, c = ImGui.Checkbox("Solid discs", S.smooth); changed(c); help(HINTS.smooth)
            S.max_radius = stepper("Blur size limit", S.max_radius, 16, 96, 4, nil, true, HINTS.limit)
        end

        ImGui.Spacing()
        if ImGui.Button("Reset to defaults") then S = copyDefaults(); dirty = true end

        ImGui.Separator()
        ImGui.TextDisabled("Blur also follows Photo Mode's aperture (1.0 = most blur).\nDoF must be on. Press Space as usual.")
        ImGui.Text(string.format("Status: %s   shaders %s/6   build %s ms",
            tostring(status.state or "?"), tostring(status.passes_found or 0), tostring(status.compile_ms or "-")))
        if status.error and status.error ~= "" then ImGui.TextWrapped("Shader error: " .. status.error) end
    end
    ImGui.End()
end)
