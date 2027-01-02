--!strict
-- SPDX-License-Identifier: GPL-3.0-only
-- Copyright (c) 2026 SuperEpicFuntime contributors

local Registry = require("universal_settings_registry")
local Batches = require("universal_settings_batches")
local ViseMenu = require("universal_settings_vise_menu")
local Storage = require("universal_settings_storage")
local Native = require("universal_settings_native")
local Hubs = require("universal_settings_hubs")

local PROTOCOL = 1
local EVENT_DISCOVER = "universal_settings:discover"
local EVENT_CONFIG = "universal_settings:config"
local EVENT_HUBS = "universal_settings:hubs"
local EVENT_REGISTER = "universal_settings:register"
local EVENT_UNREGISTER = "universal_settings:unregister"
local EVENT_SET = "universal_settings:set"
local EVENT_RESET = "universal_settings:reset"
local EVENT_EXPORT = "universal_settings:export"
local EVENT_EXPORTED = "universal_settings:exported"
local EVENT_IMPORT = "universal_settings:import"
local EVENT_CHANGED = "universal_settings:changed"
local EVENT_RESULT = "universal_settings:result"
local EVENT_READY = "universal_settings:ready"
local EVENT_MENU_SCAN = "universal_settings:vise_menu_scan"
local EVENT_MENU_PAGE = "universal_settings:vise_menu_page"
local EVENT_MENU_SET = "universal_settings:vise_menu_set"
local EVENT_MENU_INVOKE = "universal_settings:vise_menu_invoke"
local EVENT_PAGE = "universal_settings:page"
local EVENT_PAGE_GONE = "universal_settings:page_gone"
local EVENT_PAGE_STATE = "universal_settings:page_state"
local EVENT_PAGE_SET = "universal_settings:page_set"
local EVENT_RELOAD = "universal_settings:reload"
local EVENT_RELOAD_SCRIPTS = "universal_settings:reload_scripts"
local NATIVE_SET = "vise-mod-settings:set"
local NATIVE_ASK = "vise-mod-settings:ask"
local NATIVE_OFFER = "vise-mod-settings:offer"
local BUILTIN_ID = "universal_settings"
local DISCOVERY_ID = "discover_vise_menu"
local DISCOVERY_MODE_ID = "discovery_mode"
local CONTROLLER_ID = "controller_fine"

local registry = Registry.new({
    load = function() return Storage.load(vise.storage) end,
    save = function(values) return Storage.save(vise.storage, values) end,
})
local registrations: { [string]: Batches.Pending } = {}
local menuRows: { [string]: { [string]: string } } = {}
local menuMods: { [string]: boolean } = {}
local menuSnapshot: { [string]: { name: string, rows: { any } } } = {}
local menuPipeWarned = false
local pageActive = false -- the bridge shows VISE's own Settings page, so the older provider is not needed
local reloadTimers: { [string]: number } = {}
local builtinFallback = true
local hot = vise.hot.take()
local hubs: Hubs.Bridge? = nil
local native = Native.new(registry, function(event: string, payload: any)
    vise.events.emit(event, payload)
end)

if typeof(hot) == "table" then
    local saved = hot :: any
    if typeof(saved.mods) == "table" then
        for _, item in saved.mods do
            if typeof(item) == "table" and typeof(item.definition) == "table" and typeof(item.settings) == "table" then
                local ok = registry:register(item.definition, item.settings)
                if ok and typeof(item.values) == "table" then
                    for id, value in item.values do registry:sync(item.definition.id, id, value) end
                end
            end
        end
    end
    if typeof(saved.menuRows) == "table" then menuRows = saved.menuRows end
    if typeof(saved.menuMods) == "table" then menuMods = saved.menuMods end
    if typeof(saved.pageActive) == "boolean" then pageActive = saved.pageActive end
    if typeof(saved.menuPipeWarned) == "boolean" then menuPipeWarned = saved.menuPipeWarned end
    if typeof(saved.builtinFallback) == "boolean" then builtinFallback = saved.builtinFallback end
end

vise.hot.keep(function()
    local mods = {}
    for _, mod in registry:list() do
        local values = {}
        for _, setting in mod.settings do values[setting.id] = registry:get(mod.definition.id, setting.id) end
        table.insert(mods, { definition = mod.definition, settings = mod.settings, values = values })
    end
    return { mods = mods, menuRows = menuRows, menuMods = menuMods, pageActive = pageActive,
        menuPipeWarned = menuPipeWarned, builtinFallback = builtinFallback }
end)

local builtinOk, builtinError = registry:register({ id = BUILTIN_ID, name = "Universal Settings" }, {
    { id = DISCOVERY_ID, label = "Discover VISE Menu switches", type = "boolean", default = true },
    { id = DISCOVERY_MODE_ID, label = "Automatic config discovery", type = "enum", default = "default",
        options = { "safe", "default", "aggressive" },
        description = "Safe: boolean words only.~n~Default: also documented 1/0 switches.~n~Aggressive: also boolean-looking keys and documented numeric ranges." },
    { id = CONTROLLER_ID, label = "Controller L2/R2 coarse adjustment", type = "boolean", default = true,
        description = "L2 decreases and R2 increases a focused slider by its coarse step. Hold to repeat.~n~D-pad Left/Right use the regular step." },
})
if not builtinOk then
    vise.log("universal_settings: could not register native discovery switch: " .. tostring(builtinError))
end

local function discoveryEnabled(): boolean
    if not builtinOk then return builtinFallback end
    return registry:get(BUILTIN_ID, DISCOVERY_ID) ~= false
end

local function emitResult(operation: string, modId: unknown, settingId: unknown, ok: boolean, err: string?)
    vise.events.emit(EVENT_RESULT, { protocol = PROTOCOL, operation = operation, mod_id = modId,
        setting_id = settingId, ok = ok, error = err })
end

local function emitChange(modId: string, settingId: string, value: Registry.SettingValue?, source: string)
    vise.events.emit(EVENT_CHANGED, { protocol = PROTOCOL, mod_id = modId, setting_id = settingId,
        value = value, source = source })
    if hubs ~= nil and source ~= "registration" then hubs:change(modId, settingId, value) end
end

-- VISE drops events above 512 values or 32 KB, so big mods go in parts.
local function sendPage(modId: string)
    local mod = registry:mod(modId)
    if mod == nil then return end
    local parts: { { any } } = { {} }
    local cost = 0
    for _, row in registry:pageRows(modId) do
        local options = row.options or {}
        local size = 14 + #options
        if cost + size > 360 or #parts[#parts] >= 40 then
            table.insert(parts, {})
            cost = 0
        end
        table.insert(parts[#parts], row)
        cost += size
    end
    for index, rows in parts do
        vise.events.emit(EVENT_PAGE, { protocol = PROTOCOL, id = modId, name = mod.definition.name,
            restart = registry:restartOnly(modId), live = mod.definition.live, pause_entries = mod.definition.pause_entries,
            owns_pause_entry = mod.definition.owns_pause_entry, category_tabs = mod.definition.category_tabs,
            index = index, total = #parts, rows = rows })
    end
end

local function offer(modId: string)
    if hubs ~= nil and hubs:blocked(modId) then return end
    sendPage(modId)
    if pageActive then return end
    if modId == BUILTIN_ID and not builtinOk then
        vise.events.emit(NATIVE_OFFER, { id = BUILTIN_ID, title = "Universal Settings", rows = {
            { key = DISCOVERY_ID, label = "Discover VISE Menu switches", on = builtinFallback },
        } })
        return
    end
    native:offer(modId)
end

local function offerAll()
    if not builtinOk then offer(BUILTIN_ID) end
    for _, mod in registry:list() do
        offer(mod.definition.id)
    end
end

local function gone(modId: string)
    if reloadTimers[modId] ~= nil then vise.timer.cancel(reloadTimers[modId]); reloadTimers[modId] = nil end
    vise.events.emit(EVENT_PAGE_GONE, { protocol = PROTOCOL, id = modId })
    native:gone(modId)
end

local function normalized(value: string): string
    return (string.gsub(string.lower(value), "[^%w]", ""))
end

local function generic(id: string, sync: boolean?): boolean
    return sync == true and string.sub(id, 1, 7) == "config_"
end

local function matchingGeneric(id: string, owner: string, sync: boolean?): boolean
    return generic(id, sync) and normalized(string.sub(id, 8)) == normalized(owner)
end

hubs = Hubs.new(registry, function(event: string, payload: any) vise.events.emit(event, payload) end,
    offer, gone, emitChange)

local function scheduleReload(modId: string)
    local mod = registry:mod(modId)
    if mod == nil or modId == BUILTIN_ID then return end
    local custom = mod.definition.reload_event
    if mod.definition.sync == true or (custom == nil and (mod.definition.live == "watch" or mod.definition.live == "menu")) then return end
    if reloadTimers[modId] ~= nil then vise.timer.cancel(reloadTimers[modId]) end
    reloadTimers[modId] = vise.timer.after(1000, function()
        reloadTimers[modId] = nil
        local current = registry:mod(modId)
        if current == nil then return end
        if current.definition.reload_scripts == true then
            vise.events.emit(EVENT_RELOAD_SCRIPTS, { protocol = PROTOCOL, mod_id = modId })
        else
            vise.events.emit(custom or EVENT_RELOAD, { protocol = PROTOCOL, mod_id = modId })
        end
    end)
end

local function setValue(modId: string, settingId: string, value: unknown, source: string): boolean
    local ok, err, saved = registry:set(modId, settingId, value)
    if not ok then
        vise.log(string.format("universal_settings: rejected %s.%s: %s", tostring(modId), tostring(settingId), err or "unknown error"))
        emitResult("set", modId, settingId, false, err)
        return false
    end
    emitResult("set", modId, settingId, true, nil)
    emitChange(modId, settingId, saved, source)
    scheduleReload(modId)
    local rows = menuRows[modId]
    if rows ~= nil and rows[settingId] ~= nil then
        vise.events.emit(EVENT_MENU_SET, { row_id = rows[settingId], value = saved })
    end
    if modId == BUILTIN_ID and settingId == DISCOVERY_ID then
        vise.events.emit(EVENT_MENU_SCAN, { enabled = saved == true })
    end
    offer(modId)
    return true
end

-- Pages of mods whose own config file is already registered would show every switch twice.
local function coveredPages(): { [string]: boolean }
    local covered: { [string]: boolean } = {}
    for _, mod in registry:list() do
        for _, page in mod.definition.menu_pages or {} do covered[ViseMenu.modId(page)] = true end
    end
    return covered
end

local function finishMenuScan()
    local found: { [string]: boolean } = {}
    local covered = coveredPages()
    for modId, group in menuSnapshot do
        if covered[modId] then continue end
        local settings = {}
        local ids = {}
        local seen: { [string]: boolean } = {}
        for _, row in group.rows do
            if row.kind == "toggle" and seen[row.id] == nil then
                local setting = ViseMenu.setting(row)
                if setting ~= nil then
                    seen[row.id] = true
                    table.insert(settings, setting)
                    ids[setting.id] = row.id
                end
            end
        end
        if #settings > 0 then
            local existing = registry:mod(modId)
            local same = ViseMenu.same(existing, settings)
            local ok, err = true, nil
            if not same then
                ok, err = registry:register({ id = modId, name = group.name, live = "menu" }, settings)
            end
            if ok then
                for _, setting in settings do
                    if registry:get(modId, setting.id) ~= setting.default then
                        registry:sync(modId, setting.id, setting.default)
                    end
                end
                menuRows[modId] = ids
                menuMods[modId] = true
                found[modId] = true
                offer(modId)
                if not same then vise.log(string.format("universal_settings: discovered %s (%d switches)", modId, #settings)) end
            else
                vise.log("universal_settings: VISE menu registration rejected: " .. tostring(err))
            end
        end
    end
    for modId in menuMods do
        if found[modId] == nil then
            registry:unregister(modId)
            gone(modId)
            menuRows[modId] = nil
            menuMods[modId] = nil
        end
    end
end

vise.events.on(EVENT_REGISTER, function(payload)
    if typeof(payload) ~= "table" or payload.protocol ~= PROTOCOL then return end
    local modId = if typeof(payload.mod) == "table" then payload.mod.id else nil
    local accepted, batchError, complete, settings = Batches.collect(registrations, payload.mod, payload.settings, payload.batch)
    if not accepted then
        emitResult("register", modId, nil, false, batchError)
        return
    end
    if not complete then return end
    if typeof(modId) == "string" and generic(modId, payload.mod.sync) then
        for _, mod in registry:list() do
            if not generic(mod.definition.id, mod.definition.sync) and matchingGeneric(modId, mod.definition.id, payload.mod.sync) then
                emitResult("register", modId, nil, true, nil)
                return
            end
        end
    elseif typeof(modId) == "string" then
        for _, mod in registry:list() do
            if matchingGeneric(mod.definition.id, modId, mod.definition.sync) then
                registry:unregister(mod.definition.id)
                gone(mod.definition.id)
            end
        end
    end
    local ok, err = registry:register(payload.mod, settings)
    if ok then
        for _, page in payload.mod.menu_pages or {} do
            local generic = ViseMenu.modId(page)
            if menuMods[generic] == true then
                registry:unregister(generic)
                gone(generic)
                menuRows[generic] = nil
                menuMods[generic] = nil
            end
        end
        offer(modId)
        if payload.mod.sync ~= true then
            vise.log(string.format("universal_settings: registered %s (%d settings, %d switches)", tostring(modId), #settings, #registry:nativeRows(modId)))
        end
        for _, setting in settings do
            emitChange(modId, setting.id, registry:get(modId, setting.id), "registration")
        end
    else
        vise.log("universal_settings: registration rejected for " .. tostring(modId) .. ": " .. tostring(err))
    end
    emitResult("register", modId, nil, ok, err)
end)

vise.events.on(EVENT_UNREGISTER, function(payload)
    if typeof(payload) ~= "table" or payload.protocol ~= PROTOCOL then return end
    local ok, err = registry:unregister(payload.mod_id)
    if ok then gone(payload.mod_id) end
    emitResult("unregister", payload.mod_id, nil, ok, err)
end)

vise.events.on(EVENT_CONFIG, function(payload)
    if typeof(payload) ~= "table" or payload.protocol ~= PROTOCOL then return end
    local changed = false
    if typeof(payload.discover_vise_menu) == "boolean" then
        local previous = registry:get(BUILTIN_ID, DISCOVERY_ID)
        local ok = registry:sync(BUILTIN_ID, DISCOVERY_ID, payload.discover_vise_menu)
        if ok and previous ~= payload.discover_vise_menu then
            changed = true; vise.events.emit(EVENT_MENU_SCAN, { enabled = payload.discover_vise_menu })
        end
    end
    if typeof(payload.controller_fine) == "boolean" then
        local previous = registry:get(BUILTIN_ID, CONTROLLER_ID)
        local ok = registry:sync(BUILTIN_ID, CONTROLLER_ID, payload.controller_fine)
        if ok and previous ~= payload.controller_fine then changed = true end
    end
    if typeof(payload.discovery_mode) == "string" then
        local previous = registry:get(BUILTIN_ID, DISCOVERY_MODE_ID)
        local ok = registry:sync(BUILTIN_ID, DISCOVERY_MODE_ID, payload.discovery_mode)
        if ok and previous ~= payload.discovery_mode then changed = true end
    end
    if changed then offer(BUILTIN_ID) end
end)

vise.events.on(EVENT_HUBS, function(payload)
    if hubs ~= nil and typeof(payload) == "table" and payload.protocol == PROTOCOL then hubs:status(payload) end
end)

vise.events.on("mod-settings:declare", function(payload)
    if hubs ~= nil then hubs:declare(payload) end
end)

vise.events.on("mod-settings:remove", function(payload)
    if hubs ~= nil then hubs:remove(payload) end
end)

vise.events.on("mod-settings:set", function(payload)
    if hubs ~= nil then hubs:external(payload, "event") end
end)

vise.events.on("mod-settings:values", function(payload)
    if hubs ~= nil then hubs:values(payload) end
end)

vise.events.on("mod-settings:changed", function(payload)
    if hubs ~= nil then hubs:external(payload, "native") end
end)

vise.events.on("mcm.v1.register", function(payload)
    if hubs ~= nil then hubs:mcmRegister(payload) end
end)

vise.events.on("mcm.v1.unregister", function(payload)
    if hubs ~= nil then hubs:mcmRemove(payload) end
end)

vise.events.on(EVENT_SET, function(payload)
    if typeof(payload) == "table" and payload.protocol == PROTOCOL then
        setValue(payload.mod_id, payload.setting_id, payload.value, "event")
    end
end)

vise.events.on(EVENT_PAGE_SET, function(payload)
    if typeof(payload) == "table" and payload.protocol == PROTOCOL then
        if payload.setting_id == "@menu_event" then
            local mod = if typeof(payload.mod_id) == "string" then registry:mod(payload.mod_id) else nil
            if mod ~= nil and mod.definition.menu_event ~= nil then
                vise.events.emit(mod.definition.menu_event, { protocol = PROTOCOL, mod_id = payload.mod_id })
            end
            return
        end
        local ok, err, saved = registry:set(payload.mod_id, payload.setting_id, payload.value)
        if not ok then
            vise.log(string.format("universal_settings: rejected %s.%s: %s", tostring(payload.mod_id), tostring(payload.setting_id), err or "unknown error"))
            emitResult("set", payload.mod_id, payload.setting_id, false, err)
            return
        end
        emitResult("set", payload.mod_id, payload.setting_id, true, nil)
        emitChange(payload.mod_id, payload.setting_id, saved, "native")
        scheduleReload(payload.mod_id)
        if payload.direct ~= true then
            local rows = menuRows[payload.mod_id]
            if rows ~= nil and rows[payload.setting_id] ~= nil then
                vise.events.emit(EVENT_MENU_SET, { row_id = rows[payload.setting_id], value = saved })
            end
        end
        if payload.mod_id == BUILTIN_ID and payload.setting_id == DISCOVERY_ID then
            vise.events.emit(EVENT_MENU_SCAN, { enabled = saved == true })
        end
        offer(payload.mod_id)
    end
end)

vise.events.on(EVENT_PAGE_STATE, function(payload)
    if typeof(payload) ~= "table" or payload.protocol ~= PROTOCOL or typeof(payload.active) ~= "boolean"
        or payload.active == pageActive then return end
    pageActive = payload.active
    if pageActive then
        for _, mod in registry:list() do native:gone(mod.definition.id) end
        vise.events.emit("vise-mod-settings:gone", { id = BUILTIN_ID })
    else
        offerAll()
    end
end)

vise.events.on(NATIVE_ASK, function()
    offerAll()
    vise.events.emit(EVENT_DISCOVER, { protocol = PROTOCOL })
end)

vise.events.on(NATIVE_SET, function(payload)
    if typeof(payload) ~= "table" or typeof(payload.id) ~= "string" or typeof(payload.key) ~= "string"
        or typeof(payload.on) ~= "boolean" then return end
    local owner = native:owner(payload.id)
    local mod = registry:mod(owner)
    if owner == BUILTIN_ID and not builtinOk and payload.key == DISCOVERY_ID then
        builtinFallback = payload.on
        vise.events.emit(EVENT_MENU_SCAN, { enabled = builtinFallback })
        offer(BUILTIN_ID)
        return
    end
    if mod == nil then return end
    for _, setting in mod.settings do
        if setting.id == payload.key and setting.type == "boolean" and setting.read_only ~= true then
            setValue(owner, payload.key, payload.on, "native")
            return
        end
    end
end)

vise.events.on(EVENT_RESET, function(payload)
    if typeof(payload) ~= "table" or payload.protocol ~= PROTOCOL then return end
    local ok, err, changed = registry:reset(payload.mod_id, payload.category)
    if ok then
        for _, settingId in changed or {} do
            emitChange(payload.mod_id, settingId, registry:get(payload.mod_id, settingId), "reset")
        end
        offer(payload.mod_id)
    end
    emitResult("reset", payload.mod_id, nil, ok, err)
end)

vise.events.on(EVENT_EXPORT, function(payload)
    if typeof(payload) == "table" and payload.protocol == PROTOCOL then
        vise.events.emit(EVENT_EXPORTED, { protocol = PROTOCOL, data = registry:export() })
    end
end)

vise.events.on(EVENT_IMPORT, function(payload)
    if typeof(payload) ~= "table" or payload.protocol ~= PROTOCOL then return end
    local ok, err, changed = registry:import(payload.data)
    if ok then
        for modId, settings in changed or {} do
            for _, settingId in settings do
                emitChange(modId, settingId, registry:get(modId, settingId), "import")
            end
            offer(modId)
        end
    end
    emitResult("import", nil, nil, ok, err)
end)

vise.events.on(EVENT_MENU_PAGE, function(payload)
    if typeof(payload) ~= "table" then return end
    if payload.ok ~= true then
        if payload.error == "disabled" and discoveryEnabled() and not menuPipeWarned then
            menuPipeWarned = true
            vise.log("universal_settings: VISE Menu switch discovery is disabled; enable Local Control Pipe in VISE Menu > Settings > Key Bindings")
        end
        return
    end
    if not discoveryEnabled() then return end
    if payload.cmd ~= "list_rows" then return end
    if payload.offset == 0 then menuSnapshot = {} end
    for _, row in ViseMenu.rows(payload) do
        if row.kind == "toggle" then
            local modId = ViseMenu.modId(row.page)
            if menuSnapshot[modId] == nil then menuSnapshot[modId] = { name = ViseMenu.name(row.page), rows = {} } end
            table.insert(menuSnapshot[modId].rows, row)
        end
    end
    if payload.truncated == false then finishMenuScan() end
end)

vise.on_unload(function(reason: string)
    if reason == "removed" then
        for _, mod in registry:list() do gone(mod.definition.id) end
    end
end)

vise.events.emit(EVENT_DISCOVER, { protocol = PROTOCOL })
vise.events.emit(EVENT_READY, { protocol = PROTOCOL })
vise.events.emit(EVENT_MENU_SCAN, { enabled = discoveryEnabled() })
offerAll()
vise.log("universal_settings: settings script ready; discovery=" .. tostring(discoveryEnabled()))
