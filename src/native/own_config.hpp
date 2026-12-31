#pragma once

#include "ini_adapter.hpp"

namespace universal::config {

struct Values { bool discovery = true, controller = true; double max_dollars = 2000000; };

inline constexpr const char* example_marker = "; Example custom adapter:";
inline constexpr const char* example =
    "; Example custom adapter:\n"
    "; [mod]\n"
    "; id=my_mod\n"
    "; name=My Mod\n"
    "; file={dir}/MyMod.ini\n"
    "; requires={dir}/MyMod.asi\n"
    ";\n"
    "; [switch]\n"
    "; section=General\n"
    "; key=Enabled\n"
    "; label=Enabled\n"
    "; type=toggle\n"
    "; default=1\n"
    ";\n"
    "; [switch]\n"
    "; section=General\n"
    "; key=Count\n"
    "; label=Count\n"
    "; type=integer\n"
    "; min=0\n"
    "; max=100\n"
    "; step=1\n"
    "; default=10\n"
    ";\n"
    "; [switch]\n"
    "; section=General\n"
    "; key=Speed\n"
    "; label=Speed\n"
    "; type=number\n"
    "; min=0.5\n"
    "; max=2\n"
    "; step=0.05\n"
    "; default=1.00\n"
    ";\n"
    "; [switch]\n"
    "; section=General\n"
    "; key=Mode\n"
    "; label=Mode\n"
    "; type=list\n"
    "; option=off|Off\n"
    "; option=normal|Normal\n"
    "; option=fast|Fast\n"
    "; default=normal\n";

inline bool has(const std::string& text, const char* key) {
    ini::Switch item; item.section = "settings"; item.key = key;
    return ini::find(ini::lines(text), item) != nullptr;
}

inline bool parse(const std::string& text, Values& values) {
    const auto all = ini::lines(text);
    bool valid = true;
    const auto read = [&](const char* key, bool& out) {
        ini::Switch item; item.section = "settings"; item.key = key;
        if (const auto* line = ini::find(all, item)) {
            const auto value = ini::word(line->value);
            if (value) out = *value;
            else if (line->value == "1") out = true;
            else if (line->value == "0") out = false;
            else valid = false;
            return true;
        }
        return false;
    };
    read("discover_vise_menu", values.discovery);
    if (!read("controller_coarse", values.controller)) read("controller_fine", values.controller);
    ini::Switch maximum; maximum.section = "settings"; maximum.key = "max_dollars";
    if (const auto* line = ini::find(all, maximum)) {
        const auto max = ini::parse_number(line->value);
        if (max && *max > 0 && *max <= 1000000000) values.max_dollars = *max;
        else valid = false;
    }
    return valid;
}

inline bool save(const ini::fs::path& path, const char* key, bool value) {
    ini::Switch item;
    item.section = "settings"; item.key = key; item.kind = ini::Kind::toggle; item.preset = "true";
    item.on = "true"; item.off = "false";
    return ini::write(path, item, value ? "true" : "false", true);
}

inline bool ensure_example(const ini::fs::path& path) {
    std::string text;
    if (!ini::read(path, text)) return false;
    if (text.find(example_marker) != std::string::npos) return true;
    const auto eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const auto lines = [&](const char* raw) {
        std::string out;
        for (const char* at = raw; *at; ++at) {
            if (*at == '\n' && eol[0] == '\r') out += '\r';
            out += *at;
        }
        return out;
    };
    if (!text.empty() && text.back() != '\n') text += eol;
    text += eol;
    text += lines(example);
    auto temp = path; temp += L".universal-settings.tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) { file.close(); DeleteFileW(temp.c_str()); return false; }
    }
    if (ini::replace_file(temp, path)) return true;
    DeleteFileW(temp.c_str());
    return false;
}

inline bool load(const ini::fs::path& path, Values& values, const ini::fs::path& legacy = {}) {
    values = {};
    std::string text;
    const bool exists = ini::file_exists(path);
    bool valid = true;
    if (exists) {
        if (!ini::read(path, text)) return false;
        valid = parse(text, values);
    }
    if (!legacy.empty() && ini::file_exists(legacy)) {
        std::string old;
        Values previous{};
        if (ini::read(legacy, old) && parse(old, previous)) {
            if (!has(text, "discover_vise_menu")) values.discovery = previous.discovery;
            if (!has(text, "controller_coarse") && !has(text, "controller_fine")) values.controller = previous.controller;
        }
    }
    if (!exists) {
        std::error_code error;
        ini::fs::create_directories(path.parent_path(), error);
        if (error) return false;
        auto temp = path; temp += L".universal-settings.tmp";
        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            file << "[settings]\n"
                 << "discover_vise_menu = " << (values.discovery ? "true" : "false") << "\n"
                 << "controller_coarse = " << (values.controller ? "true" : "false") << "\n"
                 << "max_dollars = " << ini::shortest(values.max_dollars) << "\n\n"
                 << example;
            file.flush();
            if (!file) { file.close(); DeleteFileW(temp.c_str()); return false; }
        }
        if (ini::replace_file(temp, path)) return true;
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!has(text, "discover_vise_menu") && !save(path, "discover_vise_menu", values.discovery)) return false;
    if (!has(text, "controller_coarse") && !has(text, "controller_fine") &&
        !save(path, "controller_coarse", values.controller)) return false;
    if (!has(text, "max_dollars")) {
        ini::Switch item; item.section = "settings"; item.key = "max_dollars";
        item.kind = ini::Kind::integer; item.min = 1; item.max = 1000000000; item.preset = "2000000";
        if (!ini::write(path, item, ini::shortest(values.max_dollars), true)) return false;
    }
    return ensure_example(path) && valid;
}

} // namespace universal::config
