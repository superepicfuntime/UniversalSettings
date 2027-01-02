#pragma once

#include "ini_adapter.hpp"
#include "config.generated.hpp"

namespace universal::config {

struct Values { bool discovery = true, controller = true; double max_dollars = 2000000; ini::Discovery discovery_mode = ini::Discovery::standard; };

inline constexpr const char* documentation_marker = "; Universal Settings configuration";
inline constexpr const char* example_marker = "; Example custom adapter:";
inline constexpr const char* migration_marker = "; Legacy settings migration checked";

inline std::string documentation() {
    const std::string text = template_text;
    for (const auto& line : ini::lines(text))
        if (line.header && ini::lower(line.section) == "settings") return text.substr(0, line.start);
    return {};
}

inline std::vector<std::pair<std::string, std::string>> setting_documentation() {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& line : ini::lines(template_text)) if (ini::lower(line.section) == "settings" &&
        !line.key.empty() && !line.preceding.empty())
        out.emplace_back(ini::lower(line.key), line.preceding);
    return out;
}

inline std::string example() {
    const std::string text = template_text;
    const auto at = text.find(example_marker);
    return at == std::string::npos ? std::string{} : text.substr(at);
}

inline std::string render(const Values& values) {
    std::string text = template_text;
    const std::map<std::string, std::string> replacements = {
        {"discover_vise_menu", values.discovery ? "true" : "false"},
        {"controller_coarse", values.controller ? "true" : "false"},
        {"discovery_mode", ini::discovery_name(values.discovery_mode)},
        {"max_dollars", ini::shortest(values.max_dollars)}
    };
    const auto all = ini::lines(text);
    for (auto at = all.rbegin(); at != all.rend(); ++at) {
        if (ini::lower(at->section) != "settings") continue;
        const auto replacement = replacements.find(ini::lower(at->key));
        if (replacement != replacements.end()) text.replace(at->value_start, at->value_end - at->value_start, replacement->second);
    }
    return text;
}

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
    ini::Switch mode; mode.section = "settings"; mode.key = "discovery_mode";
    if (const auto* line = ini::find(all, mode)) {
        if (const auto parsed = ini::discovery(line->value)) values.discovery_mode = *parsed;
        else valid = false;
    }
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

inline bool save_discovery(const ini::fs::path& path, ini::Discovery mode) {
    ini::Switch item; item.section = "settings"; item.key = "discovery_mode"; item.kind = ini::Kind::list;
    item.options = {{"safe", "safe"}, {"default", "default"}, {"aggressive", "aggressive"}};
    return ini::write(path, item, ini::discovery_name(mode), true);
}

inline bool replace(const ini::fs::path& path, const std::string& text);

inline bool update(const ini::fs::path& path, std::string text, const std::string& addition, bool prepend = false) {
    const auto eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const auto lines = [&](const std::string& raw) {
        std::string out;
        for (const auto c : raw) {
            if (c == '\n' && eol[0] == '\r') out += '\r';
            out += c;
        }
        return out;
    };
    if (prepend) {
        const auto bom = text.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;
        text.insert(bom, lines(addition));
    } else {
        if (!text.empty() && text.back() != '\n') text += eol;
        text += eol;
        text += lines(addition);
    }
    return replace(path, text);
}

inline bool replace(const ini::fs::path& path, const std::string& text) {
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

inline bool remove_legacy_documentation(std::string& text) {
    if (text.find("; discover_vise_menu = true/false (default: true)") == std::string::npos ||
        text.find("; controller_coarse = true/false (default: true)") == std::string::npos) return false;
    const std::set<std::string> legacy = {
        "; Universal Settings configuration",
        "; Location: <runner>/plugins/UniversalSettings.ini (beside UniversalSettings.asi).",
        "; Edit while the game is running; changes are reread automatically. Native menu",
        "; changes are written here too. Lines beginning with ; are comments.",
        "; discover_vise_menu = true/false (default: true)",
        ";   Discover switches exposed by VISE Menu extensions. Enabling this turns on",
        ";   VISE Menu's Local Control Pipe for the current Windows user. Turning it off",
        ";   stops discovery; to turn off the pipe itself, use VISE Menu > Settings >",
        ";   Key Bindings.",
        "; controller_coarse = true/false (default: true)",
        ";   On a focused numeric slider, L2 decreases and R2 increases by a larger",
        ";   step; hold to repeat. The paired (fine) row is unaffected. Where available,",
        ";   holding Shift on the coarse row temporarily uses the fine step.",
        "; controller_step_toggle = true/false (default: false)",
        ";   Opt in to a short Y / Triangle press toggling the focused numeric slider",
        ";   between its normal and alternate step (for example 1 and 10). Release Y",
        ";   within half a second; a longer hold is left to the game's stock action.",
        ";   Explicit fine steps are honored. Paired (fine) rows stay fixed. This is",
        ";   independent of L2/R2 coarse adjustment; it does not intercept game input.",
        ";   Disable it if the game's own short Y action conflicts.",
        ";   Toggle slider step (A) is also in the native menu; its help shows NORMAL",
        ";   or ALTERNATE. Eligible sliders show their current step in help. Selecting",
        ";   the action in Universal Settings enables Y as well.",
        "; discovery_mode = safe/default/aggressive (default: default)",
        ";   safe: only boolean words (true/false, yes/no, on/off).",
        ";   default: safe plus 1/0 when adjacent comments identify both states (e.g.",
        ";   \"1 = on, 0 = off\", including inverted mappings).",
        ";   aggressive: default plus 1/0 on boolean-looking keys (e.g. Enabled or",
        ";   ShowIcons), and numeric sliders when comments document a range (e.g.",
        ";   \"range 0 to 100\" or \"min=0 max=100\"), or a percent value is present.",
        ";   Documented step/increment comments are honored. A current value outside",
        ";   a detected range is not shown. Explicit adapters always take precedence;",
        ";   use discover=0 in a custom mod block to disable supplemental discovery.",
        "; max_dollars = whole dollars, 1 to 1000000000 (default: 2000000)",
        ";   Global ceiling for price sliders shown in thousands (e.g. 2.5 = $2,500);",
        ";   it does not change ordinary numeric sliders or the mod's original values.",
        ";   Current/default prices above the ceiling remain visible. A mod's documented",
        ";   minimum ceiling may be higher (PandaMart: 1000000000); this cannot lower it.",
        "; Custom adapters: optional, for installed mods without a suitable built-in",
        "; adapter. Keep the settings section and append uncommented [mod]/[switch]",
        "; blocks below, or use plugins/universal_settings/adapters/*.ini. Built-in IDs",
        "; cannot be replaced. The example below is commented out and is not loaded.",
        "; Binding choices do not capture keypresses; unlisted current combinations",
        "; remain visible when option_current=1 is declared.", ";"
    };
    const auto all = ini::lines(text);
    std::vector<std::pair<size_t, size_t>> removals;
    bool region = false;
    for (size_t index = 0; index < all.size(); ++index) {
        const auto& line = all[index];
        const auto raw = ini::trim(text.substr(line.start, line.end - line.start));
        if (raw == documentation_marker) {
            region = index + 1 < all.size() &&
                ini::trim(text.substr(all[index + 1].start, all[index + 1].end - all[index + 1].start)) ==
                    "; Location: <runner>/plugins/UniversalSettings.ini (beside UniversalSettings.asi).";
            if (region) removals.emplace_back(line.start, line.end);
            continue;
        }
        if (region && legacy.contains(raw)) removals.emplace_back(line.start, line.end);
        else if (raw.empty() || line.header || !line.key.empty()) region = false;
    }
    for (auto at = removals.rbegin(); at != removals.rend(); ++at) text.erase(at->first, at->second - at->first);
    return !removals.empty();
}

inline bool ensure_documentation(const ini::fs::path& path) {
    std::string text;
    if (!ini::read(path, text)) return false;
    const auto original = text;
    remove_legacy_documentation(text);
    const auto replace_adjacent = [&](const std::string& key, const std::string& stale, const std::string& current) {
        for (const auto& line : ini::lines(text)) {
            if (ini::lower(line.section) != "settings" || ini::lower(line.key) != key) continue;
            if (line.preceding.find(stale.substr(2)) != std::string::npos) {
                const auto position = text.rfind(stale, line.start);
                if (position != std::string::npos) text.replace(position, stale.size(), current);
            }
            break;
        }
    };
    replace_adjacent("controller_coarse",
        "; Paired (fine) rows stay fixed. Default: true.",
        "; Paired (fine) rows keep their fine step. Default: true.");
    const auto eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    if (text.find(documentation_marker) == std::string::npos) {
        std::string header = documentation();
        if (eol[0] == '\r') for (auto at = header.find('\n'); at != std::string::npos; at = header.find('\n', at + 2)) header.insert(at++, 1, '\r');
        const auto bom = text.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;
        text.insert(bom, header);
    }
    const auto template_comments = setting_documentation();
    const auto current = ini::lines(text);
    for (auto at = current.rbegin(); at != current.rend(); ++at) {
        if (ini::lower(at->section) != "settings" || at->key.empty()) continue;
        const auto found = std::find_if(template_comments.begin(), template_comments.end(),
            [&](const auto& item) { return item.first == ini::lower(at->key); });
        if (found == template_comments.end()) continue;
        std::string added;
        size_t from = 0;
        while (from < found->second.size()) {
            const auto end = found->second.find('\n', from);
            const auto comment = found->second.substr(from, end == std::string::npos ? end : end - from);
            if (at->preceding.find(comment) == std::string::npos) added += "; " + comment + eol;
            if (end == std::string::npos) break;
            from = end + 1;
        }
        if (!added.empty()) text.insert(at->start, added);
    }
    return text == original || replace(path, text);
}

inline bool ensure_example(const ini::fs::path& path) {
    std::string text;
    if (!ini::read(path, text)) return false;
    return text.find(example_marker) != std::string::npos || update(path, text, example());
}

inline bool mark_migration(const ini::fs::path& path) {
    std::string text;
    return ini::read(path, text) && (text.find(migration_marker) != std::string::npos ||
        update(path, text, "; Legacy settings migration checked\n"));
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
    const bool checked = text.find(migration_marker) != std::string::npos;
    bool legacy_available = false;
    if (!legacy.empty() && ini::file_exists(legacy)) {
        std::string old;
        Values previous{};
        if (ini::read(legacy, old) && parse(old, previous)) {
            legacy_available = true;
            const Values defaults;
            if (!checked) {
                const auto migrate = [&](const char* key, bool& value, bool old_value, bool fallback) {
                    const bool present = has(text, key);
                    const bool different = value != old_value;
                    if (!present || (value == fallback && different)) {
                        value = old_value;
                        if (exists && present && different && !save(path, key, value)) valid = false;
                    }
                };
                migrate("discover_vise_menu", values.discovery, previous.discovery, defaults.discovery);
                if (!has(text, "controller_fine")) migrate("controller_coarse", values.controller, previous.controller, defaults.controller);
                if (has(old, "discovery_mode") && (!has(text, "discovery_mode") || values.discovery_mode == defaults.discovery_mode) &&
                    values.discovery_mode != previous.discovery_mode) {
                    values.discovery_mode = previous.discovery_mode;
                    if (exists && has(text, "discovery_mode") && !save_discovery(path, values.discovery_mode)) valid = false;
                }
                ini::Switch maximum; maximum.section = "settings"; maximum.key = "max_dollars";
                if (has(old, "max_dollars") && (!has(text, "max_dollars") || values.max_dollars == defaults.max_dollars) &&
                    values.max_dollars != previous.max_dollars) {
                    values.max_dollars = previous.max_dollars;
                    if (exists && has(text, "max_dollars")) {
                        maximum.kind = ini::Kind::integer; maximum.min = 1; maximum.max = 1000000000;
                        if (!ini::write(path, maximum, ini::shortest(values.max_dollars), true)) valid = false;
                    }
                }
            }
        }
    }
    if (!exists) {
        std::error_code error;
        ini::fs::create_directories(path.parent_path(), error);
        if (error) return false;
        auto temp = path; temp += L".universal-settings.tmp";
        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            const auto rendered = render(values);
            file.write(rendered.data(), static_cast<std::streamsize>(rendered.size()));
            file.flush();
            if (!file) { file.close(); DeleteFileW(temp.c_str()); return false; }
        }
        if (ini::replace_file(temp, path)) return !legacy_available || mark_migration(path);
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!has(text, "discover_vise_menu") && !save(path, "discover_vise_menu", values.discovery)) return false;
    if (!has(text, "controller_coarse") && !has(text, "controller_fine") &&
        !save(path, "controller_coarse", values.controller)) return false;
    if (!has(text, "discovery_mode") && !save_discovery(path, values.discovery_mode)) return false;
    if (!has(text, "max_dollars")) {
        ini::Switch item; item.section = "settings"; item.key = "max_dollars";
        item.kind = ini::Kind::integer; item.min = 1; item.max = 1000000000; item.preset = "2000000";
        if (!ini::write(path, item, ini::shortest(values.max_dollars), true)) return false;
    }
    return ensure_documentation(path) && ensure_example(path) && (!legacy_available || mark_migration(path)) && valid;
}

} // namespace universal::config
