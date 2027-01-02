--!strict
-- Runs in VISE's own Luau plugin (vise-mod-test) next to the shipped script. This file
-- plays the native Settings provider and a cooperating mod; nothing in it touches the
-- project's modules directly, so load-order bugs in the real script show up here.
local T = require("vise_test")

local offers: { [string]: any } = {}
local gone: { [string]: boolean } = {}
local changes: { any } = {}
local menuSets: { any } = {}
local reloads: { any } = {}
local scriptReloads = 0
local hubValues: { [string]: any } = {}
local hubChanges: { any } = {}
local menuActions: { any } = {}

vise.events.on("vise-mod-settings:offer", function(p)
    offers[p.id] = p
    gone[p.id] = nil
end)
vise.events.on("vise-mod-settings:gone", function(p)
    offers[p.id] = nil
    gone[p.id] = true
end)
vise.events.on("universal_settings:changed", function(p)
    if p.source ~= "registration" then table.insert(changes, p) end
end)
vise.events.on("universal_settings:vise_menu_set", function(p) table.insert(menuSets, p) end)
vise.events.on("universal_settings:reload", function(p) table.insert(reloads, p) end)
vise.events.on("sample:reload", function(p) table.insert(reloads, p) end)
vise.events.on("sample:open_menu", function(p) table.insert(menuActions, p) end)
vise.events.on("universal_settings:reload_scripts", function() scriptReloads += 1 end)
vise.events.on("mod-settings:values", function(p) hubValues[p.mod] = p.values end)
vise.events.on("mod-settings:changed", function(p) table.insert(hubChanges, p) end)

local pages: { [string]: any } = {}
vise.events.on("universal_settings:page", function(p) pages[p.id] = p end)

local function row(id: string, key: string): any
    local offer = offers[id]
    if offer == nil then return nil end
    for _, item in offer.rows do
        if item.key == key then return item end
    end
    return nil
end

T.test("Mod Settings declarations work without the hub and are hidden when it is active", function()
    vise.events.emit("universal_settings:hubs", { protocol = 1, mod_settings = false, leonida_mcm = false, mod_settings_files = {} })
    vise.events.emit("mod-settings:declare", { version = 1, id = "better_shopping", name = "Better Shopping", rows = {
        { kind = "list", key = "racks", label = "Progress on racks", default = 1, value = 1, options = { "3/13", "23%", "10 left", "Checkmark only" } },
        { kind = "switch", key = "map_checks", label = "Checkmarks", default = true, value = true },
    } })
    vise.events.emit("mod-settings:declare", { version = 1, id = "atm_mod", name = "Better ATMs", rows = {
        { kind = "switch", key = "on", label = "Use Better ATMs", default = true, value = true },
        { kind = "list", key = "digit", label = "Starting digit", default = 3, value = 3, options = { "1", "10", "100", "1K" } },
    } })
    T.wait(150)
    T.truthy(offers.better_shopping)
    T.truthy(offers.atm_mod)
    T.equal(hubValues.better_shopping.racks, 1)
    T.equal(hubValues.atm_mod.digit, 3)
    vise.events.emit("universal_settings:page_set", { protocol = 1, mod_id = "better_shopping", setting_id = "racks", value = "23%" })
    T.wait(100)
    T.equal(hubChanges[#hubChanges].mod, "better_shopping")
    T.equal(hubChanges[#hubChanges].key, "racks")
    T.equal(hubChanges[#hubChanges].value, 2)
    vise.events.emit("mod-settings:set", { mod = "atm_mod", key = "on", value = false })
    T.wait(100)
    T.equal(row("atm_mod", "on").on, false)
    vise.events.emit("universal_settings:hubs", { protocol = 1, mod_settings = true, leonida_mcm = false, mod_settings_files = {} })
    T.wait(100)
    T.equal(offers.better_shopping, nil)
    T.equal(offers.atm_mod, nil)
    vise.events.emit("mod-settings:values", { mod = "better_shopping", values = { racks = 3, map_checks = false } })
    T.wait(100)
    vise.events.emit("universal_settings:hubs", { protocol = 1, mod_settings = false, leonida_mcm = false, mod_settings_files = {} })
    T.wait(100)
    T.truthy(offers.better_shopping)
    T.equal(hubValues.better_shopping.racks, 3)
    T.equal(row("better_shopping", "map_checks").on, false)
end)

T.test("file-backed Mod Settings and Leonida MCM ownership suppress only matching mods", function()
    vise.events.emit("vise-mod-settings:ask", {})
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "file_hub", name = "File Hub" },
        settings = { { id = "on", label = "On", type = "boolean", default = true } } })
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "mcm_sample", name = "MCM Sample" },
        settings = { { id = "on", label = "On", type = "boolean", default = true } } })
    vise.events.emit("universal_settings:hubs", { protocol = 1, mod_settings = true, leonida_mcm = true, mod_settings_files = { "file_hub" } })
    vise.events.emit("mcm.v1.register", { mod_id = "mcm_sample" })
    T.wait(100)
    T.equal(offers.file_hub, nil)
    T.equal(offers.mcm_sample, nil)
    T.truthy(offers.universal_settings)
    vise.events.emit("mcm.v1.unregister", { mod_id = "mcm_sample" })
    T.wait(100)
    T.truthy(offers.mcm_sample)
    vise.events.emit("universal_settings:hubs", { protocol = 1, mod_settings = false, leonida_mcm = false, mod_settings_files = {} })
    T.wait(100)
    T.truthy(offers.file_hub)
end)

T.test("a late file adapter removes an already-discovered VISE Menu duplicate", function()
    vise.events.emit("universal_settings:vise_menu_page", { ok = true, cmd = "list_rows", offset = 0, count = 1,
        truncated = false, rows = { { id = "ext_reverse/on", page = "ext_reverse", label = "On", kind = "toggle", bindable = true, value = true } } })
    T.wait(100)
    T.truthy(offers.vise_menu_ext_reverse)
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "reverse", name = "Reverse", menu_pages = { "ext_reverse" } },
        settings = { { id = "on", label = "On", type = "boolean", default = true } } })
    T.wait(100)
    T.equal(offers.vise_menu_ext_reverse, nil)
    T.truthy(offers.reverse)
end)

T.test("deployed mod menu IDs suppress their VISE Menu duplicates", function()
    vise.events.emit("universal_settings:vise_menu_page", { ok = true, cmd = "list_rows", offset = 0, count = 2,
        truncated = false, rows = {
            { id = "ext_better_partner/on", page = "ext_better_partner", label = "On", kind = "toggle", bindable = true, value = true },
            { id = "ext_lively_npcs/on", page = "ext_lively_npcs", label = "On", kind = "toggle", bindable = true, value = true },
        } })
    T.wait(100)
    T.truthy(offers.vise_menu_ext_better_partner)
    T.truthy(offers.vise_menu_ext_lively_npcs)
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "better-partner", name = "Better Partner", menu_pages = { "ext_better_partner" } },
        settings = { { id = "on", label = "On", type = "boolean", default = true } } })
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "lively-npcs", name = "Lively NPCs", menu_pages = { "ext_lively_npcs" } },
        settings = { { id = "on", label = "On", type = "boolean", default = true } } })
    T.wait(100)
    T.equal(offers.vise_menu_ext_better_partner, nil)
    T.equal(offers.vise_menu_ext_lively_npcs, nil)
end)

T.test("a cooperating mod owns its matching generic config in either load order", function()
    local generic = { id = "config_NoWitnesses", name = "No Witnesses", sync = true }
    local own = { id = "no_witnesses", name = "No Witnesses", live = "menu" }
    local switches = { { id = "enabled", label = "Enabled", type = "boolean", default = true } }
    vise.events.emit("universal_settings:register", { protocol = 1, mod = generic, settings = switches })
    T.wait(100)
    T.truthy(offers.config_NoWitnesses)
    vise.events.emit("universal_settings:register", { protocol = 1, mod = own, settings = {
        { id = "sight", label = "Sight", type = "integer", default = 50, min = 20, max = 100, step = 5 },
    } })
    T.wait(100)
    T.equal(offers.config_NoWitnesses, nil)
    T.truthy(pages.no_witnesses)
    T.equal(pages.no_witnesses.rows[1].id, "sight")
    vise.events.emit("universal_settings:register", { protocol = 1, mod = generic, settings = switches })
    T.wait(100)
    T.equal(offers.config_NoWitnesses, nil)
    T.equal(pages.no_witnesses.rows[1].id, "sight")
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "another_mod", name = "Another Mod" }, settings = switches })
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "config_AnotherMod", name = "Another Mod", sync = true }, settings = switches })
    T.wait(100)
    T.truthy(offers.another_mod)
    T.equal(offers.config_AnotherMod, nil)
    vise.events.emit("universal_settings:register", { protocol = 1, mod = { id = "config_owner", name = "Owner" }, settings = switches })
    T.wait(100)
    T.truthy(offers.config_owner)
end)

T.test("the script loads and answers the provider with its own switch", function()
    vise.events.emit("vise-mod-settings:ask", {})
    T.wait(200)
    T.truthy(offers.universal_settings, "no offer: the native tab would stay hidden")
    T.equal(offers.universal_settings.title, "Universal Settings")
    T.equal(row("universal_settings", "discover_vise_menu").on, true)
    T.equal(row("universal_settings", "controller_fine").on, true)
    vise.events.emit("universal_settings:config", { protocol = 1, discover_vise_menu = false, controller_fine = false })
    T.wait(100)
    T.equal(row("universal_settings", "discover_vise_menu").on, false)
    T.equal(row("universal_settings", "controller_fine").on, false)
    vise.events.emit("universal_settings:config", { protocol = 1, discover_vise_menu = true, controller_fine = true })
    T.wait(100)
    T.equal(row("universal_settings", "controller_fine").on, true)
end)

T.test("automatic discovery tiers are exposed and synchronized in Universal Settings", function()
    vise.events.emit("vise-mod-settings:ask", {})
    T.wait(100)
    local mode = nil
    for _, setting in pages.universal_settings.rows do if setting.id == "discovery_mode" then mode = setting end end
    T.truthy(mode)
    T.equal(mode.value, 1)
    T.equal(mode.options[1], "safe")
    T.equal(mode.options[3], "aggressive")
    vise.events.emit("universal_settings:config", { protocol = 1, discovery_mode = "aggressive" })
    T.wait(100)
    for _, setting in pages.universal_settings.rows do if setting.id == "discovery_mode" then mode = setting end end
    T.equal(mode.value, 2)
    vise.events.emit("universal_settings:config", { protocol = 1, discovery_mode = "default" })
    T.wait(100)
end)

T.test("controller coarse adjustment is synchronized and the removed Y toggle is ignored", function()
    vise.events.emit("vise-mod-settings:ask", {})
    T.wait(100)
    local setting = nil
    for _, row in pages.universal_settings.rows do if row.id == "controller_fine" then setting = row end end
    T.truthy(setting)
    T.equal(setting.value, true)
    vise.events.emit("universal_settings:config", { protocol = 1, controller_fine = false, controller_step_toggle = true })
    T.wait(100)
    for _, row in pages.universal_settings.rows do
        T.equal(row.id ~= "controller_step_toggle", true)
        if row.id == "controller_fine" then setting = row end
    end
    T.equal(setting.value, false)
    vise.events.emit("universal_settings:config", { protocol = 1, controller_fine = true })
    T.wait(100)
end)

T.test("menu_event is an action row and emits only the mod's own event", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1, mod = { id = "menu_only", name = "Menu Only", menu_event = "sample:open_menu" }, settings = {},
    })
    T.wait(100)
    T.equal(#pages.menu_only.rows, 1)
    T.equal(pages.menu_only.rows[1].type, "action")
    T.equal(pages.menu_only.rows[1].id, "@menu_event")
    T.equal(offers.menu_only, nil)
    local before, changed = #menuActions, #changes
    vise.events.emit("universal_settings:page_set", { protocol = 1, mod_id = "menu_only", setting_id = "@menu_event" })
    T.wait(100)
    T.equal(#menuActions, before + 1)
    T.equal(menuActions[#menuActions].mod_id, "menu_only")
    T.equal(#changes, changed)
    vise.events.emit("universal_settings:page_set", { protocol = 1, mod_id = "missing", setting_id = "@menu_event" })
    T.wait(100)
    T.equal(#menuActions, before + 1)
end)

T.test("cooperating scripts get a debounced reload event", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1, mod = { id = "reloadable", name = "Reloadable", reload_event = "sample:reload" },
        settings = { { id = "on", label = "On", type = "boolean", default = true } },
    })
    T.wait(100)
    local before = #reloads
    vise.events.emit("universal_settings:set", { protocol = 1, mod_id = "reloadable", setting_id = "on", value = false })
    T.wait(100)
    vise.events.emit("universal_settings:set", { protocol = 1, mod_id = "reloadable", setting_id = "on", value = true })
    T.wait(1200)
    T.equal(#reloads, before + 1)
    T.equal(reloads[#reloads].mod_id, "reloadable")
end)

T.test("a cooperating script can opt in to a full Luau reload", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1, mod = { id = "scripted", name = "Scripted", reload_scripts = true },
        settings = { { id = "on", label = "On", type = "boolean", default = true } },
    })
    T.wait(100)
    local before = scriptReloads
    vise.events.emit("universal_settings:set", { protocol = 1, mod_id = "scripted", setting_id = "on", value = false })
    T.wait(1200)
    T.equal(scriptReloads, before + 1)
end)

T.test("a cooperating mod's switches reach the native tab", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1,
        mod = { id = "sample", name = "Sample" },
        settings = {
            { id = "fog", label = "Fog", type = "boolean", default = true },
            { id = "density", label = "Density", type = "integer", default = 5 },
            { id = "late", label = "Late", type = "boolean", default = false, restart = true },
        },
    })
    T.wait(200)
    T.truthy(offers.sample, "sample was not offered")
    T.equal(#offers.sample.rows, 2, "only switches are native rows")
    T.equal(row("sample", "fog").on, true)
    T.equal(row("sample", "late").label, "Late (restart)")
end)

T.test("a native change is stored, announced and offered again", function()
    vise.events.emit("vise-mod-settings:set", { id = "sample", key = "fog", on = false })
    T.wait(200)
    T.equal(row("sample", "fog").on, false)
    local last = changes[#changes]
    T.equal(last.mod_id, "sample")
    T.equal(last.setting_id, "fog")
    T.equal(last.value, false)
    T.equal(last.source, "native")
end)

T.test("VISE Menu toggles are offered and written back", function()
    vise.events.emit("universal_settings:vise_menu_page", {
        ok = true, cmd = "list_rows", offset = 0, count = 2, truncated = false,
        rows = {
            { id = "ext_demo/rain", page = "ext_demo", label = "Rain", kind = "toggle", bindable = true, value = false },
            { id = "self/god_mode", page = "self", label = "God mode", kind = "toggle", bindable = true, value = false },
        },
    })
    T.wait(200)
    T.truthy(offers.vise_menu_ext_demo, "extension page was not offered")
    T.equal(#offers.vise_menu_ext_demo.rows, 1)
    T.equal(offers.vise_menu_self, nil, "trainer cheats must not be offered")
    T.equal(pages.vise_menu_ext_demo.rows[1].menu_row, "ext_demo/rain")
    T.equal(pages.vise_menu_ext_demo.live, "menu")
    vise.events.emit("vise-mod-settings:set", { id = "vise_menu_ext_demo", key = "rain", on = true })
    T.wait(200)
    T.equal(menuSets[#menuSets].row_id, "ext_demo/rain")
    T.equal(menuSets[#menuSets].value, true)
end)

T.test("direct native menu changes are not sent to VISE a second time", function()
    local count = #menuSets
    vise.events.emit("universal_settings:page_set", {
        protocol = 1, mod_id = "vise_menu_ext_demo", setting_id = "rain", value = false, direct = true,
    })
    T.wait(100)
    T.equal(#menuSets, count, "a direct change was sent twice")
    T.equal(changes[#changes].value, false)
end)

T.test("repeated VISE rows and colliding slugs do not reject a mod", function()
    local first = { id = "ext_repeat/x~2", page = "ext_repeat", label = "One", kind = "toggle", bindable = true, value = true }
    local second = { id = "ext_repeat/x_2", page = "ext_repeat", label = "Two", kind = "toggle", bindable = true, value = false }
    vise.events.emit("universal_settings:vise_menu_page", {
        ok = true, cmd = "list_rows", offset = 0, count = 3, truncated = false, rows = { first, first, second },
    })
    T.wait(100)
    T.truthy(offers.vise_menu_ext_repeat)
    T.equal(#offers.vise_menu_ext_repeat.rows, 2)
    T.equal(offers.vise_menu_ext_repeat.rows[1].key ~= offers.vise_menu_ext_repeat.rows[2].key, true)
end)

T.test("a mod that already has a file adapter is not listed twice", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1,
        mod = { id = "filed", name = "Filed", sync = true, menu_pages = { "ext_filed" } },
        settings = { { id = "on", label = "On", type = "boolean", default = true, value = false } },
    })
    T.wait(100)
    T.equal(row("filed", "on").on, false, "the file's value wins over the default")
    vise.events.emit("universal_settings:vise_menu_page", {
        ok = true, cmd = "list_rows", offset = 0, count = 1, truncated = false,
        rows = { { id = "ext_filed/on", page = "ext_filed", label = "On", kind = "toggle", bindable = true, value = false } },
    })
    T.wait(100)
    T.equal(offers.vise_menu_ext_filed, nil)
    T.truthy(gone.vise_menu_ext_demo, "a page that vanished should leave the tab")
end)

T.test("known pause entry aliases reach the native bridge", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1,
        mod = { id = "aliased", name = "Aliased", pause_entries = { "Other Settings" }, owns_pause_entry = true },
        settings = { { id = "on", label = "On", type = "boolean", default = true } },
    })
    T.wait(100)
    T.equal(pages.aliased.pause_entries[1], "Other Settings")
    T.equal(pages.aliased.owns_pause_entry, true)
end)

T.test("currency formatting reaches native settings without changing numeric values", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1, mod = { id = "currency", name = "Currency" },
        settings = { { id = "price", label = "Price", type = "integer", min = 0, max = 1000000, default = 500000, format = "currency" } },
    })
    T.wait(100)
    T.equal(pages.currency.rows[1].format, "currency")
    T.equal(pages.currency.rows[1].value, 500000)
    T.equal(pages.currency.rows[1].step, 10000)
end)

T.test("fine slider steps reach the native bridge without duplicating registry settings", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1, mod = { id = "fine", name = "Fine" },
        settings = { { id = "amount", label = "Amount", type = "number", min = 0, max = 1, default = 0, step = 0.05, fine_step = 0.01 } },
    })
    T.wait(100)
    T.equal(#pages.fine.rows, 1)
    T.equal(pages.fine.rows[1].step, 0.05)
    T.equal(pages.fine.rows[1].fine_step, 0.01)
    T.equal(pages.fine.rows[1].coarse_step, 0.2)
    vise.events.emit("universal_settings:page_set", { protocol = 1, mod_id = "fine", setting_id = "amount", value = 0.01 })
    T.wait(100)
    T.equal(pages.fine.rows[1].value, 0.01)
    vise.events.emit("universal_settings:page_set", { protocol = 1, mod_id = "fine", setting_id = "amount", value = 0.015 })
    T.wait(100)
    T.equal(pages.fine.rows[1].value, 0.01, "an off-fine-grid value changed the setting")
    vise.events.emit("universal_settings:register", {
        protocol = 1, mod = { id = "bad_fine", name = "Bad Fine" },
        settings = { { id = "amount", label = "Amount", type = "integer", min = 0, max = 10, default = 0, step = 5, fine_step = 0.5 } },
    })
    T.wait(100)
    T.equal(pages.bad_fine, nil, "an invalid integer fine step was registered")
end)

T.test("categories become sections and visible_if hides switches", function()
    vise.events.emit("universal_settings:register", {
        protocol = 1,
        mod = { id = "grouped", name = "Grouped", category_tabs = true },
        settings = {
            { id = "master", label = "Master", type = "boolean", default = false, category = "Main" },
            { id = "extra", label = "Extra", type = "boolean", default = true, category = "More",
                visible_if = { setting = "master", equals = true } },
        },
    })
    T.wait(100)
    T.equal(offers.grouped.title, "Grouped")
    T.equal(pages.grouped.category_tabs, true)
    T.equal(#offers.grouped.rows, 1)
    vise.events.emit("vise-mod-settings:set", { id = "grouped", key = "master", on = true })
    T.wait(100)
    T.truthy(gone.grouped, "the single section must give way to one per category")
    T.equal(offers.grouped__us1.title, "Grouped: Main")
    T.equal(row("grouped__us2", "extra").on, true)
    vise.events.emit("vise-mod-settings:set", { id = "grouped__us2", key = "extra", on = false })
    T.wait(100)
    T.equal(row("grouped__us2", "extra").on, false)
    T.equal(changes[#changes].mod_id, "grouped")
end)

T.test("the settings page gets sliders and choices, and replaces the older tab", function()
    local choices = { "Low", "High" }
    vise.events.emit("universal_settings:register", {
        protocol = 1,
        mod = { id = "typed", name = "Typed" },
        settings = {
            { id = "on", label = "On", type = "boolean", default = true },
            { id = "size", label = "Size", type = "number", default = 1, min = 0, max = 2, step = 0.5 },
            { id = "level", label = "Level", type = "enum", default = "High", options = choices },
            { id = "free", label = "Free", type = "integer", default = 1 },
            { id = "name", label = "Name", type = "string", default = "x" },
        },
    })
    T.wait(100)
    T.equal(#pages.typed.rows, 3, "a number without a range and a text have no control")
    T.equal(pages.typed.rows[2].step, 0.5)
    T.equal(pages.typed.rows[3].value, 1, "choices count from 0")
    vise.events.emit("universal_settings:page_state", { protocol = 1, active = true })
    T.wait(100)
    T.truthy(gone.typed and gone.universal_settings, "the settings would be shown twice")
    vise.events.emit("universal_settings:page_set", { protocol = 1, mod_id = "typed", setting_id = "level", value = "Low" })
    T.wait(100)
    T.equal(pages.typed.rows[3].value, 0)
    T.equal(changes[#changes].value, "Low")
    T.equal(offers.typed, nil)
end)
