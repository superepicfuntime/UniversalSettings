#pragma once

#include <vise.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winver.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Reads and edits settings in mods' own INI/TOML files and supported Luau
// settings tables. A mod is never patched; these are the files it already reads.
namespace universal::ini {

namespace fs = std::filesystem;

enum class Kind { toggle, integer, number, list };

struct Switch {
    std::string id, key, label, section, help;
    std::string on, off; // only for settings whose two states are words, like fix/off
    std::string suffix, format;
    bool fallback = false;
    bool explicit_default = false;
    bool bool_numeric = false;
    bool discovered = false;
    bool if_present = false;
    double bool_true = 1, bool_false = 0;
    Kind kind = Kind::toggle;
    std::string preset; // the default as the file writes it
    double min = 0, max = 0, step = 1, fine_step = 0, coarse_step = 0;
    double dollar_cap = 0;
    double display_factor = 1;
    int decimals = 0;
    bool explicit_step = false;
    std::vector<std::pair<std::string, std::string>> options; // written value, shown label
    std::optional<bool> restart;
    std::string min_if, min_from, max_if, max_from;
    std::optional<double> min_when, max_when;
    std::optional<double> min_from_default, max_from_default;
    std::optional<bool> min_if_default, max_if_default;
    bool invalid = false;
};
struct Mod {
    std::string id, name, file, required_file;
    std::vector<std::string> file_alts, required_alts;
    std::string live, reload_event, reload_plugin, format, intended_version;
    double dollar_cap = 0;
    bool invalid_dollar_cap = false;
    bool discover = true;
    bool restart = false;
    bool create = false; // the mod runs on built-in defaults without the file, so it may be missing
    bool reload_scripts = false;
    bool owns_pause_entry = false;
    std::vector<std::string> menu_pages;
    std::vector<std::string> pause_entries;
    std::vector<Switch> switches;
};
struct Row { const Switch* item; bool on; std::string value, category, category_id, label, help, preset; double min = 0, max = 0; };

inline constexpr size_t chunk_rows = 32;
inline constexpr std::array<const char*, 3> plugin_dirs{"plugins", "mods", "mods/vicehook"};

inline std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

inline std::string lower(std::string value) {
    for (char& c : value) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return value;
}

inline fs::path resolve(const fs::path& root, const std::string& relative);
inline bool file_exists(const fs::path& path);

inline std::string normalize_version(std::string value) {
    value = trim(value);
    if (!value.empty() && value.back() == '.') return lower(value);
    std::vector<std::string> parts;
    size_t start = 0;
    while (start < value.size()) {
        const auto dot = value.find('.', start);
        const auto part = value.substr(start, dot == std::string::npos ? dot : dot - start);
        if (part.empty() || !std::all_of(part.begin(), part.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) return lower(value);
        parts.push_back(part);
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    if (parts.size() < 2 || parts.size() > 4) return lower(value);
    for (auto& part : parts) {
        const auto first = part.find_first_not_of('0');
        part = first == std::string::npos ? "0" : part.substr(first);
    }
    while (parts.size() > 2 && parts.back() == "0") parts.pop_back();
    std::string out;
    for (const auto& part : parts) { if (!out.empty()) out += '.'; out += part; }
    return out;
}

inline bool versions_match(const std::string& intended, const std::string& installed) {
    return intended.empty() || installed.empty() || normalize_version(intended) == normalize_version(installed);
}

inline std::string installed_version(const fs::path& root, const std::string& relative) {
    if (relative.empty()) return {};
    for (const char* dir : plugin_dirs) {
        auto path = relative;
        if (const auto mark = path.find("{dir}"); mark != std::string::npos) path.replace(mark, 5, dir);
        const auto file = resolve(root, path);
        if (file.empty() || !file_exists(file)) continue;
        DWORD ignored = 0;
        const auto size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
        if (!size) continue;
        std::vector<unsigned char> data(size);
        if (!GetFileVersionInfoW(file.c_str(), 0, size, data.data())) continue;
        VS_FIXEDFILEINFO* info = nullptr;
        UINT length = 0;
        if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info || length < sizeof(*info) ||
            info->dwSignature != 0xFEEF04BD) continue;
        if (!info->dwFileVersionMS && !info->dwFileVersionLS) {
            struct Translation { WORD language, codepage; };
            Translation* translations = nullptr;
            if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translations), &length) || !translations) continue;
            for (UINT i = 0; i < length / sizeof(Translation); ++i) {
                std::wstring key = L"\\StringFileInfo\\";
                constexpr wchar_t hex[] = L"0123456789ABCDEF";
                for (const WORD word : {translations[i].language, translations[i].codepage})
                    for (int shift = 12; shift >= 0; shift -= 4) key += hex[(word >> shift) & 15];
                for (const wchar_t* field : {L"\\ProductVersion", L"\\FileVersion"}) {
                    void* raw = nullptr;
                    UINT count = 0;
                    if (!VerQueryValueW(data.data(), (key + field).c_str(), &raw, &count) || !raw) continue;
                    const auto* value = static_cast<const wchar_t*>(raw);
                    std::string text;
                    for (UINT j = 0; j < count && value[j]; ++j) if (value[j] > 0 && value[j] < 128) text += static_cast<char>(value[j]);
                    text = trim(text);
                    if (text.find('.') != std::string::npos && std::all_of(text.begin(), text.end(), [](unsigned char c) {
                            return (c >= '0' && c <= '9') || c == '.';
                        })) return text;
                }
            }
            continue;
        }
        return std::to_string(HIWORD(info->dwFileVersionMS)) + "." + std::to_string(LOWORD(info->dwFileVersionMS)) + "." +
            std::to_string(HIWORD(info->dwFileVersionLS)) + "." + std::to_string(LOWORD(info->dwFileVersionLS));
    }
    return {};
}

inline bool valid_reload_plugin(const std::string& target) {
    if (target.empty() || target.size() > 128) return false;
    const auto lower_name = lower(target);
    if (lower_name == "universal_settings_bridge.asi" || lower_name == "vise_core.dll" || lower_name == "vicehook.dll" ||
        lower_name.rfind("vise-", 0) == 0) return false;
    for (const unsigned char c : target)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return false;
    return target != "." && target != ".." && (lower_name.ends_with(".asi") || lower_name.ends_with(".dll"));
}

inline bool valid_reload_event(const std::string& event) {
    if (event.empty() || event.size() > 128 || event.rfind("universal_settings", 0) == 0 || event.rfind("vise.ui_kit.", 0) == 0) return false;
    for (size_t index = 0; index < event.size(); ++index) {
        const unsigned char c = event[index];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' ||
            (index > 0 && c == ':')) continue;
        return false;
    }
    return true;
}

inline bool native_reload_target(const fs::path& root, const std::string& target) {
    if (!valid_reload_plugin(target)) return false;
    for (const char* dir : plugin_dirs) {
        const auto path = root / dir / target;
        std::error_code status_error;
        if (fs::is_symlink(fs::symlink_status(path, status_error))) continue;
        std::ifstream file(path, std::ios::binary);
        if (!file) continue;
        const auto read_at = [&](uint64_t offset, void* out, size_t size) {
            if (offset > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())) return false;
            file.clear(); file.seekg(static_cast<std::streamoff>(offset));
            file.read(static_cast<char*>(out), static_cast<std::streamsize>(size));
            return static_cast<bool>(file);
        };
        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS64 nt{};
        if (!read_at(0, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 ||
            !read_at(static_cast<uint64_t>(dos.e_lfanew), &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
            nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) continue;
        const auto& exports = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        if (!exports.VirtualAddress || !exports.Size) continue;
        std::vector<IMAGE_SECTION_HEADER> sections;
        for (unsigned index = 0; index < nt.FileHeader.NumberOfSections; ++index) {
            IMAGE_SECTION_HEADER section{};
            const auto offset = static_cast<uint64_t>(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
                nt.FileHeader.SizeOfOptionalHeader + static_cast<uint64_t>(index) * sizeof(section);
            if (read_at(offset, &section, sizeof(section))) sections.push_back(section);
        }
        const auto raw = [&](uint32_t rva) -> uint64_t {
            for (const auto& section : sections)
                if (rva >= section.VirtualAddress && rva - section.VirtualAddress < section.SizeOfRawData)
                    return static_cast<uint64_t>(section.PointerToRawData) + rva - section.VirtualAddress;
            return 0;
        };
        IMAGE_EXPORT_DIRECTORY directory{};
        const auto at = raw(exports.VirtualAddress);
        if (!at || !read_at(at, &directory, sizeof(directory)) || directory.NumberOfNames > 65536) continue;
        for (uint32_t name = 0; name < directory.NumberOfNames; ++name) {
            uint32_t rva = 0;
            const auto table = raw(directory.AddressOfNames);
            const auto name_at = table ? table + static_cast<uint64_t>(name) * sizeof(rva) : 0;
            if (!name_at || !read_at(name_at, &rva, sizeof(rva))) break;
            const auto text_at = raw(rva);
            char text[32]{};
            if (text_at && read_at(text_at, text, sizeof(text)) &&
                std::string_view(text, sizeof(text)).find('\0') == 16 && std::string_view(text) == "vise_plugin_init") return true;
        }
    }
    return false;
}

inline std::string quote(const std::string& value) {
    std::string out = "\"";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 32) { constexpr char hex[] = "0123456789abcdef"; out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += char(c);
    }
    return out + "\"";
}

inline bool read(const fs::path& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    // UTF-16 files would be damaged by byte edits.
    return !(out.size() >= 2 && ((out[0] == '\xFF' && out[1] == '\xFE') || (out[0] == '\xFE' && out[1] == '\xFF')));
}

struct Line {
    size_t start = 0, end = 0;               // whole line, including its line break
    size_t value_start = 0, value_end = 0;   // the bare value, without spaces and comment
    std::string section, key, value, heading, category_id, comment, preceding;
    bool header = false;
};

inline bool script_file(const fs::path& path) { return lower(path.extension().string()) == ".luau"; }

inline std::vector<Line> script_lines(const std::string& text) {
    std::vector<Line> out;
    size_t start = 0;
    int depth = 0;
    bool entered = false;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        Line line; line.start = start; line.end = newline == std::string::npos ? text.size() : newline + 1;
        const auto body = text.substr(start, line.end - start);
        const auto clean = trim(body);
        if (!entered) {
            if (clean.find("local SETTINGS = {") == 0 || clean.find("local SETTINGS={") == 0) { entered = true; depth = 1; }
        } else if (clean.rfind("--", 0) != 0) {
            const auto equal = clean.find('=');
            if (depth == 1 && equal != std::string::npos) {
                auto key = trim(clean.substr(0, equal));
                const bool valid = !key.empty() && std::all_of(key.begin(), key.end(), [](unsigned char c) {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
                });
                if (valid) {
                    const auto raw_equal = body.find('=');
                    const auto from = body.find_first_not_of(" \t", raw_equal + 1);
                    auto to = from == std::string::npos ? body.size() : from;
                    for (; to < body.size() && body[to] != ',' && body[to] != '\r' && body[to] != '\n'; ++to) {
                        if (body[to] == '-' && to + 1 < body.size() && body[to + 1] == '-') break;
                    }
                    while (to > from && (body[to - 1] == ' ' || body[to - 1] == '\t')) --to;
                    if (from != std::string::npos && to > from) {
                        line.section = "SETTINGS"; line.key = key;
                        line.value = body.substr(from, to - from);
                        line.value_start = start + from; line.value_end = start + to;
                        out.push_back(line);
                    }
                }
            }
            for (const auto c : clean) {
                if (c == '{') ++depth;
                if (c == '}') { --depth; if (depth == 0) { entered = false; break; } }
            }
            if (depth == 0) break;
        }
        start = line.end;
    }
    return out;
}

inline std::string comment_heading(const std::string& line) {
    if (line.empty() || (line.front() != ';' && line.front() != '#')) return {};
    auto value = trim(line.substr(1));
    if (value.empty()) return {};
    if (value.front() == '[') {
        const auto close = value.find(']');
        return close != std::string::npos && trim(value.substr(close + 1)).empty() ? trim(value.substr(1, close - 1)) : std::string{};
    }
    if (value.size() < 3 || (value[0] != '-' && value[0] != '=' && value[0] != '*')) return {};
    const char marker = value[0];
    size_t start = 0;
    while (start < value.size() && value[start] == marker) ++start;
    if (start < 2) return {};
    const auto end = value.find_last_not_of(" \t");
    if (end == std::string::npos) return {};
    size_t last = end + 1;
    while (last > start && value[last - 1] == marker) --last;
    return trim(value.substr(start, last - start));
}

inline std::vector<Line> lines(const std::string& text) {
    std::vector<Line> out;
    std::string section, heading, category_id, preceding;
    std::map<std::string, size_t> occurrences;
    const auto category = [&](const std::string& kind, const std::string& name) {
        const auto key = kind + lower(name);
        return key + ":" + std::to_string(++occurrences[key]);
    };
    size_t start = text.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        Line line;
        line.start = start;
        line.end = newline == std::string::npos ? text.size() : newline + 1;
        const auto body = text.substr(start, line.end - start);
        const auto clean = trim(body);
        if (!clean.empty() && clean[0] == '[') {
            const auto close = clean.find(']');
            if (close != std::string::npos) {
                section = trim(clean.substr(1, close - 1)); line.header = true;
                heading = section; category_id = category("section", section);
            }
            preceding.clear();
        } else if (!clean.empty() && clean[0] != ';' && clean[0] != '#') {
            const auto equal = body.find('=');
            if (equal != std::string::npos) {
                line.key = trim(body.substr(0, equal));
                auto from = body.find_first_not_of(" \t", equal + 1);
                auto to = from == std::string::npos ? body.size() : from;
                char quote = 0;
                bool escaped = false;
                for (; to < body.size(); ++to) {
                    const auto c = body[to];
                    if (c == '\r' || c == '\n') break;
                    if (quote) {
                        if (escaped) escaped = false;
                        else if (c == '\\') escaped = true;
                        else if (c == quote) quote = 0;
                    } else if ((c == '"' || c == '\'') && to == from) quote = c;
                    else if (c == ';' || c == '#') break;
                }
                if (from == std::string::npos || from > to) from = to;
                if (to < body.size() && (body[to] == ';' || body[to] == '#')) line.comment = trim(body.substr(to + 1));
                while (to > from && (body[to - 1] == ' ' || body[to - 1] == '\t')) --to;
                if (to > from && (body[from] == '"' || body[from] == '\'') && body[to - 1] == body[from]) { ++from; --to; }
                line.value = body.substr(from, to - from);
                line.value_start = start + from;
                line.value_end = start + to;
                line.preceding = preceding;
            }
            preceding.clear();
        } else if (const auto title = comment_heading(clean); !title.empty()) {
            heading = title; category_id = category("heading", title);
            preceding.clear();
        } else if (!clean.empty()) {
            if (!preceding.empty()) preceding += '\n';
            preceding += trim(clean.substr(1));
        } else {
            preceding.clear();
        }
        line.section = section;
        line.heading = heading;
        line.category_id = category_id;
        start = line.end;
        out.push_back(std::move(line));
    }
    return out;
}

struct Metadata { std::string label, help; std::optional<std::string> preset; };

inline Metadata metadata(const Line& line) {
    Metadata out;
    const auto comment = [&](std::string text) {
        text = trim(text);
        if (text.empty()) return;
        const auto marker = text.find_first_of(":=");
        if (marker != std::string::npos) {
            const auto key = lower(trim(text.substr(0, marker)));
            const auto value = trim(text.substr(marker + 1));
            if (key == "label" || key == "name") { if (!value.empty()) out.label = value; return; }
            if (key == "default" || key == "defaults to") { if (!value.empty()) out.preset = value; return; }
            if (key == "description" || key == "help") { if (!value.empty()) text = value; }
        }
        const auto lower_text = lower(text);
        if (lower_text.find("default is ") == 0 || lower_text.find("defaults to ") == 0) {
            const auto value = text.substr(lower_text.find("default is ") == 0 ? 11 : 12);
            if (!value.empty()) out.preset = trim(value);
            return;
        }
        if (lower_text == "enabled by default" || lower_text == "on by default") { out.preset = "true"; return; }
        if (lower_text == "disabled by default" || lower_text == "off by default") { out.preset = "false"; return; }
        if (!out.help.empty()) out.help += " ";
        out.help += text;
    };
    size_t at = 0;
    while (at < line.preceding.size()) {
        const auto newline = line.preceding.find('\n', at);
        comment(line.preceding.substr(at, newline == std::string::npos ? newline : newline - at));
        if (newline == std::string::npos) break;
        at = newline + 1;
    }
    comment(line.comment);
    if (out.help.size() > 256) out.help.resize(256);
    if (out.label.size() > 256) out.label.resize(256);
    return out;
}

inline std::optional<bool> word(const std::string& value) {
    const auto v = lower(value);
    if (v == "true" || v == "yes" || v == "on") return true;
    if (v == "false" || v == "no" || v == "off") return false;
    return std::nullopt;
}

// Nothing when the value is neither state: a file may hold a number or a third choice there.
inline std::optional<bool> state(const Switch& item, const std::string& value) {
    if (!item.on.empty()) {
        if (lower(value) == lower(item.on)) return true;
        if (lower(value) == lower(item.off)) return false;
        return std::nullopt;
    }
    if (value == "1") return true;
    if (value == "0") return false;
    return word(value);
}

// The same way of writing it as before: 1/0 stays 1/0, True stays capitalised.
inline std::string spelled(const Switch& item, const std::string& old, bool on) {
    if (!item.on.empty()) return on ? item.on : item.off;
    const auto v = lower(old);
    std::string out = v == "true" || v == "false" ? (on ? "true" : "false")
        : v == "yes" || v == "no" ? (on ? "yes" : "no")
        : v == "on" || v == "off" ? (on ? "on" : "off") : (on ? "1" : "0");
    if (!old.empty() && old[0] >= 'A' && old[0] <= 'Z') {
        const bool all = old.size() > 1 && old[1] >= 'A' && old[1] <= 'Z';
        for (size_t i = 0; i < (all ? out.size() : 1); ++i)
            if (out[i] >= 'a' && out[i] <= 'z') out[i] = static_cast<char>(out[i] - 'a' + 'A');
    }
    return out;
}

inline int decimals(const std::string& value) {
    const auto dot = value.find('.');
    return dot == std::string::npos ? 0 : static_cast<int>(std::min<size_t>(6, value.size() - dot - 1));
}

inline std::string number(double value, int places) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", places, value);
    return text;
}

inline std::string shortest(double value) {
    auto text = number(value, 6);
    text.erase(text.find_last_not_of('0') + 1);
    if (text.back() == '.') text.pop_back();
    return text == "-0" ? "0" : text;
}

inline std::optional<double> parse_number(const std::string& value) {
    if (value.empty()) return std::nullopt;
    char* end = nullptr;
    const double result = std::strtod(value.c_str(), &end);
    if (*end != '\0' || !std::isfinite(result)) return std::nullopt;
    return result;
}

inline double default_step(Kind kind, double min, double max, double preset) {
    const auto span = max - min;
    if (!std::isfinite(span) || span <= 0) return kind == Kind::integer ? 1 : 0.01;
    double target = span / 100;
    if (kind == Kind::integer && std::isfinite(preset) && std::fabs(preset) > 0)
        target = std::min(target, std::fabs(preset) / 10);
    if (kind == Kind::integer) target = std::max(1.0, target);
    else target = std::max(0.001, target);
    const auto power = std::pow(10.0, std::floor(std::log10(target)));
    const auto scaled = target / power;
    const auto nice = scaled <= 1.5 ? 1 : scaled <= 3.5 ? 2 : scaled <= 7.5 ? 5 : 10;
    return nice * power;
}

inline double default_coarse_step(Kind kind, double min, double max, double step) {
    const auto span = max - min;
    if (!std::isfinite(step) || step <= 0 || !std::isfinite(span) || span <= 0) return step;
    auto coarse = std::min(span, step * 10);
    if (kind == Kind::integer) coarse = std::max(1.0, std::floor(coarse));
    return coarse;
}

inline std::optional<double> setting_number(const Switch& item, const std::string& raw) {
    if (!item.suffix.empty() && raw.size() >= item.suffix.size() &&
        lower(raw.substr(raw.size() - item.suffix.size())) == lower(item.suffix))
        return parse_number(trim(raw.substr(0, raw.size() - item.suffix.size())));
    return parse_number(raw);
}

inline double display_value(const Switch& item, double value) {
    return item.display_factor == 1 ? value : value / item.display_factor;
}

inline double stored_value(const Switch& item, double value) {
    return item.display_factor == 1 ? value : value * item.display_factor;
}

inline double effective_cap(const Switch& item, double fallback, double current) {
    if (item.format != "dollars") return fallback;
    const auto preset = parse_number(item.preset).value_or(0);
    return std::max({fallback, preset, current, item.dollar_cap});
}

// What a file's value means to the menu, or nothing when the menu could not show it truthfully.
inline std::optional<std::string> shown(const Switch& item, const std::string& raw, std::optional<double> max = {}, std::optional<double> min = {}) {
    if (item.kind == Kind::toggle) {
        const auto on = state(item, raw);
        if (!on) return std::nullopt;
        return *on ? "true" : "false";
    }
    if (item.kind == Kind::list) {
        for (const auto& [value, label] : item.options) if (lower(value) == lower(raw)) return label;
        return std::nullopt;
    }
    if (raw.empty() && item.key == "KeepDistance" && item.section == "Arrows") return shortest(15);
    const auto value = setting_number(item, raw);
    if (item.bool_numeric && !value) if (const auto boolean = word(raw))
        return shortest(*boolean ? item.bool_true : item.bool_false);
    if (!value || *value < min.value_or(item.min) || *value > effective_cap(item, max.value_or(item.max), 0) ||
        (item.kind == Kind::integer && *value != std::floor(*value))) return std::nullopt;
    return shortest(*value);
}

// The menu's value in the file's own notation: 1.00 becomes 1.05, not 1.0500000.
inline std::optional<std::string> written(const Switch& item, const std::string& old, const std::string& value, std::optional<double> max = {}, std::optional<double> min = {}) {
    if (item.kind == Kind::toggle) {
        if (value != "true" && value != "false") return std::nullopt;
        return spelled(item, old, value == "true");
    }
    if (item.kind == Kind::list) {
        for (const auto& [raw, label] : item.options) if (label == value) return raw;
        return std::nullopt;
    }
    const auto parsed = parse_number(value);
    if (!parsed || *parsed < min.value_or(item.min) - 1e-6 || *parsed > effective_cap(item, max.value_or(item.max), 0) + 1e-6) return std::nullopt;
    if (item.bool_numeric && word(old)) {
        if (*parsed == item.bool_true) return "true";
        if (*parsed == item.bool_false) return "false";
    }
    return number(*parsed, item.kind == Kind::integer ? 0 : std::max(item.decimals, decimals(old))) + item.suffix;
}

inline const Line* find(const std::vector<Line>& all, const Switch& item) {
    for (const auto& line : all)
        if (!line.key.empty() && lower(line.key) == lower(item.key) &&
            (item.section.empty() || lower(line.section) == lower(item.section))) return &line;
    return nullptr;
}

inline const Line* dependency_line(const std::string& key, const std::vector<Line>& all) {
    Switch condition;
    const auto dot = key.find('.');
    if (dot == std::string::npos) condition.key = key;
    else { condition.section = key.substr(0, dot); condition.key = key.substr(dot + 1); }
    return find(all, condition);
}

inline double effective_min(const Switch& item, const std::vector<Line>& all) {
    if (!item.min_from.empty()) {
        const auto* line = dependency_line(item.min_from, all);
        const auto min = line ? parse_number(line->value) : item.min_from_default;
        return min ? std::max(item.min, *min) : item.min;
    }
    if (item.min_if.empty() || !item.min_when) return item.min;
    const auto* line = dependency_line(item.min_if, all);
    const auto on = line ? std::optional<bool>{line->value == "1" || word(line->value).value_or(false)} : item.min_if_default;
    return on.value_or(false) ? *item.min_when : item.min;
}

inline double effective_max(const Switch& item, const std::vector<Line>& all) {
    if (!item.max_from.empty()) {
        const auto* line = dependency_line(item.max_from, all);
        const auto max = line ? parse_number(line->value) : item.max_from_default;
        return max ? std::min(item.max, *max) : item.max;
    }
    if (item.max_if.empty() || !item.max_when) return item.max;
    const auto* line = dependency_line(item.max_if, all);
    const auto on = line ? std::optional<bool>{line->value == "1" || word(line->value).value_or(false)} : item.max_if_default;
    return on.value_or(false) ? *item.max_when : item.max;
}

inline bool depends_on(const Switch& item, const Switch& source) {
    const auto key = source.section.empty() ? source.key : source.section + "." + source.key;
    for (const auto& dependency : {item.min_from, item.min_if, item.max_from, item.max_if}) {
        if (!dependency.empty() && (lower(dependency) == lower(key) ||
            (dependency.find('.') == std::string::npos && lower(dependency) == lower(source.key)))) return true;
    }
    return false;
}

inline std::string slug(const std::string& value) {
    std::string out;
    for (const char c : value)
        out += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ? c : '_';
    if (out.empty() || !((out[0] >= 'a' && out[0] <= 'z') || (out[0] >= 'A' && out[0] <= 'Z') || (out[0] >= '0' && out[0] <= '9')))
        out = "x" + out;
    if (out.size() <= 64) return out;
    uint32_t hash = 2166136261u;
    for (const unsigned char c : out) hash = (hash ^ c) * 16777619u;
    constexpr char hex[] = "0123456789abcdef";
    out.resize(55);
    out += '_';
    for (int shift = 28; shift >= 0; shift -= 4) out += hex[(hash >> shift) & 15];
    return out;
}

inline std::vector<Mod> parse_manifest(const std::string& text) {
    std::vector<Mod> mods;
    for (const auto& line : lines(text)) {
        if (line.header) {
            if (line.section == "mod") mods.push_back({});
            else if (line.section == "switch" && !mods.empty()) mods.back().switches.push_back({});
            continue;
        }
        if (line.key.empty() || mods.empty()) continue;
        auto& mod = mods.back();
        const auto& key = line.key;
        const auto& value = line.value;
        const bool yes = value == "1" || value == "true";
        if (line.section == "mod") {
            if (key == "id") mod.id = value;
            else if (key == "name") mod.name = value;
            else if (key == "file") mod.file = value;
            else if (key == "requires") mod.required_file = value;
            else if (key == "file_alt") mod.file_alts.push_back(value);
            else if (key == "requires_alt") mod.required_alts.push_back(value);
            else if (key == "mod_version") mod.intended_version = value;
            else if (key == "restart") mod.restart = yes;
            else if (key == "live") mod.live = value;
            else if (key == "format") mod.format = value;
            else if (key == "discover") mod.discover = yes;
            else if (key == "dollar_cap") {
                const auto cap = parse_number(value);
                if (cap && *cap > 0) mod.dollar_cap = *cap;
                else mod.invalid_dollar_cap = true;
            }
            else if (key == "reload_event") mod.reload_event = value;
            else if (key == "reload_plugin") mod.reload_plugin = value;
            else if (key == "reload_scripts") mod.reload_scripts = yes;
            else if (key == "create") mod.create = yes;
            else if (key == "menu_page") mod.menu_pages.push_back(value);
            else if (key == "pause_entry") mod.pause_entries.push_back(value);
            else if (key == "own_pause_entry") mod.owns_pause_entry = yes;
        } else if (line.section == "switch" && !mod.switches.empty()) {
            auto& item = mod.switches.back();
            if (key == "key") item.key = value;
            else if (key == "label") item.label = value;
            else if (key == "section") item.section = value;
            else if (key == "on") item.on = value;
            else if (key == "off") item.off = value;
            else if (key == "default") { item.fallback = yes; item.preset = value; item.explicit_default = true; }
            else if (key == "help") item.help = value;
            else if (key == "suffix") item.suffix = value;
            else if (key == "format") item.format = value;
            else if (key == "bool_numeric") item.bool_numeric = yes;
            else if (key == "if_present") item.if_present = yes;
            else if (key == "bool_true") item.bool_true = parse_number(value).value_or(1);
            else if (key == "bool_false") item.bool_false = parse_number(value).value_or(0);
            else if (key == "display_factor") {
                const auto factor = parse_number(value);
                if (factor && *factor > 0) item.display_factor = *factor;
                else item.invalid = true;
            }
            else if (key == "restart") item.restart = yes;
            else if (key == "type") item.kind = value == "integer" ? Kind::integer : value == "number" ? Kind::number
                : value == "list" ? Kind::list : Kind::toggle;
            else if (key == "min") item.min = parse_number(value).value_or(0);
            else if (key == "max") item.max = parse_number(value).value_or(0);
            else if (key == "min_from") item.min_from = value;
            else if (key == "max_from") item.max_from = value;
            else if (key == "min_if") {
                const auto split = value.find('|');
                if (split != std::string::npos) {
                    item.min_if = trim(value.substr(0, split));
                    item.min_when = parse_number(trim(value.substr(split + 1)));
                }
                if (item.min_if.empty() || !item.min_when) item.invalid = true;
            }
            else if (key == "max_if") {
                const auto split = value.find('|');
                if (split != std::string::npos) {
                    item.max_if = trim(value.substr(0, split));
                    item.max_when = parse_number(trim(value.substr(split + 1)));
                }
                if (item.max_if.empty() || !item.max_when) item.invalid = true;
            }
            else if (key == "step") {
                if (lower(value) != "auto") {
                    item.step = parse_number(value).value_or(1); item.decimals = decimals(value); item.explicit_step = true;
                }
            }
            else if (key == "fine_step") {
                const auto fine = parse_number(value);
                if (fine && *fine > 0) { item.fine_step = *fine; item.decimals = std::max(item.decimals, decimals(value)); }
                else item.invalid = true;
            }
            else if (key == "course_step" || key == "coarse_step") {
                const auto coarse = parse_number(value);
                if (coarse && *coarse > 0) item.coarse_step = *coarse;
                else item.invalid = true;
            }
            else if (key == "option") {
                const auto split = value.find('|');
                item.options.emplace_back(trim(value.substr(0, split)), split == std::string::npos ? value : trim(value.substr(split + 1)));
            }
            else if (key == "option_range") {
                const auto first = value.find('|'), second = first == std::string::npos ? first : value.find('|', first + 1);
                if (first != std::string::npos && second != std::string::npos) {
                    const auto from = parse_number(trim(value.substr(0, first))), to = parse_number(trim(value.substr(first + 1, second - first - 1)));
                    const auto step = parse_number(trim(value.substr(second + 1)));
                    if (from && to && step && *step > 0 && *from <= *to && (*to - *from) / *step < 128) {
                        for (double current = *from; current <= *to + 1e-6; current += *step) {
                            const auto option = shortest(current);
                            item.options.emplace_back(option, option);
                        }
                    } else item.invalid = true;
                } else item.invalid = true;
                if (item.options.size() > 128) item.invalid = true;
            }
        }
    }
    for (auto& mod : mods) {
        if (mod.reload_plugin == "1" || mod.reload_plugin == "true") mod.reload_plugin = fs::path(mod.required_file).filename().string();
        for (auto& item : mod.switches) {
            item.id = slug(item.section.empty() ? item.key : item.section + "." + item.key);
            if (item.kind == Kind::toggle) item.preset = item.on.empty() ? (item.fallback ? "1" : "0") : item.fallback ? item.on : item.off;
            if (item.format.empty() && (item.kind == Kind::integer || item.kind == Kind::number)) item.format = mod.format;
            if (item.format == "plain") item.format.clear();
            if (item.format == "dollars") item.dollar_cap = mod.dollar_cap;
            if (item.format == "dollars" && mod.invalid_dollar_cap) item.invalid = true;
            if (!item.explicit_step && (item.kind == Kind::integer || item.kind == Kind::number)) {
                item.step = default_step(item.kind, item.min, item.max, parse_number(item.preset).value_or(0));
                item.decimals = decimals(shortest(item.step));
            }
            if (item.fine_step > 0 && (item.fine_step >= item.step || item.format == "currency" ||
                (item.kind != Kind::integer && item.kind != Kind::number) ||
                (item.kind == Kind::integer && item.fine_step != std::floor(item.fine_step)))) item.invalid = true;
            if (item.fine_step > 0) item.decimals = std::max(item.decimals, decimals(shortest(item.fine_step)));
            if (item.coarse_step > 0 && ((item.kind != Kind::integer && item.kind != Kind::number) ||
                (item.kind == Kind::integer && item.coarse_step != std::floor(item.coarse_step)) || item.coarse_step < item.step)) item.invalid = true;
            if (!item.coarse_step && (item.kind == Kind::integer || item.kind == Kind::number))
                item.coarse_step = default_coarse_step(item.kind, item.min, item.max, item.step);
            if (item.display_factor != 1 && (item.kind != Kind::integer && item.kind != Kind::number)) item.invalid = true;
            if (item.format == "dollars" && item.kind == Kind::integer && item.display_factor == 1) item.display_factor = 1000;
            if (item.format == "dollars" && item.display_factor == 1000 && item.step < 1000 &&
                item.coarse_step < 1000) item.coarse_step = 1000;
        }
        for (auto& item : mod.switches) {
            for (const auto& source : mod.switches) {
                const auto key = source.section.empty() ? source.key : source.section + "." + source.key;
                const auto matches = [&](const std::string& dependency) {
                    return !dependency.empty() && (lower(dependency) == lower(key) ||
                           (dependency.find('.') == std::string::npos && lower(dependency) == lower(source.key)));
                };
                if (matches(item.min_from)) item.min_from_default = parse_number(source.preset);
                if (matches(item.min_if)) item.min_if_default = state(source, source.preset);
                if (matches(item.max_from)) item.max_from_default = parse_number(source.preset);
                if (matches(item.max_if)) item.max_if_default = state(source, source.preset);
            }
        }
    }
    return mods;
}

inline std::vector<Mod> manifest(const fs::path& path) {
    std::string text;
    return read(path, text) ? parse_manifest(text) : std::vector<Mod>{};
}

inline fs::path resolve(const fs::path& root, const std::string& relative) {
    const fs::path path(relative);
    if (relative.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) return {};
    for (const auto& part : path) if (part == "..") return {};
    return root / path;
}

inline bool file_exists(const fs::path& path) {
    std::error_code error;
    return !path.empty() && fs::is_regular_file(path, error);
}

inline bool is_vise(const Mod& mod) {
    const auto id = lower(mod.id);
    return id == "vise" || id == "vise_runner" || lower(fs::path(mod.file).filename().string()) == "vise.ini";
}

// {dir} in a manifest path stands for the folders runners load plugins from.
inline std::optional<fs::path> locate(const Mod& mod, const fs::path& root) {
    const auto at = [](std::string path, const char* dir) {
        if (const auto mark = path.find("{dir}"); mark != std::string::npos) path.replace(mark, 5, dir);
        return path;
    };
    std::vector<std::string> files{mod.file}, required;
    files.insert(files.end(), mod.file_alts.begin(), mod.file_alts.end());
    if (!mod.required_file.empty()) required.push_back(mod.required_file);
    required.insert(required.end(), mod.required_alts.begin(), mod.required_alts.end());
    for (const auto& candidate : files) for (const char* dir : plugin_dirs) {
        const auto file = resolve(root, at(candidate, dir));
        bool installed = required.empty();
        for (const auto& proof : required) for (const char* proof_dir : plugin_dirs)
            if (file_exists(resolve(root, at(proof, proof_dir)))) installed = true;
        if (!file.empty() && installed && (file_exists(file) || (mod.create && !required.empty()))) return file;
    }
    return std::nullopt;
}

inline std::string readable(const std::string& key);

inline bool discover_settings(Mod& mod, const std::string& text) {
    if (!mod.discover) return false;
    std::set<std::string> keys, ids;
    for (const auto& item : mod.switches) {
        if (item.discovered) continue;
        keys.insert(lower(item.section) + "\x1f" + lower(item.key));
        ids.insert(lower(item.id));
    }
    std::vector<Switch> discovered;
    const auto all = script_file(mod.file) ? script_lines(text) : lines(text);
    for (const auto& line : all) {
        if (line.key.empty() || line.header) continue;
        const auto on = word(line.value);
        if (!on || keys.contains("\x1f" + lower(line.key)) ||
            !keys.insert(lower(line.section) + "\x1f" + lower(line.key)).second) continue;
        const auto id = slug(line.section.empty() ? line.key : line.section + "." + line.key);
        if (!ids.insert(lower(id)).second) continue;
        const auto info = metadata(line);
        auto preset = *on;
        if (info.preset) {
            if (*info.preset == "1") preset = true;
            else if (*info.preset == "0") preset = false;
            else if (const auto documented = word(*info.preset)) preset = *documented;
        }
        Switch item;
        item.id = id; item.key = line.key; item.section = line.section; item.discovered = true;
        item.label = info.label.empty() ? readable(line.key) : info.label;
        item.help = info.help; item.fallback = preset; item.preset = preset ? "true" : "false";
        discovered.push_back(std::move(item));
    }
    auto old = mod.switches.begin();
    size_t index = 0;
    for (; old != mod.switches.end(); ++old) if (old->discovered) {
        if (index >= discovered.size()) break;
        const auto& next = discovered[index++];
        if (old->id != next.id || old->key != next.key || old->section != next.section ||
            old->label != next.label || old->help != next.help || old->preset != next.preset) break;
    }
    if (old == mod.switches.end() && index == discovered.size()) return false;
    std::erase_if(mod.switches, [](const auto& item) { return item.discovered; });
    mod.switches.insert(mod.switches.end(), discovered.begin(), discovered.end());
    return true;
}

inline std::vector<Row> rows(const Mod& mod, const std::string& text) {
    std::vector<Row> out;
    const auto all = script_file(mod.file) ? script_lines(text) : lines(text);
    struct Located { const Switch* item; const Line* line; size_t order; };
    std::vector<Located> found;
    for (const auto& item : mod.switches) {
        if (item.key.empty() || item.invalid) continue;
        const auto* line = find(all, item);
        if (!line && (item.if_present || script_file(mod.file))) continue;
        found.push_back({&item, line, found.size()});
    }
    std::stable_sort(found.begin(), found.end(), [](const Located& a, const Located& b) {
        if (!a.line || !b.line) return a.line != nullptr && b.line == nullptr;
        return a.line->start < b.line->start;
    });
    for (const auto& entry : found) {
        const auto& item = *entry.item;
        const auto* line = entry.line;
        const auto min = effective_min(item, all);
        auto max = effective_max(item, all);
        if (item.format == "dollars") {
            const auto current = line ? parse_number(line->value) : std::optional<double>{};
            max = effective_cap(item, max, current.value_or(0));
        }
        const auto value = shown(item, line ? line->value : item.preset, max, min);
        if (!value) continue;
        const auto category = line && !line->heading.empty() ? line->heading : item.section;
        const auto category_id = line && !line->category_id.empty() ? line->category_id :
            item.section.empty() ? std::string{} : "section" + lower(item.section) + ":1";
        const auto info = line ? metadata(*line) : Metadata{};
        const auto label = item.label.empty() ? info.label : std::string{};
        const auto help = item.help.empty() ? info.help : std::string{};
        const auto preset = !item.explicit_default && info.preset && shown(item, *info.preset, max, min) ? *info.preset : std::string{};
        out.push_back({&item, *value == "true", *value, category, category_id, label, help, preset, min, max});
    }
    return out;
}

// Mod managers deploy read-only hard links to their own copy. Editing in place would change that
// copy, and a plain replace is refused, so only the runner's link is swapped for the new file.
inline bool replace_file(const fs::path& from, const fs::path& to) {
    const auto target = fs::absolute(to).wstring();
    std::vector<std::byte> buffer(sizeof(FILE_RENAME_INFO) + target.size() * sizeof(wchar_t));
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    constexpr DWORD replace = 0x1, posix = 0x2, ignore_readonly = 0x40; // FILE_RENAME_FLAG_*
    info->Flags = replace | posix | ignore_readonly;
    info->FileNameLength = static_cast<DWORD>(target.size() * sizeof(wchar_t));
    std::copy(target.begin(), target.end(), info->FileName);
    const HANDLE file = CreateFileW(from.c_str(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        const bool done = SetFileInformationByHandle(file, FileRenameInfoEx, info, static_cast<DWORD>(buffer.size())) != 0;
        CloseHandle(file);
        if (done) return true;
    }
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

inline bool write(const fs::path& path, const Switch& item, const std::string& value, bool create = false, bool* changed = nullptr) {
    if (changed) *changed = false;
    std::string text;
    if (!file_exists(path)) {
        if (!create) return false;
    } else if (!read(path, text)) return false;
    const auto all = script_file(path) ? script_lines(text) : lines(text);
    if (script_file(path) && !find(all, item)) return false;
    if (const auto* line = find(all, item)) {
        const auto min = effective_min(item, all);
        auto max = effective_max(item, all);
        if (item.format == "dollars") if (const auto current = parse_number(line->value)) max = effective_cap(item, max, *current);
        const auto now = shown(item, line->value, max, min);
        const auto next = written(item, line->value, value, max, min);
        if (!now || !next) return false;
        if (*now == value) return true;
        text.replace(line->value_start, line->value_end - line->value_start, *next);
    } else {
        if (item.if_present) return false;
        // Follow the file's own way of writing switches, and stay inside the right section.
        std::string sample;
        size_t at = 0;
        bool inside = false, headers = false;
        for (const auto& row : all) {
            headers = headers || row.header;
            if (sample.empty() && word(row.value)) sample = row.value;
            if (lower(row.section) == lower(item.section) && (row.header || !row.key.empty())) { at = row.end; inside = true; }
        }
        if (all.empty() && path.extension() == ".toml") sample = "true";
        const std::string eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
        std::string added;
        // A key without a section belongs above the first header.
        if (!inside) at = item.section.empty() && headers ? all.front().start : text.size();
        if (at > 0 && text[at - 1] != '\n') added += eol;
        if (!inside && !item.section.empty()) added += "[" + item.section + "]" + eol;
        const auto next = written(item, item.kind == Kind::toggle ? sample : item.preset, value, effective_max(item, all), effective_min(item, all));
        if (!next) return false;
        added += item.key + " = " + *next + eol;
        text.insert(at, added);
    }
    auto temp = path;
    temp += L".universal-settings.tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) { file.close(); DeleteFileW(temp.c_str()); return false; }
    }
    if (!replace_file(temp, path)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (changed) *changed = true;
    return true;
}

inline std::string section_title(const std::string& raw);

inline std::string registration(const Mod& mod, const std::vector<Row>& all, size_t index, size_t total) {
    std::string out = "{\"protocol\":1,\"mod\":{\"id\":" + quote(mod.id) + ",\"name\":" + quote(mod.name) + ",\"sync\":true";
    if (!mod.live.empty()) out += ",\"live\":" + quote(mod.live);
    if (!mod.reload_event.empty()) out += ",\"reload_event\":" + quote(mod.reload_event);
    if (mod.reload_scripts) out += ",\"reload_scripts\":true";
    if (!mod.menu_pages.empty()) {
        out += ",\"menu_pages\":[";
        for (size_t i = 0; i < mod.menu_pages.size(); ++i) out += (i ? "," : "") + quote(mod.menu_pages[i]);
        out += "]";
    }
    if (!mod.pause_entries.empty()) {
        out += ",\"pause_entries\":[";
        for (size_t i = 0; i < mod.pause_entries.size(); ++i) out += (i ? "," : "") + quote(mod.pause_entries[i]);
        out += "]";
    }
    if (mod.owns_pause_entry) out += ",\"owns_pause_entry\":true";
    out += "},\"batch\":{\"index\":" + std::to_string(index) + ",\"total\":" + std::to_string(total) + "},\"settings\":[";
    for (size_t pos = (index - 1) * chunk_rows; pos < all.size() && pos < index * chunk_rows; ++pos) {
        const auto& item = *all[pos].item;
        if (pos % chunk_rows) out += ",";
        const auto json = [&](const std::string& value) { return item.kind == Kind::list ? quote(value) : value; };
        const char* type = item.kind == Kind::integer ? "integer" : item.kind == Kind::number ? "number" : item.kind == Kind::list ? "enum" : "boolean";
        auto preset = shown(item, all[pos].preset.empty() ? item.preset : all[pos].preset).value_or(all[pos].value);
        if (item.kind == Kind::integer || item.kind == Kind::number) {
            const auto number = parse_number(preset);
            if (number) preset = shortest(std::clamp(*number, all[pos].min, all[pos].max));
        }
        const auto label = item.label.empty() ? (all[pos].label.empty() ? item.key : all[pos].label) : item.label;
        out += "{\"id\":" + quote(item.id) + ",\"label\":" + quote(label) +
            ",\"type\":\"" + type + "\",\"default\":" + json(preset) +
            ",\"value\":" + json(all[pos].value) + ",\"restart\":" + (item.restart.value_or(mod.restart) ? "true" : "false");
        if (!all[pos].category.empty()) {
            out += ",\"category\":" + quote(section_title(all[pos].category)) +
                ",\"category_id\":" + quote(all[pos].category_id);
        }
        const auto help = item.help.empty() ? all[pos].help : item.help;
        if (!help.empty()) out += ",\"description\":" + quote(help);
        if (!item.format.empty()) out += ",\"format\":" + quote(item.format);
        if (item.kind == Kind::integer || item.kind == Kind::number)
            out += ",\"min\":" + shortest(all[pos].min) + ",\"max\":" + shortest(all[pos].max) + ",\"ui_step\":" + shortest(item.step);
        if (item.fine_step > 0) out += ",\"fine_step\":" + shortest(item.fine_step);
        if (item.coarse_step > 0 && item.format != "currency") out += ",\"coarse_step\":" + shortest(item.coarse_step);
        if (item.display_factor != 1) out += ",\"display_factor\":" + shortest(item.display_factor);
        if (item.kind == Kind::list) {
            out += ",\"options\":[";
            for (size_t i = 0; i < item.options.size(); ++i) out += (i ? "," : "") + quote(item.options[i].second);
            out += "]";
        }
        out += "}";
    }
    return out + "]}";
}

inline std::string readable(const std::string& key) {
    std::string out;
    for (size_t i = 0; i < key.size(); ++i) {
        const char c = key[i];
        const auto upper = [](char x) { return x >= 'A' && x <= 'Z'; };
        if (c == '_' || c == '-' || c == '.') { if (!out.empty() && out.back() != ' ') out += ' '; continue; }
        const bool begins = i > 0 && upper(c) && (!upper(key[i - 1]) || (i + 1 < key.size() && key[i + 1] >= 'a' && key[i + 1] <= 'z'));
        if (begins && !out.empty() && out.back() != ' ') out += ' ';
        out += out.empty() && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    return out;
}

inline std::string section_title(const std::string& raw) {
    auto out = readable(raw);
    bool boundary = true;
    for (char& c : out) {
        if (c == ' ') { boundary = true; continue; }
        if (boundary && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        boundary = false;
    }
    return out;
}

// Mods without an adapter: a config file named after its plugin, and only settings that are
// spelled true/false, yes/no or on/off. A bare 1 or 0 could just as well be an amount.
inline std::vector<Mod> discover(const fs::path& root, const std::vector<fs::path>& known) {
    std::vector<Mod> out;
    std::error_code error;
    for (const char* dir : {"plugins", "mods", "mods/vicehook", "scripts"}) {
        for (fs::directory_iterator it(root / dir, error), end; !error && it != end; it.increment(error)) {
            const auto& path = it->path();
            const auto extension = lower(path.extension().string());
            if (extension != ".ini" && extension != ".toml" && extension != ".cfg") continue;
            auto plugin = path;
            const auto stem = path.stem().string();
            if (lower(stem) == "universal_settings" || lower(stem) == "universal_settings_config") continue;
            const auto script = root / "scripts" / (stem + ".luau");
            const bool script_backed = std::string(dir) == "scripts" || file_exists(script);
            if (!file_exists(plugin.replace_extension(".asi")) && !file_exists(plugin.replace_extension(".dll")) && !script_backed) continue;
            if (std::string(dir) == "scripts" && !file_exists(script)) continue;
            if (std::any_of(known.begin(), known.end(), [&](const fs::path& other) {
                    return lower(other.lexically_normal().string()) == lower(path.lexically_normal().string()); })) continue;
            std::string text;
            if (!read(path, text)) continue;
            Mod mod;
            mod.id = slug("config_" + stem);
            mod.name = readable(stem);
            mod.file = std::string(dir) + "/" + path.filename().string();
            if (file_exists(plugin)) mod.required_file = std::string(dir) + "/" + plugin.filename().string();
            mod.live = "unknown";
            if (is_vise(mod)) continue;
            mod.reload_scripts = script_backed;
            std::set<std::string> ids;
            const auto all = lines(text);
            for (const auto& line : all) {
                const auto on = line.key.empty() ? std::optional<bool>{} : word(line.value);
                if (!on || mod.switches.size() >= 512) continue;
                Switch item;
                item.key = line.key;
                item.section = line.section;
                item.id = slug(line.section.empty() ? line.key : line.section + "." + line.key);
                item.fallback = *on;
                item.preset = *on ? "true" : "false";
                const auto info = metadata(line);
                if (info.preset) {
                    const auto preset = *info.preset == "1" ? std::optional<bool>{true} :
                        *info.preset == "0" ? std::optional<bool>{false} : word(*info.preset);
                    if (preset) { item.fallback = *preset; item.preset = *preset ? "true" : "false"; }
                }
                item.label = info.label.empty() ? readable(line.key) : info.label;
                item.help = info.help;
                if (ids.insert(item.id).second) mod.switches.push_back(std::move(item));
            }
            if (!mod.switches.empty()) out.push_back(std::move(mod));
        }
        error.clear();
    }
    return out;
}

} // namespace universal::ini