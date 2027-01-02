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
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Reads and edits settings in mods' own INI/TOML files and supported Luau
// settings tables. A mod is never patched; these are the files it already reads.
namespace universal::ini {

namespace fs = std::filesystem;

enum class Kind { toggle, integer, number, list };
enum class Discovery { safe, standard, aggressive };

inline std::string lower(std::string value);
inline std::string slug(const std::string& value);
inline std::string readable(const std::string& key);
inline std::string shortest(double value);

inline std::optional<Discovery> discovery(const std::string& value) {
    const auto mode = lower(value);
    if (mode == "safe") return Discovery::safe;
    if (mode == "default") return Discovery::standard;
    if (mode == "aggressive") return Discovery::aggressive;
    return std::nullopt;
}

inline const char* discovery_name(Discovery mode) {
    return mode == Discovery::safe ? "safe" : mode == Discovery::aggressive ? "aggressive" : "default";
}

struct Switch {
    std::string id, key, label, section, help, category;
    std::string on, off; // only for settings whose two states are words, like fix/off
    std::string suffix, format;
    bool fallback = false;
    bool explicit_default = false;
    bool bool_numeric = false;
    bool discovered = false;
    bool if_present = false;
    bool option_current = false;
    bool binding = false;
    std::optional<std::string> binding_unset, binding_block;
    double bool_true = 1, bool_false = 0;
    Kind kind = Kind::toggle;
    std::string preset; // the default as the file writes it
    double min = 0, max = 0, step = 1, fine_step = 0, coarse_step = 0;
    double dollar_cap = 0;
    double display_factor = 1;
    int decimals = 0;
    bool explicit_step = false, explicit_coarse_step = false;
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
    std::string live, menu_event, reload_event, reload_plugin, format, intended_version;
    double dollar_cap = 0;
    bool invalid_dollar_cap = false;
    bool discover = true;
    bool adapter_order = false, category_tabs = false;
    bool restart = false;
    bool create = false; // the mod runs on built-in defaults without the file, so it may be missing
    bool reload_scripts = false;
    bool owns_pause_entry = false;
    std::vector<std::string> menu_pages;
    std::vector<std::string> pause_entries;
    std::vector<Switch> switches;
};
struct Row { const Switch* item; bool on; std::string value, category, category_id, label, help, preset; double min = 0, max = 0; bool missing = false; };

inline constexpr size_t chunk_rows = 32;
inline constexpr std::array<const char*, 3> plugin_dirs{"plugins", "mods", "mods/vicehook"};
inline constexpr const char* missing_binding = "Missing (restore default)";

inline std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

inline std::string lower(std::string value) {
    for (char& c : value) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return value;
}

inline std::string bounded_text(std::string text, size_t limit) {
    if (text.size() <= limit) return text;
    while (limit && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80) --limit;
    text.resize(limit);
    return text;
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
    if (lower_name == "universalsettings.asi" || lower_name == "universal_settings_bridge.asi" ||
        lower_name == "vise_core.dll" || lower_name == "vicehook.dll" ||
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
    bool quoted = false;
};

inline bool script_file(const fs::path& path) { return lower(path.extension().string()) == ".luau"; }

inline bool identifier_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

inline bool identifier_part(char c) {
    return identifier_start(c) || (c >= '0' && c <= '9');
}

inline size_t script_space(const std::string& text, size_t at) {
    while (at < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[at]))) { ++at; continue; }
        if (text.compare(at, 2, "--") != 0) break;
        at += 2;
        if (at < text.size() && text[at] == '[') {
            size_t close = at + 1;
            while (close < text.size() && text[close] == '=') ++close;
            if (close < text.size() && text[close] == '[') {
                const auto marker = "]" + std::string(close - at - 1, '=') + "]";
                const auto end = text.find(marker, close + 1);
                at = end == std::string::npos ? text.size() : end + marker.size();
                continue;
            }
        }
        const auto end = text.find('\n', at);
        at = end == std::string::npos ? text.size() : end + 1;
    }
    return at;
}

inline size_t script_string(const std::string& text, size_t at) {
    const char quote = text[at];
    if (quote == '[') {
        size_t open = at + 1;
        while (open < text.size() && text[open] == '=') ++open;
        if (open >= text.size() || text[open] != '[') return at;
        const auto marker = "]" + std::string(open - at - 1, '=') + "]";
        const auto end = text.find(marker, open + 1);
        return end == std::string::npos ? text.size() : end + marker.size();
    }
    if (quote != '\'' && quote != '"') return at;
    for (size_t pos = at + 1; pos < text.size(); ++pos) {
        if (text[pos] == '\\') { if (pos + 1 < text.size()) ++pos; }
        else if (text[pos] == quote) return pos + 1;
    }
    return text.size();
}

inline std::string script_identifier(const std::string& text, size_t& at) {
    if (at >= text.size() || !identifier_start(text[at])) return {};
    const auto start = at++;
    while (at < text.size() && identifier_part(text[at])) ++at;
    return text.substr(start, at - start);
}

inline std::string script_preceding(const std::string& text, size_t key) {
    const auto line = key == 0 ? 0 : text.rfind('\n', key - 1);
    size_t start = line == std::string::npos ? 0 : line + 1;
    if (trim(text.substr(start, key - start)).empty() == false) return {};
    std::vector<std::string> comments;
    while (start) {
        const auto end = start - 1;
        const auto previous = end ? text.rfind('\n', end - 1) : std::string::npos;
        start = previous == std::string::npos ? 0 : previous + 1;
        auto value = trim(text.substr(start, end - start));
        if (value.rfind("--", 0) != 0 || value.rfind("--!", 0) == 0 || value.rfind("--[", 0) == 0) break;
        comments.push_back(trim(value.substr(2)));
    }
    std::string out;
    for (auto it = comments.rbegin(); it != comments.rend(); ++it) { if (!out.empty()) out += '\n'; out += *it; }
    return out;
}

inline std::string script_inline_comment(const std::string& text, size_t at) {
    if (at < text.size() && (text[at] == ',' || text[at] == ';')) ++at;
    while (at < text.size() && (text[at] == ' ' || text[at] == '\t')) ++at;
    if (text.compare(at, 2, "--") != 0) return {};
    const auto newline = text.find('\n', at);
    return trim(text.substr(at + 2, (newline == std::string::npos ? text.size() : newline) - at - 2));
}

inline std::vector<Line> script_lines(const std::string& text) {
    std::vector<Line> out;
    size_t at = 0, opening = std::string::npos;
    while (at < text.size()) {
        at = script_space(text, at);
        if (at >= text.size()) break;
        if (text[at] == '\'' || text[at] == '"' || text[at] == '[') {
            const auto end = script_string(text, at);
            if (end != at) { at = end; continue; }
        }
        const auto word = script_identifier(text, at);
        if (word == "local") {
            auto next = script_space(text, at);
            if (script_identifier(text, next) == "SETTINGS") {
                next = script_space(text, next);
                if (next < text.size() && text[next] == '=') {
                    next = script_space(text, next + 1);
                    if (next < text.size() && text[next] == '{') { opening = next; break; }
                }
            }
        }
        if (word.empty()) ++at;
    }
    if (opening == std::string::npos) return out;
    at = opening + 1;
    while (at < text.size()) {
        at = script_space(text, at);
        if (at >= text.size() || text[at] == '}') break;
        if (text[at] == ',' || text[at] == ';') { ++at; continue; }
        const auto key_start = at;
        std::string key;
        if (text[at] == '[') {
            auto key_at = script_space(text, at + 1);
            if (key_at < text.size() && (text[key_at] == '\'' || text[key_at] == '"')) {
                const auto end = script_string(text, key_at);
                if (end > key_at + 1 && text[end - 1] == text[key_at]) {
                    key = text.substr(key_at + 1, end - key_at - 2);
                    key_at = script_space(text, end);
                    if (key_at < text.size() && text[key_at] == ']') at = key_at + 1;
                }
            }
        } else key = script_identifier(text, at);
        if (key.empty()) { ++at; continue; }
        at = script_space(text, at);
        if (at >= text.size() || text[at] != '=' || (at + 1 < text.size() && text[at + 1] == '=')) { ++at; continue; }
        const auto from = script_space(text, at + 1);
        auto end = from;
        int depth = 0;
        bool nested = false;
        while (end < text.size()) {
            const auto c = text[end];
            if (c == '\'' || c == '"' || c == '[') {
                const auto quoted = script_string(text, end);
                if (quoted != end) { end = quoted; continue; }
            }
            if (text.compare(end, 2, "--") == 0) {
                if (depth == 0) break;
                const auto next = script_space(text, end);
                if (next > end) { end = next; continue; }
            }
            if (depth == 0 && (c == ',' || c == ';' || c == '}')) break;
            if (c == '{' || c == '[' || c == '(') { ++depth; nested = true; }
            else if (c == '}' || c == ']' || c == ')') { if (depth) --depth; }
            ++end;
        }
        auto value_end = end;
        while (value_end > from && std::isspace(static_cast<unsigned char>(text[value_end - 1]))) --value_end;
        if (!nested && value_end > from) {
            Line line;
            line.section = "SETTINGS"; line.key = key; line.start = key_start; line.end = end;
            line.preceding = script_preceding(text, key_start);
            line.comment = script_inline_comment(text, end);
            line.value_start = from; line.value_end = value_end; line.value = text.substr(from, value_end - from);
            if (line.value.size() >= 2 && (line.value.front() == '\'' || line.value.front() == '"') &&
                line.value.back() == line.value.front()) {
                line.quoted = true; ++line.value_start; --line.value_end;
                line.value = text.substr(line.value_start, line.value_end - line.value_start);
            }
            out.push_back(std::move(line));
        }
        at = end;
        if (at < text.size() && text[at] == '}') break;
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

inline std::optional<bool> word(const std::string& value);
inline std::optional<double> parse_number(const std::string& value);

inline std::string config_key(const std::string& raw) {
    auto key = trim(raw);
    if (key.size() < 2 || (key.front() != '\'' && key.front() != '"') || key.back() != key.front()) return key;
    const auto quote = key.front();
    std::string out;
    for (size_t pos = 1; pos + 1 < key.size(); ++pos) {
        if (key[pos] == '\\' && pos + 2 < key.size() && (key[pos + 1] == quote || key[pos + 1] == '\\')) ++pos;
        out += key[pos];
    }
    return out;
}

inline std::vector<Line> lines(const std::string& text, bool manifest = false) {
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
                line.key = config_key(body.substr(0, equal));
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
                    else if (c == ';') {
                        if (manifest && lower(section) == "switch" && lower(line.key) == "help" && to > from &&
                            !std::isspace(static_cast<unsigned char>(body[to - 1]))) continue;
                        break;
                    } else if (c == '#' && (to == from || std::isspace(static_cast<unsigned char>(body[to - 1])) ||
                        std::isdigit(static_cast<unsigned char>(body[to - 1])) || word(trim(body.substr(from, to - from))))) break;
                }
                if (from == std::string::npos || from > to) from = to;
                if (to < body.size() && (body[to] == ';' || body[to] == '#')) line.comment = trim(body.substr(to + 1));
                while (to > from && (body[to - 1] == ' ' || body[to - 1] == '\t')) --to;
                if (to > from && (body[from] == '"' || body[from] == '\'') && body[to - 1] == body[from]) { line.quoted = true; ++from; --to; }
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

inline std::string preset_value(std::string value) {
    value = trim(value);
    if (value.size() >= 2 && (value.front() == '\'' || value.front() == '"') && value.back() == value.front())
        return value.substr(1, value.size() - 2);
    const auto parenthesis = value.find('(');
    if (parenthesis != std::string::npos && parenthesis > 0 && std::isspace(static_cast<unsigned char>(value[parenthesis - 1]))) {
        const auto candidate = trim(value.substr(0, parenthesis));
        if (word(candidate) || parse_number(candidate)) value = candidate;
    }
    while (!value.empty() && (value.back() == '.' || value.back() == ',' || value.back() == ';')) value.pop_back();
    return trim(value);
}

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
            if (key == "default" || key == "defaults to") { if (!value.empty()) out.preset = preset_value(value); return; }
            if (key == "description" || key == "help") { if (!value.empty()) text = value; }
        }
        const auto lower_text = lower(text);
        if (lower_text.find("default is ") == 0 || lower_text.find("defaults to ") == 0) {
            const auto value = text.substr(lower_text.find("default is ") == 0 ? 11 : 12);
            if (!value.empty()) out.preset = preset_value(value);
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
    out.help = bounded_text(out.help, 256);
    out.label = bounded_text(out.label, 256);
    return out;
}

inline std::optional<bool> word(const std::string& value) {
    const auto v = lower(value);
    if (v == "true" || v == "yes" || v == "on") return true;
    if (v == "false" || v == "no" || v == "off") return false;
    return std::nullopt;
}

struct BooleanHint { bool zero, one; };

inline std::optional<BooleanHint> boolean_states(const Line& line) {
    if (line.quoted || (line.value != "0" && line.value != "1")) return std::nullopt;
    const auto text = lower(line.preceding + " " + line.comment);
    std::optional<bool> zero, one;
    for (size_t pos = 0; pos < text.size(); ++pos) {
        if ((text[pos] != '0' && text[pos] != '1') || (pos && (std::isalnum(static_cast<unsigned char>(text[pos - 1])) || text[pos - 1] == '_')) ||
            (pos + 1 < text.size() && (std::isalnum(static_cast<unsigned char>(text[pos + 1])) || text[pos + 1] == '_'))) continue;
        auto at = pos + 1;
        while (at < text.size() && (std::isspace(static_cast<unsigned char>(text[at])) || text[at] == '=' || text[at] == ':' || text[at] == '-')) ++at;
        const auto token = [&]() {
            const auto start = at;
            while (at < text.size() && std::isalpha(static_cast<unsigned char>(text[at]))) ++at;
            return text.substr(start, at - start);
        };
        auto next = token();
        if (next == "is" || next == "means" || next == "for" || next == "to" || next == "turns" || next == "turn" || next == "sets" || next == "set") {
            while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) ++at;
            next = token();
        }
        std::optional<bool> state;
        if (next == "on" || next == "enabled" || next == "enable" || next == "enables" || next == "true") state = true;
        if (next == "off" || next == "disabled" || next == "disable" || next == "disables" || next == "false") state = false;
        if (!state) continue;
        auto& seen = text[pos] == '0' ? zero : one;
        if (seen && *seen != *state) return std::nullopt;
        seen = *state;
    }
    if (!zero || !one || *zero == *one) return std::nullopt;
    return BooleanHint{*zero, *one};
}

inline std::optional<bool> boolean_hint(const Line& line) {
    const auto states = boolean_states(line);
    if (!states) return std::nullopt;
    return line.value == "1" ? states->one : states->zero;
}

inline bool boolean_key(const std::string& key) {
    std::string normalized;
    for (size_t i = 0; i < key.size(); ++i) {
        const auto c = key[i];
        if (i && c >= 'A' && c <= 'Z' && key[i - 1] >= 'a' && key[i - 1] <= 'z') normalized += '_';
        normalized += c == '-' || c == '.' || c == ' ' ? '_' : c;
    }
    normalized = lower(normalized);
    const std::string name = "_" + normalized + "_";
    for (const auto& token : {"_enabled_", "_disabled_", "_enable_", "_disable_", "_toggle_", "_active_", "_inactive_",
        "_show_", "_hide_", "_visible_", "_visibility_", "_allow_", "_use_", "_using_", "_debug_", "_notify_", "_notifications_",
        "_skip_", "_force_", "_autosave_", "_autostart_"}) if (name.find(token) != std::string::npos) return true;
    return name.find("_is_") == 0 || name.find("_has_") == 0 || name.find("_can_") == 0 || name.find("_should_") == 0;
}

inline std::optional<std::pair<double, double>> numeric_range(const Line& line) {
    auto text = lower(line.preceding + " " + line.comment);
    for (const auto& dash : {"\xE2\x80\x93", "\xE2\x80\x94"}) {
        for (auto at = text.find(dash); at != std::string::npos; at = text.find(dash, at + 1)) text.replace(at, 3, "-");
    }
    static const std::string number = R"([+-]?(?:[0-9]+(?:\.[0-9]+)?|\.[0-9]+))";
    static const std::regex range(R"((?:\b(?:range|from|between)\s*[:=]?\s*)?()" + number + R"()\s*(?:to|through|\.\.|-)\s*()" + number + R"())");
    static const std::regex minimum(R"(\bmin(?:imum)?\s*[:=]?\s*()" + number + R"())");
    static const std::regex maximum(R"(\bmax(?:imum)?\s*[:=]?\s*()" + number + R"())");
    std::smatch match;
    if (std::regex_search(text, match, range)) {
        const auto min = parse_number(match[1].str()), max = parse_number(match[2].str());
        if (min && max && *min < *max) return std::pair{*min, *max};
    }
    std::smatch low, high;
    if (std::regex_search(text, low, minimum) && std::regex_search(text, high, maximum)) {
        const auto min = parse_number(low[1].str()), max = parse_number(high[1].str());
        if (min && max && *min < *max) return std::pair{*min, *max};
    }
    return std::nullopt;
}

inline std::optional<double> numeric_step(const Line& line) {
    const auto text = lower(line.preceding + " " + line.comment);
    static const std::regex step(R"(\b(?:step|increment)\s*[:=]?\s*([+-]?(?:[0-9]+(?:\.[0-9]+)?|\.[0-9]+)))");
    std::smatch match;
    if (std::regex_search(text, match, step)) if (const auto value = parse_number(match[1].str()); value && *value > 0) return value;
    return std::nullopt;
}

inline int decimals(const std::string& value);
inline double default_step(Kind kind, double min, double max, double preset);

inline std::optional<Switch> infer_setting(const Line& line, Discovery mode) {
    if (line.key.empty() || line.header) return std::nullopt;
    const auto info = metadata(line);
    const auto states = mode == Discovery::safe ? std::optional<BooleanHint>{} : boolean_states(line);
    auto on = word(line.value);
    if (!on && states) on = boolean_hint(line);
    if (mode == Discovery::aggressive && !on && !line.quoted && (line.value == "0" || line.value == "1") &&
        boolean_key(line.key)) on = line.value == "1";
    const auto raw = line.value.size() > 1 && line.value.back() == '%' ? trim(line.value.substr(0, line.value.size() - 1)) : line.value;
    const auto current = parse_number(raw);
    auto range = mode == Discovery::aggressive && current && !line.quoted ? numeric_range(line) : std::optional<std::pair<double, double>>{};
    if (mode == Discovery::aggressive && current && !line.quoted && !range && line.value.back() == '%' &&
        *current >= 0 && *current <= 100) range = std::pair{0.0, 100.0};
    if (range && *current >= range->first && *current <= range->second &&
        !(on && range->first == 0 && range->second == 1)) {
        Switch item;
        item.key = line.key; item.section = line.section; item.id = slug(line.section.empty() ? line.key : line.section + "." + line.key);
        item.label = info.label.empty() ? readable(line.key) : info.label; item.help = info.help;
        item.min = range->first; item.max = range->second;
        const auto step = numeric_step(line);
        const bool whole = current && *current == std::floor(*current) && range->first == std::floor(range->first) &&
            range->second == std::floor(range->second) && (!step || *step == std::floor(*step)) && decimals(raw) == 0;
        item.kind = whole ? Kind::integer : Kind::number;
        item.preset = shortest(*current);
        if (info.preset) if (const auto preset = parse_number(*info.preset); preset && *preset >= item.min && *preset <= item.max) {
            item.preset = shortest(*preset); item.explicit_default = true;
        }
        item.step = step.value_or(default_step(item.kind, item.min, item.max, *current));
        item.explicit_step = step.has_value();
        item.decimals = std::max(decimals(raw), decimals(shortest(item.step)));
        if (line.value.back() == '%') item.suffix = "%";
        if (!item.explicit_default) {
            const std::string hint = "Range found in config comments; default uses the current value.";
            if (item.help.size() + hint.size() + 1 > 256) item.help = bounded_text(item.help, 256 - hint.size() - 1);
            item.help += (item.help.empty() ? "" : " ") + hint;
        }
        return item;
    }
    if (!on) return std::nullopt;
    Switch item;
    item.key = line.key; item.section = line.section; item.id = slug(line.section.empty() ? line.key : line.section + "." + line.key);
    item.label = info.label.empty() ? readable(line.key) : info.label; item.help = info.help;
    if (states) { item.on = states->one ? "1" : "0"; item.off = states->one ? "0" : "1"; }
    auto preset = *on;
    if (info.preset) {
        if (*info.preset == "1") preset = states ? states->one : true;
        else if (*info.preset == "0") preset = states ? states->zero : false;
        else if (const auto documented = word(*info.preset)) preset = *documented;
    }
    item.fallback = preset;
    item.preset = states ? (preset ? item.on : item.off) : preset ? "true" : "false";
    return item;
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

inline double default_coarse_step(Kind kind, double min, double max, double step, double requested = 0) {
    const auto span = max - min;
    if (!std::isfinite(step) || step <= 0 || !std::isfinite(span) || span <= 0) return step;
    const auto minimum = span * 0.05;
    if (requested >= minimum && requested >= step) return requested;
    const auto target = requested > 0 ? std::max(requested, minimum) :
        std::max(minimum, std::min(step * 10, span * 0.2));
    const auto unit = kind == Kind::integer ? std::max(1.0, std::ceil(step)) : step;
    auto coarse = std::max(step, std::round(target / unit) * unit);
    if (coarse < minimum - 1e-9) coarse = std::ceil(minimum / unit - 1e-9) * unit;
    if (kind == Kind::integer && step == 1 && requested <= 0 && target > 10) {
        const auto power = std::pow(10.0, std::floor(std::log10(target)));
        coarse = std::max(coarse, std::ceil(target / power - 1e-9) * power);
    }
    if (requested <= 0 && coarse == step && span >= step * 4) coarse = std::min(span, step * 2);
    return std::min(std::max(step, span), coarse);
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
        if (item.option_current && !raw.empty()) return raw;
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
        if (item.binding && value == missing_binding) return std::nullopt;
        if (item.option_current && value == old) return old;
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

class LineIndex {
public:
    explicit LineIndex(const std::vector<Line>& lines) {
        for (const auto& line : lines) if (!line.key.empty()) {
            const auto key = lower(line.key);
            const auto section = lower(line.section);
            exact_.try_emplace({section, key}, &line);
            first_.try_emplace(key, &line);
        }
    }

    const Line* find(const Switch& item) const {
        const auto key = lower(item.key);
        if (item.section.empty()) {
            const auto found = first_.find(key);
            return found == first_.end() ? nullptr : found->second;
        }
        const auto found = exact_.find({lower(item.section), key});
        return found == exact_.end() ? nullptr : found->second;
    }

private:
    std::map<std::pair<std::string, std::string>, const Line*> exact_;
    std::map<std::string, const Line*> first_;
};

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
    for (const auto& line : lines(text, true)) {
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
            else if (key == "order") mod.adapter_order = value == "adapter";
            else if (key == "tabs") mod.category_tabs = value == "categories";
            else if (key == "dollar_cap") {
                const auto cap = parse_number(value);
                if (cap && *cap > 0) mod.dollar_cap = *cap;
                else mod.invalid_dollar_cap = true;
            }
            else if (key == "reload_event") mod.reload_event = value;
            else if (key == "menu_event") mod.menu_event = value;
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
            else if (key == "category") item.category = value;
            else if (key == "on") item.on = value;
            else if (key == "off") item.off = value;
            else if (key == "default") { item.fallback = yes; item.preset = value; item.explicit_default = true; }
            else if (key == "help") item.help = value;
            else if (key == "suffix") item.suffix = value;
            else if (key == "format") item.format = value;
            else if (key == "bool_numeric") item.bool_numeric = yes;
            else if (key == "if_present") item.if_present = yes;
            else if (key == "option_current") item.option_current = yes;
            else if (key == "binding") item.binding = yes;
            else if (key == "binding_unset") item.binding_unset = value;
            else if (key == "binding_block") item.binding_block = value;
            else if (key == "options" && value == "keys") {
                item.binding = true;
                item.options.emplace_back("none", "None");
                for (char letter = 'A'; letter <= 'Z'; ++letter) item.options.emplace_back(std::string(1, letter), std::string(1, letter));
                for (char digit = '0'; digit <= '9'; ++digit) item.options.emplace_back(std::string(1, digit), std::string(1, digit));
                for (int function = 1; function <= 24; ++function) item.options.emplace_back("F" + std::to_string(function), "F" + std::to_string(function));
                for (int numpad = 0; numpad <= 9; ++numpad) item.options.emplace_back("NUMPAD" + std::to_string(numpad), "Numpad " + std::to_string(numpad));
                for (const auto& special : {"INSERT", "DELETE", "HOME", "END", "PAGEUP", "PAGEDOWN", "PAUSE", "SCROLLLOCK"})
                    item.options.emplace_back(special, special);
            }
            else if (key == "options" && value == "buttons") {
                item.binding = true;
                for (const auto& button : std::vector<std::pair<std::string, std::string>>{
                    {"none", "None"}, {"A", "A"}, {"B", "B"}, {"X", "X"}, {"Y", "Y"}, {"LB", "LB"}, {"RB", "RB"},
                    {"LT", "LT"}, {"RT", "RT"}, {"DPAD_UP", "D-pad Up"}, {"DPAD_DOWN", "D-pad Down"},
                    {"DPAD_LEFT", "D-pad Left"}, {"DPAD_RIGHT", "D-pad Right"}, {"MENU", "Menu"}, {"VIEW", "View"},
                    {"LS", "L3"}, {"RS", "R3"}}) item.options.push_back(button);
            }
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
                if (coarse && *coarse > 0) { item.coarse_step = *coarse; item.explicit_coarse_step = true; }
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
            if (item.binding_unset || item.binding_block) item.binding = true;
            if (item.binding && item.kind != Kind::list) item.invalid = true;
            const auto binding_option = [&](const std::optional<std::string>& raw, const char* label) {
                if (!raw || std::any_of(item.options.begin(), item.options.end(), [&](const auto& option) { return option.first == *raw; })) return;
                item.options.emplace_back(*raw, label);
            };
            binding_option(item.binding_unset, "Unbound");
            binding_option(item.binding_block, "Blocked");
            if (item.binding && !item.preset.empty() &&
                std::none_of(item.options.begin(), item.options.end(), [&](const auto& option) { return lower(option.first) == lower(item.preset); }))
                item.options.emplace_back(item.preset, item.preset);
            if (item.binding && (item.options.size() >= 128 ||
                std::any_of(item.options.begin(), item.options.end(), [](const auto& option) { return option.second == missing_binding; }))) item.invalid = true;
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
    std::vector<const char*> preferred;
    bool installed = required.empty();
    for (const auto& proof : required) for (const char* dir : plugin_dirs) if (file_exists(resolve(root, at(proof, dir)))) {
        installed = true;
        if (proof.find("{dir}") != std::string::npos && std::find(preferred.begin(), preferred.end(), dir) == preferred.end()) preferred.push_back(dir);
    }
    if (!installed) return std::nullopt;
    for (const auto& candidate : files) {
        std::vector<const char*> dirs;
        if (candidate.find("{dir}") != std::string::npos) dirs = preferred;
        for (const char* dir : plugin_dirs) if (std::find(dirs.begin(), dirs.end(), dir) == dirs.end()) dirs.push_back(dir);
        for (const char* dir : dirs) {
            const auto file = resolve(root, at(candidate, dir));
            if (!file.empty() && (file_exists(file) || (mod.create && !required.empty()))) return file;
        }
    }
    return std::nullopt;
}

inline std::vector<Line> config_lines(const Mod& mod, const std::string& text) {
    return script_file(mod.file) ? script_lines(text) : lines(text);
}

inline bool discover_settings(Mod& mod, const std::vector<Line>& all, Discovery mode = Discovery::standard) {
    if (!mod.discover) return false;
    std::set<std::string> keys, ids;
    for (const auto& item : mod.switches) {
        if (item.discovered) continue;
        keys.insert(lower(item.section) + "\x1f" + lower(item.key));
        ids.insert(lower(item.id));
    }
    std::vector<Switch> discovered;
    for (const auto& line : all) {
        if (line.key.empty() || line.header || (line.quoted && script_file(mod.file))) continue;
        auto inferred = infer_setting(line, mode);
        if (!inferred) continue;
        if (keys.contains("\x1f" + lower(line.key)) ||
            !keys.insert(lower(line.section) + "\x1f" + lower(line.key)).second) continue;
        const auto id = slug(line.section.empty() ? line.key : line.section + "." + line.key);
        if (!ids.insert(lower(id)).second) continue;
        auto item = std::move(*inferred);
        item.discovered = true;
        discovered.push_back(std::move(item));
    }
    auto old = mod.switches.begin();
    size_t index = 0;
    for (; old != mod.switches.end(); ++old) if (old->discovered) {
        if (index >= discovered.size()) break;
        const auto& next = discovered[index++];
        if (old->id != next.id || old->key != next.key || old->section != next.section || old->kind != next.kind ||
            old->label != next.label || old->help != next.help || old->preset != next.preset || old->min != next.min ||
            old->max != next.max || old->step != next.step || old->on != next.on || old->off != next.off) break;
    }
    if (old == mod.switches.end() && index == discovered.size()) return false;
    std::erase_if(mod.switches, [](const auto& item) { return item.discovered; });
    mod.switches.insert(mod.switches.end(), discovered.begin(), discovered.end());
    return true;
}

inline bool discover_settings(Mod& mod, const std::string& text, Discovery mode = Discovery::standard) {
    return mod.discover && discover_settings(mod, config_lines(mod, text), mode);
}

inline std::vector<Row> rows(const Mod& mod, const std::vector<Line>& all) {
    std::vector<Row> out;
    const LineIndex index(all);
    struct Located { const Switch* item; const Line* line; size_t order; };
    std::vector<Located> found;
    for (const auto& item : mod.switches) {
        if (item.key.empty() || item.invalid) continue;
        const auto* line = index.find(item);
        if (!line && (item.if_present || script_file(mod.file))) continue;
        found.push_back({&item, line, found.size()});
    }
    if (!mod.adapter_order) std::stable_sort(found.begin(), found.end(), [](const Located& a, const Located& b) {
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
        const bool missing = !line && item.binding && item.kind == Kind::list &&
            std::none_of(item.options.begin(), item.options.end(), [](const auto& option) { return option.second == missing_binding; });
        const auto category = !item.category.empty() ? item.category : line && !line->heading.empty() ? line->heading : item.section;
        const auto category_id = !item.category.empty() ? "adapter" + lower(item.category) : line && !line->category_id.empty() ? line->category_id :
            item.section.empty() ? std::string{} : "section" + lower(item.section) + ":1";
        const auto info = line && (!item.discovered && (item.label.empty() || item.help.empty() || !item.explicit_default)) ?
            metadata(*line) : Metadata{};
        const auto label = item.label.empty() ? info.label : std::string{};
        auto help = item.help.empty() ? info.help : std::string{};
        if (missing) {
            const std::string hint = "Key is missing; Restore Default adds it without changing other settings.";
            if (help.size() + hint.size() + 1 > 256) help = bounded_text(help, 256 - hint.size() - 1);
            help += (help.empty() ? "" : " ") + hint;
        }
        const auto preset = !item.explicit_default && info.preset && shown(item, *info.preset, max, min) ? *info.preset : std::string{};
        out.push_back({&item, *value == "true", missing ? missing_binding : *value, category, category_id, label, help, preset, min, max, missing});
    }
    return out;
}

inline std::vector<Row> rows(const Mod& mod, const std::string& text) {
    return rows(mod, config_lines(mod, text));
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

inline std::vector<std::pair<size_t, size_t>> batch_ranges(const std::vector<Row>& rows) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t from = 0, cost = 0;
    for (size_t pos = 0; pos < rows.size(); ++pos) {
        const auto& row = rows[pos];
        size_t next = 14 + row.item->options.size();
        if (row.missing || (row.item->option_current && !row.value.empty() &&
            std::none_of(row.item->options.begin(), row.item->options.end(), [&](const auto& option) { return option.second == row.value; }))) ++next;
        if (pos > from && (pos - from >= chunk_rows || cost + next > 360)) {
            out.emplace_back(from, pos); from = pos; cost = 0;
        }
        cost += next;
    }
    if (from < rows.size()) out.emplace_back(from, rows.size());
    return out;
}

inline std::string registration(const Mod& mod, const std::vector<Row>& all, size_t index, size_t total,
    std::optional<std::pair<size_t, size_t>> range = {}) {
    std::string out = "{\"protocol\":1,\"mod\":{\"id\":" + quote(mod.id) + ",\"name\":" + quote(mod.name) + ",\"sync\":true";
    if (mod.category_tabs) out += ",\"category_tabs\":true";
    if (!mod.live.empty()) out += ",\"live\":" + quote(mod.live);
    if (!mod.menu_event.empty()) out += ",\"menu_event\":" + quote(mod.menu_event);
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
    const auto from = range ? range->first : (index - 1) * chunk_rows;
    const auto to = range ? range->second : std::min(all.size(), index * chunk_rows);
    for (size_t pos = from; pos < all.size() && pos < to; ++pos) {
        const auto& item = *all[pos].item;
        if (pos != from) out += ",";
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
        if (!help.empty()) out += ",\"description\":" + quote(bounded_text(help, 256));
        if (!item.format.empty()) out += ",\"format\":" + quote(item.format);
        if (item.kind == Kind::integer || item.kind == Kind::number)
            out += ",\"min\":" + shortest(all[pos].min) + ",\"max\":" + shortest(all[pos].max) + ",\"ui_step\":" + shortest(item.step);
        if (item.fine_step > 0) out += ",\"fine_step\":" + shortest(item.fine_step);
        if ((item.kind == Kind::integer || item.kind == Kind::number) && item.format != "currency") {
            const auto requested = item.explicit_coarse_step ? item.coarse_step :
                item.format == "dollars" && item.display_factor == 1000 && item.step < 1000 ? 1000 : 0;
            const auto coarse = default_coarse_step(item.kind, all[pos].min, all[pos].max, item.step, requested);
            if (coarse > 0) out += ",\"coarse_step\":" + shortest(coarse);
        }
        if (item.display_factor != 1) out += ",\"display_factor\":" + shortest(item.display_factor);
        if (item.kind == Kind::list) {
            out += ",\"options\":[";
            for (size_t i = 0; i < item.options.size(); ++i) out += (i ? "," : "") + quote(item.options[i].second);
            if (item.option_current && !all[pos].value.empty() &&
                !all[pos].missing && std::none_of(item.options.begin(), item.options.end(), [&](const auto& option) { return option.second == all[pos].value; })) {
                if (!item.options.empty()) out += ",";
                out += quote(all[pos].value);
            }
            if (all[pos].missing) {
                if (!item.options.empty()) out += ",";
                out += quote(missing_binding);
            }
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
inline std::vector<Mod> discover(const fs::path& root, const std::vector<fs::path>& known, Discovery mode = Discovery::standard) {
    std::vector<Mod> out;
    std::error_code error;
    std::set<std::string> seen_mods;
    std::vector<fs::path> dirs{"plugins", "mods", "mods/vicehook", "scripts"};
    for (fs::directory_iterator package(root / "packages", error), end; !error && package != end; package.increment(error)) {
        if (!package->is_directory()) continue;
        const auto relative = fs::path("packages") / package->path().filename();
        for (const char* dir : {"plugins", "mods", "scripts"}) dirs.push_back(relative / dir);
    }
    for (const auto& dir : dirs) {
        const auto relative = dir.generic_string();
        const bool package = dir.begin() != dir.end() && *dir.begin() == "packages";
        const auto scripts = package ? dir.parent_path() / "scripts" : fs::path("scripts");
        for (fs::directory_iterator it(root / dir, error), end; !error && it != end; it.increment(error)) {
            const auto& path = it->path();
            const auto extension = lower(path.extension().string());
            if (extension != ".ini" && extension != ".toml" && extension != ".cfg") continue;
            auto plugin = path;
            const auto stem = path.stem().string();
            if (lower(stem) == "universalsettings" || lower(stem) == "universal_settings" ||
                lower(stem) == "universal_settings_config" || seen_mods.contains(lower(stem))) continue;
            const auto script = root / scripts / (stem + ".luau");
            const bool script_backed = dir.filename() == "scripts" || file_exists(script);
            if (!file_exists(plugin.replace_extension(".asi")) && !file_exists(plugin.replace_extension(".dll")) && !script_backed) continue;
            if (dir.filename() == "scripts" && !file_exists(script)) continue;
            if (std::any_of(known.begin(), known.end(), [&](const fs::path& other) {
                    return lower(other.lexically_normal().string()) == lower(path.lexically_normal().string()); })) continue;
            std::string text;
            if (!read(path, text)) continue;
            Mod mod;
            mod.id = slug("config_" + stem);
            mod.name = readable(stem);
            mod.file = relative + "/" + path.filename().string();
            if (file_exists(plugin)) mod.required_file = relative + "/" + plugin.filename().string();
            mod.live = "unknown";
            if (is_vise(mod)) continue;
            mod.reload_scripts = script_backed;
            std::set<std::string> ids;
            const auto all = lines(text);
            for (const auto& line : all) {
                auto inferred = infer_setting(line, mode);
                if (!inferred || mod.switches.size() >= 512) continue;
                auto item = std::move(*inferred);
                if (ids.insert(item.id).second) mod.switches.push_back(std::move(item));
            }
            if (!mod.switches.empty()) { seen_mods.insert(lower(stem)); out.push_back(std::move(mod)); }
        }
        error.clear();
    }
    return out;
}

} // namespace universal::ini