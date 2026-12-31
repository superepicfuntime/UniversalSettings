--!strict

export type Row = {
    id: string,
    page: string,
    label: string,
    kind: string,
    bindable: boolean,
    value: any,
    choice_label: string?,
    choice_index: number?,
}

local ViseMenu = {}

local function slug(value: string): string
    local result = string.gsub(value, "[^%w._-]", "_")
    if #result <= 48 then return result end
    local hash = 0
    for index = 1, #result do hash = (hash * 31 + string.byte(result, index)) % 4294967296 end
    return string.sub(result, 1, 39) .. "_" .. string.format("%08x", hash)
end

function ViseMenu.modId(page: string): string
    return "vise_menu_" .. slug(page)
end

function ViseMenu.name(page: string): string
    if page == "extensions" then
        return "VISE Extensions"
    end
    local text = if string.sub(page, 1, 4) == "ext_" then string.sub(page, 5) else page
    text = string.gsub(text, "[_-]", " ")
    text = string.gsub(text, "%a[%w]*", function(word: string)
        return string.upper(string.sub(word, 1, 1)) .. string.sub(word, 2)
    end)
    return text
end

function ViseMenu.setting(row: Row): any
    local id = string.match(row.id, "/(.+)$") or row.id
    local key = slug(id)
    if key ~= id then
        local hash = 0
        for index = 1, #id do hash = (hash * 31 + string.byte(id, index)) % 4294967296 end
        key = string.sub(key, 1, 39) .. "_" .. string.format("%08x", hash)
    end
    id = key
    if row.kind == "toggle" and typeof(row.value) == "boolean" then
        return { id = id, label = row.label, type = "boolean", default = row.value, category = "VISE Menu", menu_row = row.id }
    end
    local value = if row.kind == "choice" then (row.choice_label or tostring(row.choice_index))
        else tostring(row.value)
    if value == nil or value == "nil" then
        return nil
    end
    return { id = id, label = row.label, type = "string", default = value, category = "VISE Menu",
        read_only = true, description = "Read-only discovery: change this in VISE Menu." }
end

function ViseMenu.rows(payload: any): { Row }
    local rows = {}
    if typeof(payload) ~= "table" or typeof(payload.rows) ~= "table" then
        return rows
    end
    for _, row in payload.rows do
        if typeof(row) == "table" and typeof(row.id) == "string" and typeof(row.page) == "string"
            and typeof(row.label) == "string" and typeof(row.kind) == "string" and row.bindable == true
            and (row.page == "extensions" or string.sub(row.page, 1, 4) == "ext_")
            and (row.kind == "toggle" or row.kind == "int_slider" or row.kind == "float_slider" or row.kind == "choice")
        then
            table.insert(rows, row)
        end
    end
    return rows
end

function ViseMenu.same(existing: any, settings: { any }): boolean
    if existing == nil or #existing.settings ~= #settings then
        return false
    end
    for index, setting in settings do
        local old = existing.settings[index]
        if old.id ~= setting.id or old.label ~= setting.label or old.type ~= setting.type
            or old.read_only ~= setting.read_only or old.menu_row ~= setting.menu_row then
            return false
        end
    end
    return true
end

return ViseMenu
