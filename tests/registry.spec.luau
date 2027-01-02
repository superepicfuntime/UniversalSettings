--!strict

local Registry = require("../src/scripts/lib/universal_settings_registry")
local Batches = require("../src/scripts/lib/universal_settings_batches")
local ViseMenu = require("../src/scripts/lib/universal_settings_vise_menu")
local Storage = require("../src/scripts/lib/universal_settings_storage")
local Native = require("../src/scripts/lib/universal_settings_native")

local saved: unknown = nil
local failSave = false
local registry = Registry.new({
    load = function()
        return saved
    end,
    save = function(values)
        if failSave then
            return false
        end
        saved = values
        return true
    end,
})

local function expect(condition: boolean, message: string)
    if not condition then
        error(message)
    end
end

local ok, err = registry:register({
    id = "example",
    name = "Example",
}, {
    { id = "enabled", label = "Enabled", type = "boolean", default = true },
    { id = "count", label = "Count", type = "integer", default = 5, min = 0, max = 10, step = 1 },
    { id = "mode", label = "Mode", type = "enum", default = "normal", options = { "light", "normal" } },
    { id = "name", label = "Name", type = "string", default = "Default", max_length = 16 },
})
expect(ok, err or "registration failed")
expect(registry:get("example", "enabled") == true, "default value was not registered")

ok, err = registry:set("example", "count", 7)
expect(ok, err or "valid integer was rejected")
expect(registry:get("example", "count") == 7, "updated value was not stored")

ok = registry:set("example", "count", 7.5)
expect(not ok, "fractional integer was accepted")
expect(registry:get("example", "count") == 7, "rejected value changed state")

failSave = true
ok = registry:set("example", "enabled", false)
expect(not ok, "persistence failure was accepted")
expect(registry:get("example", "enabled") == true, "persistence failure changed state")
failSave = false

ok, err = registry:register({
    id = "example",
    name = "Example",
}, {
    { id = "count", label = "Count", type = "integer", default = 1, min = 0, max = 5, step = 1 },
})
expect(ok, err or "replacement registration failed")
expect(registry:get("example", "count") == 1, "invalid saved value did not reset to its default")
expect(registry:get("example", "enabled") == nil, "removed setting remained active")

local features = Registry.new({
    load = function()
        return nil
    end,
    save = function()
        return true
    end,
})

local featureMod = { id = "features", name = "Features" }
local function definitions(): { Registry.SettingDefinition }
    return {
        { id = "enabled", label = "Enabled", type = "boolean", default = true },
        { id = "mode", label = "Mode", type = "enum", default = "normal",
            options = { "normal", "advanced" }, category = "Gameplay",
            visible_if = { setting = "enabled", equals = true } },
        { id = "detail", label = "Detail", type = "integer", default = 2, min = 0, max = 10, category = "Gameplay",
            visible_if = { setting = "mode", not_equals = "normal" } },
        { id = "help", label = "Help", type = "string", default = "", category = "Help" },
    }
end

ok, err = features:register(featureMod, definitions())
expect(ok, err or "feature registration failed")
expect(features:visible("features", "enabled"), "root setting was hidden")
expect(features:visible("features", "mode"), "matching dependency was hidden")
expect(not features:visible("features", "detail"), "non-matching nested dependency was visible")
expect(not features:visible("features", "missing"), "unknown setting was visible")
expect(#features:pageRows("features") == 2 and #features:nativeRows("features") == 1,
    "page and native visibility did not use the same dependency result")

local categories = features:categories("features")
expect(#categories == 3, "categories were not grouped")
expect(categories[1].name == "Settings" and #categories[1].settings == 1, "uncategorized setting was misplaced")
expect(categories[2].name == "Gameplay" and #categories[2].settings == 2, "category grouping changed registration order")
expect(categories[3].name == "Help", "category order changed")

ok = features:set("features", "mode", "advanced")
expect(ok and features:visible("features", "detail"), "nested dependency did not become visible")
expect(#features:pageRows("features") == 3 and #features:nativeRows("features") == 1,
    "page visibility did not refresh after a dependency changed")
ok = features:set("features", "enabled", false)
expect(ok and not features:visible("features", "mode") and not features:visible("features", "detail"),
    "hiding a parent did not hide descendants")
ok = features:set("features", "detail", 4)
expect(ok and features:get("features", "detail") == 4, "hidden setting could not be changed via the protocol")
ok = features:set("features", "enabled", true)
expect(ok and features:visible("features", "detail"), "hidden value was lost when dependency became visible again")

local changed: { string }?
ok, err, changed = features:reset("features", "Gameplay")
expect(ok and changed ~= nil and #changed == 2, err or "category reset did not return changed settings")
expect(features:get("features", "mode") == "normal" and features:get("features", "detail") == 2,
    "category reset did not restore values")
expect(features:get("features", "enabled") == true, "category reset changed another category")
ok, err, changed = features:reset("features", "Gameplay")
expect(ok and changed ~= nil and #changed == 0, err or "unchanged reset emitted settings")
ok = features:reset("features", "Missing")
expect(not ok, "unknown category reset was accepted")
ok = features:set("features", "detail", 4)
expect(ok, "setting a value before invalid registration failed")

local invalid = definitions()
invalid[2].visible_if = { setting = "missing", equals = true }
ok = features:register(featureMod, invalid)
expect(not ok, "unknown visibility dependency was accepted")
expect(features:get("features", "detail") == 4, "invalid registration changed existing state")

invalid = definitions()
invalid[2].visible_if = { setting = "enabled", equals = 1 }
ok = features:register(featureMod, invalid)
expect(not ok, "incompatible visibility comparison was accepted")

invalid = definitions()
invalid[1].visible_if = { setting = "detail", equals = 2 }
ok = features:register(featureMod, invalid)
expect(not ok, "cyclic visibility dependency was accepted")

invalid = definitions()
invalid[2].visible_if = { setting = "enabled", equals = true, not_equals = false }
ok = features:register(featureMod, invalid)
expect(not ok, "ambiguous visibility comparison was accepted")

ok = features:register(featureMod, { [2] = { id = "sparse", label = "Sparse", type = "boolean", default = true } })
expect(not ok, "sparse setting array was accepted")

local negative = Registry.new({
    load = function() return nil end,
    save = function() return true end,
})
ok = negative:register({ id = "negative", name = "Negative" }, {
    { id = "count", label = "Count", type = "integer", default = -2, step = 2 },
})
expect(ok, "negative integer definition was rejected")
ok = negative:set("negative", "count", -3)
expect(not ok, "step alignment from zero was ignored without min")

local fine = Registry.new({ load = function() return nil end, save = function() return true end })
ok, err = fine:register({ id = "fine", name = "Fine" }, {
    { id = "amount", label = "Amount", type = "number", default = 0, min = 0, max = 1, step = 0.05, fine_step = 0.01 },
})
expect(ok, err or "fine slider registration failed")
ok = fine:set("fine", "amount", 0.01)
expect(ok and fine:get("fine", "amount") == 0.01, "the fine step did not permit off-coarse values")
ok = fine:set("fine", "amount", 0.015)
expect(not ok, "a value off the fine step was accepted")
expect(fine:pageRows("fine")[1].fine_step == 0.01, "fine step did not reach native page rows")
expect(fine:pageRows("fine")[1].coarse_step == 0.2, "automatic coarse steps did not balance ten regular steps against the range")
ok = fine:register({ id = "coarse", name = "Coarse" }, {
    { id = "large", label = "Large", type = "integer", default = 1, min = 1, max = 65535, step = 1 },
    { id = "small", label = "Small", type = "integer", default = 0, min = 0, max = 5, step = 1 },
    { id = "explicit", label = "Explicit", type = "number", default = 0, min = 0, max = 1, step = 0.01, coarse_step = 0.02 },
})
expect(ok and fine:pageRows("coarse")[1].coarse_step == 4000 and fine:pageRows("coarse")[2].coarse_step == 2
    and fine:pageRows("coarse")[3].coarse_step == 0.05, "coarse steps did not enforce at least 5% of the range")
ok = fine:register({ id = "bad", name = "Bad" }, {
    { id = "amount", label = "Amount", type = "integer", default = 0, min = 0, max = 10, step = 5, fine_step = 0.5 },
})
expect(not ok, "a fractional fine step was accepted for an integer")

local resetFails = false
local atomicReset = Registry.new({
    load = function() return nil end,
    save = function() return not resetFails end,
})
ok = atomicReset:register(featureMod, definitions())
expect(ok, "atomic-reset registration failed")
resetFails = false
ok = atomicReset:set("features", "detail", 4)
expect(ok, "atomic-reset setup failed")
resetFails = true
ok = atomicReset:reset("features")
expect(not ok and atomicReset:get("features", "detail") == 4, "failed reset changed state")
resetFails = false
ok, err, changed = atomicReset:reset("features")
expect(ok and changed ~= nil and #changed == 1, err or "full reset failed")
expect(atomicReset:get("features", "detail") == 2, "full reset did not restore values")

local transferFails = false
local transfer = Registry.new({
    load = function() return nil end,
    save = function() return not transferFails end,
})
ok = transfer:register(featureMod, definitions())
expect(ok, "transfer registration failed")
local exported = transfer:export()
expect(exported.schema == "universal_settings.values.v1", "export schema was incorrect")
expect(exported.mods.features.enabled == true, "export did not include registered values")

local imported: { [string]: { string } }?
ok, err, imported = transfer:import({
    schema = exported.schema,
    mods = { features = { enabled = false, detail = 8 } },
})
expect(ok and imported ~= nil and #imported.features == 2, err or "partial import failed")
expect(transfer:get("features", "enabled") == false and transfer:get("features", "detail") == 8,
    "import did not apply values")
expect(transfer:get("features", "mode") == "normal", "partial import changed an omitted value")

ok = transfer:import({ schema = exported.schema, mods = {
    features = { detail = 9, missing = 1 },
} })
expect(not ok and transfer:get("features", "detail") == 8, "invalid import partially applied")
ok = transfer:import({ schema = exported.schema, mods = { missing = {} } })
expect(not ok, "unknown import mod was accepted")
ok = transfer:import({ schema = "wrong", mods = {} })
expect(not ok, "unsupported import schema was accepted")
transferFails = true
ok = transfer:import({ schema = exported.schema, mods = { features = { detail = 10 } } })
expect(not ok and transfer:get("features", "detail") == 8, "failed import changed state")

local linked = Registry.new({
    load = function() return nil end,
    save = function() return true end,
})
ok = linked:register({ id = "linked", name = "Linked", menu_event = "linked:open_settings" }, {})
expect(ok and linked:list()[1].definition.menu_event == "linked:open_settings", "valid menu event was rejected")
ok = linked:register({ id = "linked", name = "Linked", menu_event = "universal_settings:reset" }, {})
expect(not ok, "reserved menu event was accepted")
ok = linked:register({ id = "linked", name = "Linked", menu_event = "vise.ui_kit.mods" }, {})
expect(not ok, "UI kit menu event was accepted")

local tabs = Registry.new({
    load = function() return nil end,
    save = function() return true end,
})
ok = tabs:register({ id = "first", name = "Duplicate" }, {})
expect(ok, "first tab registration failed")
ok = tabs:register({ id = "second", name = "Duplicate" }, {})
expect(ok, "second tab registration failed")
ok = tabs:register({ id = "reserved", name = "Duplicate (first)" }, {})
expect(ok, "reserved tab registration failed")
local names = tabs:tabNames()
expect(names.first ~= names.second and names.first ~= names.reserved, "mod tabs are not unique")
expect(names.reserved == "Duplicate (first)", "an explicitly named tab was renamed")
ok = tabs:register({ id = "trainer", name = "VISE Menu" }, {})
expect(ok and tabs:tabNames().trainer ~= "VISE Menu", "mod tab collided with the VISE Menu link")
ok = tabs:register({ id = "restart", name = "Restart" }, {
    { id = "mode", label = "Mode", type = "boolean", default = true, restart = true, description = "Mode details" },
    { id = "other", label = "Other", type = "boolean", default = false },
})
local restartMod = tabs:mod("restart")
expect(ok and restartMod ~= nil and restartMod.settings[1].restart == true, "restart marker was lost")
expect(tabs:pageRows("restart")[1].help == "Mode details~n~Restart the game to apply.",
    "per-setting restart notes did not get their own help line")

local pending = {}
local complete: boolean
local combined: { any }?
ok, err, complete, combined = Batches.collect(pending, { id = "batched" }, { "first" }, { index = 1, total = 2 })
expect(ok and not complete, err or "first chunk completed registration")
ok, err, complete, combined = Batches.collect(pending, { id = "batched" }, { "second" }, { index = 2, total = 2 })
expect(ok and complete and combined ~= nil and combined[1] == "first" and combined[2] == "second",
    err or "registration chunks were not combined")
ok = Batches.collect(pending, { id = "bad" }, {}, { index = 0, total = 2 })
expect(not ok, "invalid chunk was accepted")

local menuRows = ViseMenu.rows({ rows = {
    { id = "ext_drift/smoke", page = "ext_drift", label = "Smoke", kind = "toggle", bindable = true, value = true },
    { id = "self/god_mode", page = "self", label = "God", kind = "toggle", bindable = true, value = true },
    { id = "ext_drift/level", page = "ext_drift", label = "Level", kind = "int_slider", bindable = true, value = 4 },
} })
expect(#menuRows == 2 and ViseMenu.modId(menuRows[1].page) == "vise_menu_ext_drift", "VISE menu rows were not filtered")
local toggle = ViseMenu.setting(menuRows[1])
local slider = ViseMenu.setting(menuRows[2])
expect(toggle.type == "boolean" and toggle.default == true, "VISE toggle was not converted")
expect(slider.read_only == true and slider.default == "4", "VISE slider was not exposed read-only")
local choice = ViseMenu.setting({ id = "ext_drift/mode", page = "ext_drift", label = "Mode",
    kind = "choice", bindable = true, choice_label = "Normal", choice_index = 0 })
expect(choice.read_only == true and choice.default == "Normal", "VISE choice value was not exposed")
expect(ViseMenu.same({ settings = { toggle } }, { toggle }), "unchanged discovery would rebuild the menu")
expect(not ViseMenu.same({ settings = { toggle } }, { slider }), "changed discovery would not rebuild the menu")
ok = tabs:register({ id = "readonly", name = "Readonly" }, {
    { id = "value", label = "Value", type = "string", default = "before", read_only = true },
})
expect(ok, "read-only registration failed")
ok = tabs:set("readonly", "value", "after")
expect(not ok, "read-only setting was writable")
ok = tabs:sync("readonly", "value", "after")
expect(ok and tabs:get("readonly", "value") == "after", "read-only discovery could not sync")
ok = tabs:reset("readonly")
expect(not ok, "read-only reset was accepted")
local nativeRows = tabs:nativeRows("features")
expect(#nativeRows == 0, "missing mod produced native rows")
ok = tabs:register({ id = "native", name = "Native" }, {
    { id = "on", label = "On", type = "boolean", default = true },
    { id = "off", label = "Off", type = "boolean", default = false },
    { id = "locked", label = "Locked", type = "boolean", default = true, read_only = true },
    { id = "number", label = "Number", type = "integer", default = 1 },
})
nativeRows = tabs:nativeRows("native")
expect(ok and #nativeRows == 2 and nativeRows[1].key == "on" and nativeRows[1].on == true
    and nativeRows[2].on == false, "native rows included unsupported or read-only settings")
ok = tabs:set("native", "on", false)
expect(ok, "native setting setup failed")
ok = tabs:register({ id = "native", name = "Native", sync = true }, {
    { id = "on", label = "On", type = "boolean", default = true },
})
expect(ok and tabs:get("native", "on") == true, "file-backed registration did not refresh from the original file")

local many = {}
for index = 1, 130 do
    table.insert(many, { id = "switch" .. tostring(index), label = "Switch " .. tostring(index),
        type = "boolean", default = index % 2 == 0 })
end
ok = tabs:register({ id = "many", name = "Many" }, many)
local offers = tabs:nativeOffers("many")
expect(ok and #offers == 3 and #offers[1].rows == 64 and #offers[2].rows == 64 and #offers[3].rows == 2,
    "large switch lists were not split into native offers")
expect(offers[1].id ~= offers[2].id and offers[3].id ~= "many", "native offer ids collided")
local emitted = {}
local native = Native.new(tabs, function(event, payload)
    table.insert(emitted, { event = event, payload = payload })
end)
native:offer("many")
expect(#emitted == 3 and native:owner(offers[2].id) == "many", "native switch sections did not route to their mod")
native:gone("many")
expect(#emitted == 6 and native:owner(offers[2].id) == offers[2].id, "native switch sections were not removed")

local data: { [string]: any } = { values = { legacy = { old = true } }, unrelated = "keep" }
local store: Storage.Storage = {
    get = function(key: string) return data[key] end,
    set = function(key: string, value: unknown) data[key] = value; return true end,
    remove = function(key: string) data[key] = nil; return true end,
    keys = function(): { string }
        local keys: { string } = {}
        for key in data do table.insert(keys, key) end
        return keys
    end,
}
expect(Storage.load(store).legacy.old == true, "legacy settings were not migrated")
local persisted: Storage.Values = { large = {} }
for index = 1, 130 do persisted.large["switch" .. tostring(index)] = index % 2 == 0 end
expect(Storage.save(store, persisted), "chunked persistence failed")
expect(data.values == nil and data.unrelated == "keep", "migration removed unrelated storage")
expect(Storage.load(store).large.switch130 == true, "chunked settings were not loaded")

print("registry.spec: passed")
