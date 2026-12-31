--!strict

local Registry = require("universal_settings_registry")

local Hubs = {}
Hubs.__index = Hubs

export type Bridge = typeof(setmetatable({} :: {
    registry: Registry.RegistryInstance,
    emit: (string, any) -> (),
    offer: (string) -> (),
    gone: (string) -> (),
    changed: (string, string, Registry.SettingValue?, string) -> (),
    declared: { [string]: any },
    owned: { [string]: boolean },
    files: { [string]: boolean },
    mcm: { [string]: boolean },
    modSettings: boolean,
    leonida: boolean,
}, Hubs))

local function id(value: unknown): boolean
    return typeof(value) == "string" and #value > 0 and #value <= 64 and string.match(value, "^[%w._-]+$") ~= nil
end

local function mapping(row: any): (any, boolean)
    if typeof(row) ~= "table" or not id(row.key) or typeof(row.label) ~= "string" or #row.label == 0 then return nil, false end
    local setting: any = { id = row.key, label = row.label, description = row.help, restart = row.restart }
    if row.kind == "switch" and typeof(row.default) == "boolean" then
        setting.type = "boolean"; setting.default = row.default
    elseif row.kind == "number" and typeof(row.low) == "number" and typeof(row.high) == "number"
        and typeof(row.default) == "number" and row.low < row.high then
        setting.type = "integer"; setting.min = row.low; setting.max = row.high; setting.step = 1; setting.default = row.default
    elseif row.kind == "list" and typeof(row.options) == "table" and typeof(row.default) == "number" then
        if #row.options < 1 or #row.options > 96 or row.default < 1 or row.default > #row.options or row.default % 1 ~= 0 then return nil, false end
        local seen = {}
        for _, option in row.options do
            if typeof(option) ~= "string" or #option == 0 or seen[option] ~= nil then return nil, false end
            seen[option] = true
        end
        setting.type = "enum"; setting.options = row.options; setting.default = row.options[row.default]
    else
        return nil, false
    end
    return setting, true
end

local function external(row: any, value: any): any
    if row.kind == "list" then return table.find(row.options, value) end
    return value
end

local function internal(row: any, value: any): any
    if row.kind == "list" then
        if typeof(value) ~= "number" or value % 1 ~= 0 then return nil end
        return row.options[value]
    end
    return value
end

function Hubs.new(registry: Registry.RegistryInstance, emit: (string, any) -> (), offer: (string) -> (),
    gone: (string) -> (), changed: (string, string, Registry.SettingValue?, string) -> ()): Bridge
    return setmetatable({ registry = registry, emit = emit, offer = offer, gone = gone, changed = changed,
        declared = {}, owned = {}, files = {}, mcm = {}, modSettings = false, leonida = false }, Hubs)
end

function Hubs.blocked(self: Bridge, modId: string): boolean
    return (self.modSettings and (self.declared[modId] ~= nil or self.files[modId] == true))
        or (self.leonida and self.mcm[modId] == true)
end

function Hubs.send(self: Bridge, modId: string)
    local mod = self.declared[modId]
    if self.modSettings or mod == nil or self.registry:mod(modId) == nil then return end
    local values = {}
    for _, row in mod.rows do
        local value = self.registry:get(modId, row.key)
        if value ~= nil then values[row.key] = external(row, value) end
    end
    self.emit("mod-settings:values", { mod = modId, values = values })
end

function Hubs.declare(self: Bridge, payload: any)
    if typeof(payload) ~= "table" or payload.version ~= 1 or not id(payload.id) or typeof(payload.name) ~= "string"
        or typeof(payload.rows) ~= "table" then return end
    local modId = payload.id
    local settings = {}
    local seen = {}
    for _, row in payload.rows do
        local setting, ok = mapping(row)
        if not ok or seen[setting.id] ~= nil then return end
        seen[setting.id] = true
        table.insert(settings, setting)
    end
    if #settings == 0 then return end
    self.declared[modId] = payload
    if self:blocked(modId) then
        if self.registry:mod(modId) ~= nil then self.gone(modId) end
        return
    end
    local existing = self.registry:mod(modId)
    if existing == nil or self.owned[modId] == true then
        local ok, err = self.registry:register({ id = modId, name = payload.name, live = "menu" }, settings)
        if not ok then
            vise.log("universal_settings: Mod Settings registration rejected: " .. tostring(err))
            return
        end
        self.owned[modId] = true
        if existing == nil then
            for _, row in payload.rows do
                if row.value ~= nil and (typeof(row.value) ~= "boolean" or row.kind == "switch") then
                    local value = internal(row, row.value)
                    local setting = mapping(row)
                    if value ~= nil and setting ~= nil and self.registry:get(modId, row.key) == setting.default then
                        self.registry:sync(modId, row.key, value)
                    end
                end
            end
        end
    end
    self.offer(modId)
    self:send(modId)
end

function Hubs.status(self: Bridge, payload: any)
    if typeof(payload) ~= "table" then return end
    local modSettings = if typeof(payload.mod_settings) == "boolean" then payload.mod_settings else self.modSettings
    local leonida = if typeof(payload.leonida_mcm) == "boolean" then payload.leonida_mcm else self.leonida
    local files = {}
    if typeof(payload.mod_settings_files) == "table" then
        for _, modId in payload.mod_settings_files do if id(modId) then files[modId] = true end end
    else
        files = self.files
    end
    local old = {}
    for _, mod in self.registry:list() do if self:blocked(mod.definition.id) then old[mod.definition.id] = true end end
    self.modSettings = modSettings; self.leonida = leonida; self.files = files
    for _, mod in self.registry:list() do
        local modId = mod.definition.id
        if self:blocked(modId) then
            if not old[modId] then self.gone(modId) end
        elseif old[modId] then
            self.offer(modId)
            self:send(modId)
        end
    end
    for modId, declaration in self.declared do
        if not self:blocked(modId) and self.registry:mod(modId) == nil then self:declare(declaration) end
    end
end

function Hubs.mcmRegister(self: Bridge, payload: any)
    if typeof(payload) ~= "table" or not id(payload.mod_id) then return end
    self.mcm[payload.mod_id] = true
    if self.leonida and self.registry:mod(payload.mod_id) ~= nil then self.gone(payload.mod_id) end
end

function Hubs.mcmRemove(self: Bridge, payload: any)
    if typeof(payload) ~= "table" or not id(payload.mod_id) then return end
    self.mcm[payload.mod_id] = nil
    if self.registry:mod(payload.mod_id) ~= nil and not self:blocked(payload.mod_id) then self.offer(payload.mod_id) end
end

function Hubs.external(self: Bridge, payload: any, source: string)
    if typeof(payload) ~= "table" or not id(payload.mod) then return end
    local mod = self.declared[payload.mod]
    if mod == nil or not id(payload.key) or self.registry:mod(payload.mod) == nil then return end
    for _, row in mod.rows do
        if row.key == payload.key then
            local value = internal(row, payload.value)
            if value == nil or self.registry:get(payload.mod, payload.key) == value then return end
            if self.modSettings then
                self.registry:sync(payload.mod, payload.key, value)
            else
                local ok = self.registry:set(payload.mod, payload.key, value)
                if ok then
                    self.changed(payload.mod, payload.key, value, source)
                    self.offer(payload.mod)
                end
            end
            return
        end
    end
end

function Hubs.values(self: Bridge, payload: any)
    if typeof(payload) ~= "table" or not id(payload.mod) or typeof(payload.values) ~= "table" then return end
    local mod = self.declared[payload.mod]
    if mod == nil or self.registry:mod(payload.mod) == nil then return end
    for _, row in mod.rows do
        local value = internal(row, payload.values[row.key])
        if value ~= nil and self.registry:get(payload.mod, row.key) ~= value then self.registry:sync(payload.mod, row.key, value) end
    end
end

function Hubs.change(self: Bridge, modId: string, key: string, value: any)
    local mod = self.declared[modId]
    if self.modSettings or mod == nil then return end
    for _, row in mod.rows do
        if row.key == key then
            local fitted = external(row, value)
            if fitted ~= nil then self.emit("mod-settings:changed", { mod = modId, key = key, value = fitted }) end
            return
        end
    end
end

function Hubs.remove(self: Bridge, payload: any)
    if typeof(payload) ~= "table" or not id(payload.mod) then return end
    local modId = payload.mod
    if self.declared[modId] == nil then return end
    self.declared[modId] = nil
    if self.owned[modId] then
        self.registry:unregister(modId)
        self.owned[modId] = nil
        self.gone(modId)
    end
end

return Hubs
