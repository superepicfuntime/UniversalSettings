--!strict

local Native = {}
Native.__index = Native

export type NativeBridge = typeof(setmetatable({} :: {
    registry: any,
    emit: (string, any) -> (),
    owners: { [string]: string },
    offers: { [string]: { string } },
}, Native))

function Native.new(registry: any, emit: (string, any) -> ()): NativeBridge
    return setmetatable({ registry = registry, emit = emit, owners = {}, offers = {} }, Native)
end

function Native.offer(self: NativeBridge, modId: string)
    local mod = self.registry:mod(modId)
    if mod == nil then return end
    local offers = self.registry:nativeOffers(modId)
    local previous = self.offers[modId] or {}
    local current: { [string]: boolean } = {}
    for _, entry in offers do
        current[entry.id] = true
        self.owners[entry.id] = modId
        self.emit("vise-mod-settings:offer", entry)
    end
    for _, id in previous do
        if current[id] == nil then
            self.emit("vise-mod-settings:gone", { id = id })
            self.owners[id] = nil
        end
    end
    if #offers == 0 and #previous == 0 then self.emit("vise-mod-settings:gone", { id = modId }) end
    self.offers[modId] = {}
    for _, entry in offers do table.insert(self.offers[modId], entry.id) end
end

function Native.owner(self: NativeBridge, id: string): string
    return self.owners[id] or id
end

function Native.gone(self: NativeBridge, modId: string)
    local ids = self.offers[modId] or {}
    if #ids == 0 then
        self.emit("vise-mod-settings:gone", { id = modId })
    else
        for _, id in ids do
            self.emit("vise-mod-settings:gone", { id = id })
            self.owners[id] = nil
        end
    end
    self.offers[modId] = nil
end

return Native
