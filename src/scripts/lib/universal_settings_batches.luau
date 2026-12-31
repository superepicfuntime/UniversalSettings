--!strict

export type Pending = {
    total: number,
    mod: any,
    chunks: { [number]: { any } },
}

local Batches = {}

function Batches.collect(
    pending: { [string]: Pending },
    mod: any,
    settings: any,
    batch: any
): (boolean, string?, boolean, { any }?)
    if typeof(mod) ~= "table" or typeof(mod.id) ~= "string" then
        return false, "mod id is invalid", false, nil
    end
    if batch == nil then
        return true, nil, true, settings
    end
    if typeof(batch) ~= "table" or typeof(batch.index) ~= "number" or typeof(batch.total) ~= "number"
        or batch.index % 1 ~= 0 or batch.total % 1 ~= 0 or batch.index < 1
        or batch.total < 1 or batch.total > 1024 or batch.index > batch.total
    then
        return false, "invalid registration batch", false, nil
    end
    if typeof(settings) ~= "table" then
        return false, "registration batch settings must be an array", false, nil
    end
    local size = #settings
    for key in settings do
        if typeof(key) ~= "number" or key % 1 ~= 0 or key < 1 or key > size then
            return false, "registration batch settings must be an array", false, nil
        end
    end
    for index = 1, size do
        if settings[index] == nil then
            return false, "registration batch settings must not have holes", false, nil
        end
    end
    local current = pending[mod.id]
    if current == nil or current.total ~= batch.total or (batch.index == 1 and current.chunks[1] ~= nil) then
        current = { total = batch.total, mod = mod, chunks = {} }
        pending[mod.id] = current
    end
    current.chunks[batch.index] = settings
    for index = 1, current.total do
        if current.chunks[index] == nil then
            return true, nil, false, nil
        end
    end
    local combined = {}
    for index = 1, current.total do
        for _, setting in current.chunks[index] do
            table.insert(combined, setting)
        end
    end
    pending[mod.id] = nil
    return true, nil, true, combined
end

return Batches
