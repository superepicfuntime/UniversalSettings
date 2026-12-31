--!strict

export type Values = { [string]: { [string]: boolean | number | string } }
export type Storage = {
    get: (string) -> unknown,
    set: (string, unknown) -> boolean,
    remove: (string) -> boolean,
    keys: () -> { string },
}

local Storage = {}
local CHUNK = 128
local MAX_KEYS = 256

local function equal(a: any, b: any): boolean
    if typeof(a) ~= "table" or typeof(b) ~= "table" then return a == b end
    for key, value in a do if not equal(value, b[key]) then return false end end
    for key in b do if a[key] == nil then return false end end
    return true
end

function Storage.load(store: Storage): Values
    local values: Values = {}
    local legacy = store.get("values")
    if typeof(legacy) == "table" then
        for modId, entries in legacy :: any do
            if typeof(modId) == "string" and typeof(entries) == "table" then
                values[modId] = entries
            end
        end
    end
    for _, key in store.keys() do
        local modId, index = string.match(key, "^us:([^:]+):(%d+)$")
        if modId ~= nil and index ~= nil then
            local entries = store.get(key)
            if typeof(entries) == "table" then
                values[modId] = values[modId] or {}
                for settingId, value in entries :: any do
                    if typeof(settingId) == "string" then values[modId][settingId] = value end
                end
            end
        end
    end
    return values
end

function Storage.save(store: Storage, values: Values): boolean
    local wanted: { [string]: any } = {}
    for modId, entries in values do
        local ids = {}
        for id in entries do table.insert(ids, id) end
        table.sort(ids)
        for index, id in ids do
            local chunk = math.floor((index - 1) / CHUNK) + 1
            local key = "us:" .. modId .. ":" .. tostring(chunk)
            wanted[key] = wanted[key] or {}
            wanted[key][id] = entries[id]
        end
    end
    local existing = store.keys()
    local unrelated = 0
    for _, key in existing do
        if key ~= "values" and string.match(key, "^us:[^:]+:%d+$") == nil then unrelated += 1 end
    end
    local count = 0
    for _ in wanted do count += 1 end
    if count + unrelated > MAX_KEYS then return false end

    local changed: { [string]: any } = {}
    local removed: { [string]: any } = {}
    for key, value in wanted do
        if not equal(store.get(key), value) then
            changed[key] = store.get(key)
            if not store.set(key, value) then
                for previous, old in changed do
                    if old == nil then store.remove(previous) else store.set(previous, old) end
                end
                return false
            end
        end
    end
    for _, key in existing do
        if key == "values" or (string.match(key, "^us:[^:]+:%d+$") ~= nil and wanted[key] == nil) then
            local oldValue = store.get(key)
            if not store.remove(key) then
                for previous, old in changed do
                    if old == nil then store.remove(previous) else store.set(previous, old) end
                end
                for previous, old in removed do store.set(previous, old) end
                return false
            end
            removed[key] = oldValue
        end
    end
    return true
end

return Storage
