-- Photo Mode Bokeh: CET panel. Writes settings.json, which the RED4ext plugin (PhotoBokeh.dll) watches and
-- applies live (it recompiles the bokeh shader in about 0.1 s). Open the CET overlay in Photo Mode to tweak.

local DEFAULTS = {
    enabled = true,
    strength = 3.0,             -- blur size relative to vanilla
    max_radius = 64,            -- cap, half-res pixels
    blades = 0,                 -- 0 = round, 5..9 = polygon
    blade_rotation = 0,         -- degrees
    highlight_gain = 1.0,       -- extra weight for bright pixels (punchier light discs)
    highlight_threshold = 1.0,  -- brightness where the boost starts
    quality = 96,               -- samples per pixel
    smooth = true,              -- solid discs (fills the gaps between samples)
    clean_edges = true,         -- sharp pixels never leak into the background blur (no ghost halo)
}

local S = {}
local overlayOpen = false
local dirty, lastSave = false, 0
local status, lastStatusRead = {}, -10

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
        end
    end
end

local function save()
    local f = io.open("settings.json", "w")
    if f then
        f:write(json.encode(S))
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

registerForEvent("onInit", function()
    load()
    save()   -- writes defaults on first run; the plugin picks the file up
end)

registerForEvent("onOverlayOpen", function() overlayOpen = true end)
registerForEvent("onOverlayClose", function() overlayOpen = false end)

registerForEvent("onUpdate", function()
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
    strength    = "Blur size compared with vanilla: x1 = vanilla amount, x3 = default.\nPhoto Mode's aperture still sets the base (0 = most blur).",
    limit       = "Caps the biggest discs; only matters when blur would exceed it.\nLower it if far lights look too big or grainy.",
    shape       = "Shape of the light discs.\nRound = modern lens; blades give polygon discs like a stopped-down lens.",
    rotation    = "Turns the polygon discs.",
    hl_gain     = "Makes bright lights stay crisp, punchy discs instead of fading into the blur.\n0 = plain average.",
    hl_thresh   = "How bright a light must be to get the boost.\nLower = more lights turn into bright discs.",
    quality     = "Samples per pixel. Higher = smoother discs, slightly slower.\nFast is fine for framing; Normal or High for the final shot.",
    smooth      = "Fills discs so they look solid instead of grainy.\nLeave on; off gives slightly crisper but speckled discs.",
    clean_edges = "Stops sharp subjects leaking a pale ghost outline into the blurred background.\nVanilla has this flaw too.",
}

registerForEvent("onDraw", function()
    if not overlayOpen then return end
    if os.clock() - lastStatusRead > 0.5 then readStatus(); lastStatusRead = os.clock() end

    if ImGui.Begin("Photo Mode Bokeh", ImGuiWindowFlags.AlwaysAutoResize) then
        local c
        S.enabled, c = ImGui.Checkbox("Bokeh on  (off = vanilla DoF)", S.enabled); changed(c); help(HINTS.enabled)
        ImGui.Separator()

        -- most used first: on/off, blur amount
        S.strength = stepper("Strength", S.strength, 0.25, 6.0, 0.25, "x%.2f", false, HINTS.strength)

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

        -- set-and-forget options, collapsed by default
        ImGui.Spacing()
        if ImGui.CollapsingHeader("Advanced") then
            S.clean_edges, c = ImGui.Checkbox("Clean edges (no ghost halo)", S.clean_edges); changed(c); help(HINTS.clean_edges)
            local qi = indexOf(QUALITY_VALUE, S.quality)
            local nq, qc = ImGui.Combo("Quality", qi - 1, QUALITIES, #QUALITIES)
            if qc then S.quality = QUALITY_VALUE[nq + 1]; dirty = true end
            help(HINTS.quality)
            S.smooth, c = ImGui.Checkbox("Smooth sampling noise", S.smooth); changed(c); help(HINTS.smooth)
            S.max_radius = stepper("Blur size limit", S.max_radius, 16, 96, 4, nil, true, HINTS.limit)
        end

        ImGui.Spacing()
        if ImGui.Button("Reset to defaults") then S = copyDefaults(); dirty = true end

        ImGui.Separator()
        ImGui.TextDisabled("Blur also follows Photo Mode's aperture (0 = most blur).\nDoF must be on. Press Space as usual.")
        ImGui.Text(string.format("Status: %s   passes %s/7   build %s ms",
            tostring(status.state or "?"), tostring(status.passes_found or 0), tostring(status.compile_ms or "-")))
        if status.error and status.error ~= "" then ImGui.TextWrapped("Shader error: " .. status.error) end
    end
    ImGui.End()
end)
