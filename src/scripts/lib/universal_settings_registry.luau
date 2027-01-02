--!strict

export type SettingValue = boolean | number | string
export type VisibilityRule = {
    setting: string,
    equals: SettingValue?,
    not_equals: SettingValue?,
}
export type SettingDefinition = {
    id: string,
    label: string,
    type: string,
    default: SettingValue,
    value: SettingValue?,
    description: string?,
    min: number?,
    max: number?,
    step: number?,
    ui_step: number?,
    fine_step: number?,
    coarse_step: number?,
    course_step: number?,
    format: string?,
    display_factor: number?,
    max_length: number?,
    options: { string }?,
    category: string?,
    category_id: string?,
    visible_if: VisibilityRule?,
    restart: boolean?,
    read_only: boolean?,
    menu_row: string?,
}
export type ModDefinition = {
    id: string,
    name: string,
    description: string?,
    menu_event: string?,
    sync: boolean?,
    menu_pages: { string }?,
    pause_entries: { string }?,
    owns_pause_entry: boolean?,
    live: string?,
    reload_event: string?,
    reload_scripts: boolean?,
    category_tabs: boolean?,
}
export type RegisteredMod = {
    definition: ModDefinition,
    settings: { SettingDefinition },
}
export type Persistence = {
    load: () -> unknown,
    save: (values: { [string]: { [string]: SettingValue } }) -> boolean,
}

type Values = { [string]: { [string]: SettingValue } }

local Registry = {}
Registry.__index = Registry

export type RegistryInstance = typeof(setmetatable({} :: {
    persistence: Persistence,
    mods: { [string]: RegisteredMod },
    values: Values,
}, Registry))

local ID_PATTERN = "^[%w][%w._-]*$"
local MAX_ID_LENGTH = 64
local MAX_SETTINGS_PER_MOD = 16383

local function validMenuEvent(value: unknown): boolean
    if value == nil then
        return true
    end
    if typeof(value) ~= "string" or #value < 1 or #value > 128
        or string.match(value, "^[%w][%w:._-]*$") == nil
    then
        return false
    end
    return string.sub(value, 1, 18) ~= "universal_settings" and string.sub(value, 1, 12) ~= "vise.ui_kit."
end

local function validId(value: unknown): boolean
    return typeof(value) == "string"
        and #value >= 1
        and #value <= MAX_ID_LENGTH
        and string.match(value, ID_PATTERN) ~= nil
end

local function validText(value: unknown, required: boolean): boolean
    if value == nil then
        return not required
    end
    return typeof(value) == "string" and #value > 0 and #value <= 256
end

local function finiteNumber(value: unknown): boolean
    return typeof(value) == "number" and value == value and math.abs(value) < math.huge
end

local function defaultStep(kind: string, min: number?, max: number?, preset: any): number
    if min == nil or max == nil or max <= min then return if kind == "integer" then 1 else 0.01 end
    local target = (max - min) / 100
    if kind == "integer" and typeof(preset) == "number" and math.abs(preset) > 0 then
        target = math.min(target, math.abs(preset) / 10)
    end

    target = math.max(if kind == "integer" then 1 else 0.001, target)
    local power = 10 ^ math.floor(math.log(target) / math.log(10))
    local scaled = target / power
    return (if scaled <= 1.5 then 1 elseif scaled <= 3.5 then 2 elseif scaled <= 7.5 then 5 else 10) * power
end

local function defaultCoarseStep(kind: string, min: number?, max: number?, step: number, requested: number?): number
    if min == nil or max == nil or max <= min or step <= 0 then return step end
    local span, minimum = max - min, (max - min) * 0.05
    if requested ~= nil and requested >= minimum and requested >= step then return requested end
    local target = if requested ~= nil and requested > 0 then math.max(requested, minimum)
        else math.max(minimum, math.min(step * 10, span * 0.2))
    local unit = if kind == "integer" then math.max(1, math.ceil(step)) else step
    local coarse = math.max(step, math.round(target / unit) * unit)
    if coarse < minimum - 0.000000001 then coarse = math.ceil(minimum / unit - 0.000000001) * unit end
    if kind == "integer" and step == 1 and (requested == nil or requested <= 0) and target > 10 then
        local power = 10 ^ math.floor(math.log(target) / math.log(10))
        coarse = math.max(coarse, math.ceil(target / power - 0.000000001) * power)
    end
    if (requested == nil or requested <= 0) and coarse == step and span >= step * 4 then
        coarse = math.min(span, step * 2)
    end
    return math.min(math.max(step, span), coarse)
end

local function arraySize(value: any): number?
    if typeof(value) ~= "table" then
        return nil
    end
    local size = #value
    for key in value do
        if typeof(key) ~= "number" or key % 1 ~= 0 or key < 1 or key > size then
            return nil
        end
    end
    for index = 1, size do
        if value[index] == nil then
            return nil
        end
    end
    return size
end

local function sameValue(a: unknown, b: unknown): boolean
    return typeof(a) == typeof(b) and a == b
end

local function cloneValues(values: Values): Values
    local result: Values = {}
    for modId, modValues in values do
        local copied: { [string]: SettingValue } = {}
        for settingId, value in modValues do
            copied[settingId] = value
        end
        result[modId] = copied
    end
    return result
end

local function valueInOptions(value: unknown, options: { string }?): boolean
    if typeof(value) ~= "string" or options == nil then
        return false
    end
    for _, option in options do
        if option == value then
            return true
        end
    end
    return false
end

local function validateValue(setting: SettingDefinition, value: unknown): (boolean, string?)
    if setting.type == "boolean" then
        if typeof(value) ~= "boolean" then
            return false, "expected a boolean"
        end
    elseif setting.type == "integer" or setting.type == "number" then
        if not finiteNumber(value) then
            return false, "expected a finite number"
        end
        local numberValue = value :: number
        if setting.type == "integer" and numberValue % 1 ~= 0 then
            return false, "expected an integer"
        end
        if setting.min ~= nil and numberValue < setting.min then
            return false, "value is below the minimum"
        end
        if setting.max ~= nil and numberValue > setting.max then
            return false, "value is above the maximum"
        end
        local step = if setting.step ~= nil then setting.fine_step or setting.step else nil
        if step ~= nil then
            local steps = (numberValue - (setting.min or 0)) / step
            if math.abs(steps - math.round(steps)) > 0.000001 then
                return false, "value does not align with the configured step"
            end
        end
    elseif setting.type == "string" then
        if typeof(value) ~= "string" then
            return false, "expected a string"
        end
        if setting.max_length ~= nil and #(value :: string) > setting.max_length then
            return false, "string exceeds the maximum length"
        end
    elseif setting.type == "enum" then
        if not valueInOptions(value, setting.options) then
            return false, "value is not one of the configured options"
        end
    else
        return false, "unsupported setting type"
    end
    return true, nil
end

local function validateSetting(raw: any): (boolean, string?)
    if typeof(raw) ~= "table" then
        return false, "setting must be a table"
    end
    if not validId(raw.id) then
        return false, "setting id is invalid"
    end
    if not validText(raw.label, true) then
        return false, "setting label is invalid"
    end
    if not validText(raw.description, false) then
        return false, "setting description is invalid"
    end
    if not validText(raw.category, false) then
        return false, "setting category is invalid"
    end
    if not validText(raw.category_id, false) then
        return false, "setting category_id is invalid"
    end
    if raw.restart ~= nil and typeof(raw.restart) ~= "boolean" then
        return false, "setting restart must be a boolean"
    end
    if raw.read_only ~= nil and typeof(raw.read_only) ~= "boolean" then
        return false, "setting read_only must be a boolean"
    end
    if raw.menu_row ~= nil and (not validText(raw.menu_row, true) or #raw.menu_row > 128) then
        return false, "setting menu_row must be a string of at most 128 bytes"
    end
    if raw.visible_if ~= nil then
        if typeof(raw.visible_if) ~= "table" or not validId(raw.visible_if.setting) then
            return false, "visibility rule requires a setting id"
        end
        local rule = raw.visible_if
        if (rule.equals == nil) == (rule.not_equals == nil) then
            return false, "visibility rule requires exactly one of equals or not_equals"
        end
        local expected = if rule.equals ~= nil then rule.equals else rule.not_equals
        if typeof(expected) ~= "boolean" and not finiteNumber(expected) and typeof(expected) ~= "string" then
            return false, "visibility comparison must be a boolean, finite number, or string"
        end
    end
    if raw.type ~= "boolean"
        and raw.type ~= "integer"
        and raw.type ~= "number"
        and raw.type ~= "string"
        and raw.type ~= "enum"
    then
        return false, "setting type is unsupported"
    end

    if raw.type == "integer" or raw.type == "number" then
        if raw.format ~= nil and raw.format ~= "currency" and raw.format ~= "dollars" then
            return false, "setting format is unsupported"
        end
        if raw.display_factor ~= nil and (not finiteNumber(raw.display_factor) or raw.display_factor <= 0) then
            return false, "display_factor must be a positive finite number"
        end
        if raw.min ~= nil and not finiteNumber(raw.min) then
            return false, "minimum must be a finite number"
        end
        if raw.max ~= nil and not finiteNumber(raw.max) then
            return false, "maximum must be a finite number"
        end
        if raw.min ~= nil and raw.max ~= nil and raw.min > raw.max then
            return false, "minimum exceeds maximum"
        end
        if raw.step ~= nil and (not finiteNumber(raw.step) or raw.step <= 0) then
            return false, "step must be a positive finite number"
        end
        if raw.ui_step ~= nil and (not finiteNumber(raw.ui_step) or raw.ui_step <= 0) then
            return false, "ui_step must be a positive finite number"
        end
        if raw.fine_step ~= nil then
            local coarse = raw.step or raw.ui_step or defaultStep(raw.type, raw.min, raw.max, raw.default)
            if not finiteNumber(raw.fine_step) or raw.fine_step <= 0 or raw.fine_step >= coarse or raw.format == "currency"
                or (raw.type == "integer" and raw.fine_step % 1 ~= 0) then
                return false, "fine_step must be a positive step smaller than the coarse step, and whole for integers"
            end
        end
        if raw.coarse_step ~= nil and raw.course_step ~= nil and raw.coarse_step ~= raw.course_step then
            return false, "coarse_step and course_step must agree"
        end
        local coarse = raw.coarse_step or raw.course_step
        if coarse ~= nil then
            local step = raw.step or raw.ui_step or defaultStep(raw.type, raw.min, raw.max, raw.default)
            if not finiteNumber(coarse) or coarse <= 0 or coarse < step or (raw.type == "integer" and coarse % 1 ~= 0) then
                return false, "coarse_step must be a positive step at least as large as the regular step, and whole for integers"
            end
        end
    elseif raw.fine_step ~= nil then
        return false, "fine_step is only supported for numeric settings"
    elseif raw.coarse_step ~= nil or raw.course_step ~= nil then
        return false, "coarse_step is only supported for numeric settings"
    elseif raw.type == "string" and raw.max_length ~= nil then
        if not finiteNumber(raw.max_length)
            or raw.max_length % 1 ~= 0
            or raw.max_length < 1
            or raw.max_length > 1024
        then
            return false, "max_length must be an integer from 1 through 1024"
        end
    elseif raw.type == "enum" then
        if arraySize(raw.options) == nil or arraySize(raw.options) == 0 then
            return false, "enum options must be a non-empty array"
        end
        local seen: { [string]: boolean } = {}
        for _, option in raw.options do
            if typeof(option) ~= "string" or #option == 0 or seen[option] then
                return false, "enum options must be unique non-empty strings"
            end
            seen[option] = true
        end
    end

    return validateValue(raw :: SettingDefinition, raw.default)
end

local function validateVisibility(settings: { SettingDefinition }): (boolean, string?)
    local definitions: { [string]: SettingDefinition } = {}
    for _, setting in settings do
        definitions[setting.id] = setting
    end

    for _, setting in settings do
        if setting.visible_if ~= nil then
            local dependency = definitions[setting.visible_if.setting]
            if dependency == nil then
                return false, string.format("%s depends on an unknown setting: %s", setting.id, setting.visible_if.setting)
            end
            local expected = if setting.visible_if.equals ~= nil then setting.visible_if.equals else setting.visible_if.not_equals
            local ok = validateValue(dependency, expected)
            if not ok then
                return false, string.format("%s has an invalid visibility comparison for %s", setting.id, dependency.id)
            end
        end
    end

    local visited: { [string]: boolean } = {}
    local visiting: { [string]: boolean } = {}
    local function visit(setting: SettingDefinition): boolean
        if visiting[setting.id] then
            return false
        end
        if visited[setting.id] then
            return true
        end
        visiting[setting.id] = true
        if setting.visible_if ~= nil and not visit(definitions[setting.visible_if.setting]) then
            return false
        end
        visiting[setting.id] = nil
        visited[setting.id] = true
        return true
    end
    for _, setting in settings do
        if not visit(setting) then
            return false, "setting visibility dependencies contain a cycle"
        end
    end
    return true, nil
end

function Registry.new(persistence: Persistence): RegistryInstance
    local self = setmetatable({
        persistence = persistence,
        mods = {} :: { [string]: RegisteredMod },
        values = {} :: Values,
    }, Registry)

    local stored = persistence.load()
    if typeof(stored) == "table" then
        local storedValues = stored :: any
        for rawModId, rawValues in storedValues do
            if validId(rawModId) and typeof(rawValues) == "table" then
                local modValues: { [string]: SettingValue } = {}
                for rawSettingId, value in rawValues do
                    if validId(rawSettingId)
                        and (typeof(value) == "boolean" or finiteNumber(value) or typeof(value) == "string")
                    then
                        modValues[rawSettingId] = value
                    end
                end
                self.values[rawModId] = modValues
            end
        end
    end

    return self
end

function Registry.register(self: RegistryInstance, rawMod: any, rawSettings: any): (boolean, string?)
    if typeof(rawMod) ~= "table" then
        return false, "mod must be a table"
    end
    if not validId(rawMod.id) then
        return false, "mod id is invalid"
    end
    if not validText(rawMod.name, true) then
        return false, "mod name is invalid"
    end
    if not validText(rawMod.description, false) then
        return false, "mod description is invalid"
    end
    if not validMenuEvent(rawMod.menu_event) then
        return false, "mod menu_event is invalid or reserved"
    end
    if rawMod.sync ~= nil and typeof(rawMod.sync) ~= "boolean" then
        return false, "mod sync must be a boolean"
    end
    if rawMod.live ~= nil and rawMod.live ~= "watch" and rawMod.live ~= "menu" and rawMod.live ~= "reload" and rawMod.live ~= "unknown" then
        return false, "mod live must be watch, menu, reload, or unknown"
    end
    if not validMenuEvent(rawMod.reload_event) then
        return false, "mod reload_event is invalid or reserved"
    end
    if rawMod.reload_scripts ~= nil and typeof(rawMod.reload_scripts) ~= "boolean" then
        return false, "mod reload_scripts must be a boolean"
    end
    if rawMod.category_tabs ~= nil and typeof(rawMod.category_tabs) ~= "boolean" then
        return false, "mod category_tabs must be a boolean"
    end
    if rawMod.menu_pages ~= nil then
        if arraySize(rawMod.menu_pages) == nil then
            return false, "mod menu_pages must be an array"
        end
        for _, page in rawMod.menu_pages do
            if not validText(page, true) then return false, "mod menu_pages must contain page ids" end
        end
    end
    if rawMod.pause_entries ~= nil then
        local count = arraySize(rawMod.pause_entries)
        if count == nil or count > 8 then
            return false, "mod pause_entries must be an array of at most 8 labels"
        end
        if rawMod.owns_pause_entry ~= nil and typeof(rawMod.owns_pause_entry) ~= "boolean" then
            return false, "mod owns_pause_entry must be a boolean"
        end
        for _, label in rawMod.pause_entries do
            if not validText(label, true) or #label > 255 or string.find(label, "[%c]") ~= nil then
                return false, "mod pause_entries must contain valid pause labels"
            end
        end
    end
    local size = arraySize(rawSettings)
    if size == nil or size > MAX_SETTINGS_PER_MOD then
        return false, "settings must be an array with at most 16383 entries"
    end

    local settingsList = rawSettings :: { any }
    local seen: { [string]: boolean } = {}
    local settings: { SettingDefinition } = {}
    local currentValues = self.values[rawMod.id] or {}
    local nextModValues: { [string]: SettingValue } = {}

    for index, rawSetting in settingsList do
        local ok, err = validateSetting(rawSetting)
        if not ok then
            return false, string.format("setting %d: %s", index, err or "invalid definition")
        end
        local setting = rawSetting :: SettingDefinition
        if seen[setting.id] then
            return false, "setting ids must be unique"
        end
        seen[setting.id] = true
        table.insert(settings, setting)

        local saved = currentValues[setting.id]
        local savedOk = validateValue(setting, saved)
        -- A sync mod owns its values (its own config file); what we stored earlier may be stale.
        if rawMod.sync == true then
            saved = setting.value
            savedOk = saved ~= nil and validateValue(setting, saved)
        end
        nextModValues[setting.id] = if savedOk then saved :: SettingValue else setting.default
    end

    local visibilityOk, visibilityError = validateVisibility(settings)
    if not visibilityOk then
        return false, visibilityError
    end

    local nextValues = cloneValues(self.values)
    nextValues[rawMod.id] = nextModValues
    if not self.persistence.save(nextValues) and rawMod.sync ~= true then
        return false, "failed to persist registered settings"
    end

    self.values = nextValues
    self.mods[rawMod.id] = {
        definition = rawMod :: ModDefinition,
        settings = settings,
    }
    return true, nil
end

function Registry.unregister(self: RegistryInstance, modId: unknown): (boolean, string?)
    if not validId(modId) then
        return false, "mod id is invalid"
    end
    if self.mods[modId :: string] == nil then
        return false, "mod is not registered"
    end
    self.mods[modId :: string] = nil
    return true, nil
end

local function write(self: RegistryInstance, modId: unknown, settingId: unknown, value: unknown,
    sync: boolean): (boolean, string?, SettingValue?)
    if not validId(modId) or not validId(settingId) then
        return false, "mod or setting id is invalid", nil
    end
    local registered = self.mods[modId :: string]
    if registered == nil then
        return false, "mod is not registered", nil
    end

    local definition: SettingDefinition? = nil
    for _, setting in registered.settings do
        if setting.id == settingId then
            definition = setting
            break
        end
    end
    if definition == nil then
        return false, "setting is not registered", nil
    end
    if definition.read_only == true and not sync then
        return false, "setting is read-only; change it in its own VISE menu", nil
    end

    local ok, err = validateValue(definition, value)
    if not ok then
        return false, err, nil
    end
    local typedValue = value :: SettingValue
    local current = self.values[modId :: string][settingId :: string]
    if current == typedValue then
        return true, nil, typedValue
    end

    local nextValues = cloneValues(self.values)
    nextValues[modId :: string][settingId :: string] = typedValue
    if not self.persistence.save(nextValues) then
        return false, "failed to persist setting value", nil
    end
    self.values = nextValues
    return true, nil, typedValue
end

function Registry.set(self: RegistryInstance, modId: unknown, settingId: unknown, value: unknown)
    : (boolean, string?, SettingValue?)
    return write(self, modId, settingId, value, false)
end

function Registry.sync(self: RegistryInstance, modId: unknown, settingId: unknown, value: unknown)
    : (boolean, string?, SettingValue?)
    return write(self, modId, settingId, value, true)
end

function Registry.get(self: RegistryInstance, modId: string, settingId: string): SettingValue?
    local modValues = self.values[modId]
    return if modValues == nil then nil else modValues[settingId]
end

function Registry.mod(self: RegistryInstance, modId: string): RegisteredMod?
    return self.mods[modId]
end

local function visibility(self: RegistryInstance, registered: RegisteredMod): (string) -> boolean
    local definitions: { [string]: SettingDefinition } = {}
    local resolved: { [string]: boolean } = {}
    local initialized = false
    local function visible(id: string): boolean
        if resolved[id] ~= nil then return resolved[id] end
        if not initialized then
            for _, setting in registered.settings do definitions[setting.id] = setting end
            initialized = true
        end
        local setting = definitions[id]
        if setting == nil then
            return false
        end
        local rule = setting.visible_if
        if rule == nil then
            resolved[id] = true
            return true
        end
        if not visible(rule.setting) then
            resolved[id] = false
            return false
        end
        local current = self:get(registered.definition.id, rule.setting)
        if rule.equals ~= nil then
            resolved[id] = sameValue(current, rule.equals)
        else
            resolved[id] = not sameValue(current, rule.not_equals)
        end
        return resolved[id]
    end
    return visible
end

function Registry.nativeRows(self: RegistryInstance, modId: string, category: string?)
    : { { key: string, label: string, on: boolean } }
    local mod = self.mods[modId]
    local rows = {}
    if mod == nil then return rows end
    local everyRestart = Registry.restartOnly(self, modId)
    local visible = visibility(self, mod)
    for _, setting in mod.settings do
        if setting.type == "boolean" and setting.read_only ~= true and (category == nil or (setting.category or "Settings") == category)
            and (setting.visible_if == nil or visible(setting.id))
        then
            local label = setting.label
            if setting.restart == true and not everyRestart then label ..= " (restart)" end
            table.insert(rows, { key = setting.id, label = label, on = self:get(modId, setting.id) == true })
        end
    end
    return rows
end

function Registry.restartOnly(self: RegistryInstance, modId: string): boolean
    local mod = self.mods[modId]
    if mod == nil or #mod.settings == 0 then return false end
    for _, setting in mod.settings do
        if setting.restart ~= true then return false end
    end
    return true
end

function Registry.nativeOffers(self: RegistryInstance, modId: string): { { id: string, title: string, rows: { any } } }
    local mod = self.mods[modId]
    if mod == nil then return {} end
    -- One native section per category that has switches; the provider has no headings inside a section.
    local groups = {}
    for _, category in self:categories(modId) do
        local rows = self:nativeRows(modId, category.name)
        if #rows > 0 then table.insert(groups, { name = category.name, rows = rows }) end
    end
    local suffix = if self:restartOnly(modId) then " (restart to apply)" else ""
    local offers = {}
    for _, group in groups do
        local title = mod.definition.name .. (if #groups > 1 then ": " .. group.name else "") .. suffix
        local total = math.ceil(#group.rows / 64)
        for index = 1, total do
            table.insert(offers, {
                id = modId .. "__us" .. tostring(#offers + 1),
                title = if total == 1 then title else title .. " (" .. tostring(index) .. ")",
                rows = table.move(group.rows, (index - 1) * 64 + 1, math.min(index * 64, #group.rows), 1, {}),
            })
        end
    end
    if #offers == 1 then offers[1].id = modId end
    return offers
end
-- Everything a full settings page can show: switches, sliders and choices.
function Registry.pageRows(self: RegistryInstance, modId: string): { any }
    local mod = self.mods[modId]
    local rows = {}
    if mod == nil then return rows end
    local everyRestart = Registry.restartOnly(self, modId)
    local visible = visibility(self, mod)
    for _, setting in mod.settings do
        local value: any = self:get(modId, setting.id)
        local default: any = setting.default
        local supported = setting.type == "boolean"
        local step = setting.step or setting.ui_step
        if setting.type == "integer" or setting.type == "number" then
            supported = setting.min ~= nil and setting.max ~= nil and setting.min < setting.max
            if step == nil then step = defaultStep(setting.type, setting.min, setting.max, setting.default) end
        elseif setting.type == "enum" and setting.options ~= nil and #setting.options <= 128 then
            supported = true
            value, default = table.find(setting.options, value), table.find(setting.options, default)
            value, default = (value or 1) - 1, (default or 1) - 1
        end
        if supported and setting.read_only ~= true and (setting.visible_if == nil or visible(setting.id)) then
            local help = setting.description or ""
            if setting.restart == true and not everyRestart then
                help ..= (if help == "" then "" else "~n~") .. "Restart the game to apply."
            end
            table.insert(rows, { id = setting.id, label = setting.label, type = setting.type, value = value, default = default,
                min = setting.min, max = setting.max, step = step, fine_step = setting.fine_step,
                coarse_step = if step ~= nil and setting.format ~= "currency" then
                    defaultCoarseStep(setting.type, setting.min, setting.max, step, setting.coarse_step or setting.course_step) else nil,
                options = setting.options, help = help, format = setting.format, display_factor = setting.display_factor,
                category = setting.category or "Settings", category_id = setting.category_id or setting.category,
                menu_row = setting.menu_row })
        end
    end
    if mod.definition.menu_event ~= nil then
        local last = rows[#rows]
        table.insert(rows, { id = "@menu_event", label = "Open Mod Menu", type = "action",
            help = "Opens this mod's own menu.", category = if last ~= nil then last.category else "Settings",
            category_id = if last ~= nil then last.category_id else nil })
    end
    return rows
end

function Registry.visible(self: RegistryInstance, modId: string, settingId: string): boolean
    local registered = self.mods[modId]
    return if registered ~= nil then visibility(self, registered)(settingId) else false
end

function Registry.reset(self: RegistryInstance, modId: unknown, category: unknown): (boolean, string?, { string }?)
    if not validId(modId) then
        return false, "mod id is invalid", nil
    end
    if category ~= nil and not validText(category, true) then
        return false, "category is invalid", nil
    end
    local registered = self.mods[modId :: string]
    if registered == nil then
        return false, "mod is not registered", nil
    end

    local nextValues = cloneValues(self.values)
    local changed: { string } = {}
    local matched = false
    for _, setting in registered.settings do
        if category == nil or (setting.category or "Settings") == category then
            if setting.read_only ~= true then
                matched = true
                if nextValues[modId :: string][setting.id] ~= setting.default then
                    nextValues[modId :: string][setting.id] = setting.default
                    table.insert(changed, setting.id)
                end
            end
        end
    end
    if not matched then
        return false, "category has no writable settings", nil
    end
    if #changed > 0 and not self.persistence.save(nextValues) then
        return false, "failed to persist restored defaults", nil
    end
    if #changed > 0 then
        self.values = nextValues
    end
    return true, nil, changed
end

function Registry.export(self: RegistryInstance): { schema: string, mods: Values }
    local mods: Values = {}
    for _, registered in self:list() do
        local modId = registered.definition.id
        mods[modId] = {}
        for _, setting in registered.settings do
            mods[modId][setting.id] = self:get(modId, setting.id)
        end
    end
    return { schema = "universal_settings.values.v1", mods = mods }
end

function Registry.import(self: RegistryInstance, raw: unknown): (boolean, string?, { [string]: { string } }?)
    if typeof(raw) ~= "table" then
        return false, "import must be a table", nil
    end
    local payload = raw :: any
    if payload.schema ~= "universal_settings.values.v1" then
        return false, "unsupported import schema", nil
    end
    if typeof(payload.mods) ~= "table" then
        return false, "import mods must be a table", nil
    end
    local nextValues = cloneValues(self.values)
    local changed: { [string]: { string } } = {}
    for modId, rawValues in payload.mods do
        if not validId(modId) then
            return false, "import contains an invalid mod id", nil
        end
        local registered = self.mods[modId]
        if registered == nil then
            return false, string.format("unknown mod: %s", modId), nil
        end
        if typeof(rawValues) ~= "table" then
            return false, string.format("mod values must be a table: %s", modId), nil
        end
        local definitions: { [string]: SettingDefinition } = {}
        for _, setting in registered.settings do
            definitions[setting.id] = setting
        end
        for settingId, value in rawValues do
            if not validId(settingId) then
                return false, string.format("invalid setting id in %s", modId), nil
            end
            local setting = definitions[settingId]
            if setting == nil then
                return false, string.format("unknown setting: %s.%s", modId, settingId), nil
            end
            if setting.read_only == true then
                return false, string.format("setting is read-only: %s.%s", modId, settingId), nil
            end
            local ok, err = validateValue(setting, value)
            if not ok then
                return false, string.format("%s.%s: %s", modId, settingId, err or "invalid value"), nil
            end
            if nextValues[modId][settingId] ~= value then
                nextValues[modId][settingId] = value
                if changed[modId] == nil then
                    changed[modId] = {}
                end
                table.insert(changed[modId], settingId)
            end
        end
    end
    local anyChanged = next(changed) ~= nil
    if anyChanged and not self.persistence.save(nextValues) then
        return false, "failed to persist imported values", nil
    end
    if anyChanged then
        self.values = nextValues
    end
    return true, nil, changed
end

function Registry.categories(self: RegistryInstance, modId: string): { { name: string, settings: { SettingDefinition } } }
    local registered = self.mods[modId]
    if registered == nil then
        return {}
    end
    local categories: { { name: string, settings: { SettingDefinition } } } = {}
    local byName: { [string]: { name: string, settings: { SettingDefinition } } } = {}
    for _, setting in registered.settings do
        local name = setting.category or "Settings"
        if byName[name] == nil then
            local category = { name = name, settings = {} }
            byName[name] = category
            table.insert(categories, category)
        end
        table.insert(byName[name].settings, setting)
    end
    return categories
end

function Registry.list(self: RegistryInstance): { RegisteredMod }
    local result: { RegisteredMod } = {}
    for _, registered in self.mods do
        table.insert(result, registered)
    end
    table.sort(result, function(a, b)
        return string.lower(a.definition.name) < string.lower(b.definition.name)
    end)
    return result
end

function Registry.tabNames(self: RegistryInstance): { [string]: string }
    local names: { [string]: string } = {}
    local used: { [string]: number } = {}
    local reserved: { [string]: boolean } = {}
    local assigned: { [string]: boolean } = {}
    local mods = self:list()
    for _, registered in mods do
        local name = registered.definition.name
        used[name] = (used[name] or 0) + 1
        reserved[name] = true
    end
    for _, registered in mods do
        local name = registered.definition.name
        if used[name] > 1 or name == "Other VISE Mods" or name == "VISE Menu" then
            name = name .. " (" .. registered.definition.id .. ")"
            while reserved[name] or assigned[name] do
                name = name .. " (" .. registered.definition.id .. ")"
            end
        end
        names[registered.definition.id] = name
        assigned[name] = true
    end
    return names
end

return Registry
