#pragma once

#include <vise/game_ui.hpp>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ini_adapter.hpp"
#include "json.hpp"
#include "controller.hpp"

// Individual mod pages in GTA VI's own Settings screen, through VISE's native Settings Pages.
namespace universal::page {

inline constexpr size_t max_tabs = 8, max_tab_rows = 128, max_rows = 512; // VISE's own limits
inline constexpr size_t safe_tab_rows = 64; // Keep large native pages below the game's row-maker assertion.
inline constexpr size_t preferred_tab_rows = 24;
inline constexpr size_t max_help_bytes = 255; // VISE's native text limit, including button and line-break tokens.
inline constexpr const char* menu_action = "@menu_event";

inline std::string format_help(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        if ((c == '.' || c == ';') && i + 1 < text.size() && text[i + 1] == ' ') {
            const auto next = i + 2 < text.size() ? static_cast<unsigned char>(text[i + 2]) : 0;
            const bool sentence = c == '.' && (std::isupper(next) || next >= 0x80);
            const auto word = text.rfind(' ', i == 0 ? 0 : i - 1);
            const auto tail = text.substr(word == std::string::npos ? 0 : word + 1, i - (word == std::string::npos ? 0 : word + 1));
            const bool abbreviation = c == '.' && (tail == "e.g" || tail == "i.e" || tail == "vs" || tail == "etc" || tail == "Mr" || tail == "Dr" || tail == "St");
            if ((c == ';' || sentence) && !abbreviation && (c == ';' || tail.size() > 1)) {
                if (c == '.') out += c;
                out += "~n~"; ++i;
                continue;
            }
        }
        out += c;
    }
    return out;
}

inline std::string bounded_help(const std::string& text, size_t limit) {
    if (text.size() <= limit) return text;
    if (limit < 3) return {};
    auto cut = ini::bounded_text(text, limit - 3).size();
    for (size_t from = 0; from < cut;) {
        const auto open = text.find('~', from);
        if (open == std::string::npos || open >= cut) break;
        const auto close = text.find('~', open + 1);
        if (close == std::string::npos) break;
        if (close >= cut) { cut = open; break; }
        from = close + 1;
    }
    const auto space = text.rfind(' ', cut - 1);
    if (space != std::string::npos && space >= cut / 2) cut = space;
    while (cut && (text[cut - 1] == ' ' || text[cut - 1] == '\n')) --cut;
    return text.substr(0, cut) + "...";
}

inline size_t help_separator(const std::string& first, bool blank) {
    if (first.empty() || first.ends_with("~n~~n~")) return 0;
    if (first.ends_with("~n~")) return blank ? 3 : 0;
    return blank ? 6 : 3;
}

inline std::string join_help(const std::string& first, const std::string& second, bool blank = false) {
    if (first.empty()) return second;
    if (second.empty()) return first;
    const auto separator = help_separator(first, blank);
    return first + (separator == 6 ? "~n~~n~" : separator == 3 ? "~n~" : "") + second;
}

inline double slider_number(double value) {
    const auto rounded = std::strtod(ini::number(value, 6).c_str(), nullptr);
    return rounded == 0 ? 0 : rounded;
}

inline double slider_float(float value) {
    return slider_number(value);
}

inline std::string prompt_amount(double value) {
    const auto amount = ini::shortest(value);
    if (amount.size() <= 16 && (value == 0 || std::fabs(value) >= 0.000001)) return amount;
    char compact[32];
    std::snprintf(compact, sizeof(compact), "%.6g", value);
    return compact;
}

inline std::string currency_label(double value) {
    const bool negative = value < 0;
    const double amount = std::fabs(value);
    for (const auto& [scale, suffix] : std::vector<std::pair<double, char>>{{1e9, 'B'}, {1e6, 'M'}, {1e3, 'K'}}) {
        if (amount < scale) continue;
        const auto scaled = std::round(amount / scale * 1000) / 1000;
        if (std::fabs(scaled * scale - amount) < 0.0001) return (negative ? "-$" : "$") + ini::shortest(scaled) + suffix;
        break;
    }
    const auto whole = ini::number(amount, 0);
    std::string grouped;
    for (size_t i = 0; i < whole.size(); ++i) {
        if (i && (whole.size() - i) % 3 == 0) grouped += ',';
        grouped += whole[i];
    }
    return (negative ? "-$" : "$") + grouped;
}

inline std::string dollar_amount(double value) {
    const auto rounded = std::round(value);
    const auto whole = ini::number(std::fabs(rounded), 0);
    std::string grouped;
    for (size_t i = 0; i < whole.size(); ++i) {
        if (i && (whole.size() - i) % 3 == 0) grouped += ',';
        grouped += whole[i];
    }
    return (rounded < 0 ? "-$" : "$") + grouped;
}

inline std::optional<double> currency_value(const std::string& label) {
    auto text = label;
    if (text.rfind("-$", 0) == 0) text.erase(0, 2);
    else if (text.rfind("$", 0) == 0) text.erase(0, 1);
    else return std::nullopt;
    double scale = 1;
    if (!text.empty()) {
        const auto suffix = text.back();
        if (suffix == 'K' || suffix == 'M' || suffix == 'B') {
            scale = suffix == 'K' ? 1e3 : suffix == 'M' ? 1e6 : 1e9;
            text.pop_back();
        }
    }
    text.erase(std::remove(text.begin(), text.end(), ','), text.end());
    const auto value = ini::parse_number(text);
    if (!value) return std::nullopt;
    return *value * scale * (label.rfind("-$", 0) == 0 ? -1 : 1);
}

inline std::vector<double> currency_options(double min, double max, double step, double current, double preset) {
    std::set<double> values;
    const auto add = [&](double value) {
        if (std::isfinite(value) && value >= min && value <= max) values.insert(value);
    };
    add(min); add(max); add(current); add(preset);
    for (double scale = 1; scale <= max; scale *= 10) for (const double factor : {1.0, 2.5, 5.0}) add(scale * factor);
    if (step > 0) for (const double center : {current, preset}) {
        const auto base = std::floor(center / step) * step;
        for (int offset = -3; offset <= 3; ++offset) {
            add(base + offset * step);
            add(center + offset * step);
        }
    }
    return {values.begin(), values.end()};
}

struct Row {
    std::string id, label, help, category, category_id, menu_row, target;
    uint32_t kind = VISE_SETTINGS_ROW_BOOL;
    double value = 0, preset = 0, min = 0, max = 0, step = 1, fine_step = 0, coarse_step = 0; // lists count from 0
    double display_factor = 1;
    bool whole = false;
    bool dollars = false;
    std::vector<std::string> options;
    std::vector<double> choice_values;
};
struct Mod { std::string id, name, live; bool restart = false, owns_pause_entry = false, category_tabs = false; std::vector<Row> rows; std::vector<std::string> pause_entries; };
struct Change { std::string mod, setting, value; bool text = false; std::string menu_row; };
struct Part { const Mod* mod; size_t from, to; };
using Tab = std::vector<Part>;

inline std::string tab_group(const std::string& category) {
    const auto colon = category.find(':');
    return colon == std::string::npos ? std::string{} : ini::lower(ini::trim(category.substr(0, colon)));
}

inline std::vector<Tab> pack(const Mod& mod, size_t target, bool split_sections) {
    std::vector<Tab> tabs;
    const auto key = [](const Row& row) { return row.category_id.empty() ? row.category : row.category_id; };
    size_t from = 0, used = 0;
    std::string previous_group;
    while (from < mod.rows.size() && tabs.size() < max_tabs) {
        size_t to = from + 1;
        while (to < mod.rows.size() && key(mod.rows[from]) == key(mod.rows[to])) ++to;
        const auto length = to - from;
        const auto group = tab_group(mod.rows[from].category);
        const auto next_group = to < mod.rows.size() ? tab_group(mod.rows[to].category) : std::string{};
        const bool boundary = !group.empty() && !previous_group.empty() && group != previous_group;
        const bool small_before_boundary = !next_group.empty() && group != next_group && length <= 4 &&
            used + length <= target + 4;
        const auto limit = small_before_boundary ? target + 4 : target;
        if (used && (boundary || (length <= target && used + length > limit) || (length > target && length <= safe_tab_rows))) {
            tabs.emplace_back();
            used = 0;
        }
        while (from < to && tabs.size() < max_tabs) {
            if (tabs.empty() || used >= limit) { tabs.emplace_back(); used = 0; }
            const auto end = std::min(to, from + limit - used);
            tabs.back().push_back({&mod, from, end});
            used += end - from;
            from = end;
            if (!split_sections && from < to && used >= limit) {
                // A section larger than the preferred size stays whole when it fits the safety cap.
                if (length > target && length <= safe_tab_rows) {
                    const auto remaining = std::min(to - from, safe_tab_rows - used);
                    if (remaining) {
                        const auto end_section = from + remaining;
                        tabs.back().back().to = end_section;
                        used += remaining;
                        from = end_section;
                    }
                }
            }
        }
        previous_group = group;
    }
    return tabs;
}

// Prefer smaller, navigable tabs; relax only when needed to keep every setting within VISE's eight tabs.
inline std::vector<Tab> layout(const Mod& mod) {
    if (mod.category_tabs) {
        std::vector<Tab> tabs;
        for (size_t from = 0; from < mod.rows.size();) {
            const auto key = mod.rows[from].category_id.empty() ? mod.rows[from].category : mod.rows[from].category_id;
            size_t to = from + 1;
            while (to < mod.rows.size() && (mod.rows[to].category_id.empty() ? mod.rows[to].category : mod.rows[to].category_id) == key) ++to;
            if (to - from > safe_tab_rows || tabs.size() == max_tabs) break;
            tabs.push_back({{&mod, from, to}});
            from = to;
            if (from == mod.rows.size()) return tabs;
        }
    }
    auto tabs = pack(mod, preferred_tab_rows, false);
    size_t covered = 0;
    for (const auto& tab : tabs) for (const auto& part : tab) covered += part.to - part.from;
    if (tabs.size() <= max_tabs && covered == mod.rows.size()) return tabs;
    tabs = pack(mod, safe_tab_rows, true);
    covered = 0;
    for (const auto& tab : tabs) for (const auto& part : tab) covered += part.to - part.from;
    if (tabs.size() <= max_tabs && covered == mod.rows.size()) return tabs;
    tabs.clear();
    for (size_t from = 0; from < mod.rows.size() && tabs.size() < max_tabs; from += safe_tab_rows)
        tabs.push_back({{&mod, from, std::min(mod.rows.size(), from + safe_tab_rows)}});
    return tabs;
}

inline std::string short_tab_label(std::string text, size_t limit = 18) {
    if (text.size() <= limit) return text;
    auto cut = limit;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    const auto space = text.rfind(' ', cut - 1);
    if (space != std::string::npos && space >= 4 && cut - space > 4) {
        text.resize(cut - 1);
        text += '.';
        return text;
    }
    if (space != std::string::npos && space >= 4) cut = space;
    text.resize(cut);
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (space == std::string::npos && text.size() >= 4) { text.pop_back(); text += '.'; }
    return text;
}

inline std::string tab_category(const std::string& category) {
    const auto colon = category.find(':');
    if (colon == std::string::npos) return category;
    const auto group = ini::lower(ini::trim(category.substr(0, colon)));
    if (group == "simple") return ini::trim(category.substr(colon + 1));
    if (group == "advanced") return "Advanced";
    return category;
}

inline std::vector<std::string> tab_labels(const Mod& mod, const std::vector<Tab>& tabs) {
    if (tabs.size() == 1) return {"Settings"};
    std::vector<std::string> labels;
    std::set<std::string> used;
    std::string previous;
    for (size_t index = 0; index < tabs.size(); ++index) {
        const auto& tab = tabs[index];
        if (tab.empty()) { labels.push_back("Settings " + std::to_string(index + 1)); continue; }
        const auto& first = mod.rows[tab.front().from];
        const auto& last = mod.rows[tab.back().to - 1];
        const auto category = first.category.empty() ? "Settings" : first.category;
        const auto generic = category == "Settings";
        auto base = generic ? mod.name : tab_category(category);
        if (base == "Shape") {
            for (const auto& part : tab) for (size_t row = part.from; row < part.to; ++row)
                if (mod.rows[row].category.find("Smoke") != std::string::npos) { base = "Shape / Smoke"; break; }
        }
        const auto current = first.category_id.empty() ? category : first.category_id;
        const bool continuation = !generic && !previous.empty() && current == previous;
        auto label = short_tab_label(base);
        const auto suffix = generic ? " " + std::to_string(index + 1) : continuation ? " Cont." : "";
        if (!suffix.empty()) label = short_tab_label(base, 18 - suffix.size()) + suffix;
        for (size_t number = 2; !used.insert(ini::lower(label)).second; ++number) {
            const auto number_suffix = " " + std::to_string(number);
            label = short_tab_label(base, 18 - number_suffix.size()) + number_suffix;
        }
        labels.push_back(label);
        previous = last.category_id.empty() ? (last.category.empty() ? "Settings" : last.category) : last.category_id;
    }
    return labels;
}

class Page {
public:
    void connect(const vise_gameui_api_v1& api) { std::lock_guard<std::mutex> lock(mutex_); api_ = api; }

    std::map<std::string, std::string> names() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::map<std::string, std::string> out;
        for (const auto& [id, mod] : mods_) if (!mod.rows.empty()) out[id] = mod.name;
        return out;
    }

    std::vector<std::string> pause_entries(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto mod = mods_.find(id);
        return mod == mods_.end() ? std::vector<std::string>{} : mod->second.pause_entries;
    }

    bool owns_pause_entry(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto mod = mods_.find(id);
        return mod != mods_.end() && mod->second.owns_pause_entry;
    }

    static bool find_api(vise_gameui_api_v1& api) {
        using Get = int (VISE_CALL*)(void*, uint32_t);
        // VISE 1.2.0 added these functions; an older table ends before them.
        constexpr size_t needed = offsetof(vise_gameui_api_v1, settings_page_is_open) + sizeof(void*);
        for (const auto module : {GetModuleHandleW(L"vise_core.dll"), GetModuleHandleW(nullptr)}) {
            const auto get = module ? reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(module, "vise_core_get_gameui_api"))) : nullptr;
            api = {};
            if (get && get(&api, sizeof(api)) && api.size >= needed && api.settings_page_create && api.settings_page_destroy &&
                api.settings_page_tab_add && api.settings_page_section_add && api.settings_page_row_add && api.settings_page_row_set_int &&
                api.settings_page_row_set_float && api.settings_page_row_poll && api.settings_page_open && api.settings_page_is_open)
                return true;
        }
        return false;
    }

    // One part of a mod's settings from the script; false when it makes no sense.
    bool receive(const json::Value& body) {
        const auto id = body.text("id");
        const auto index = static_cast<size_t>(body.num("index")), total = static_cast<size_t>(body.num("total"));
        const auto* rows = body.get("rows");
        if (id.empty() || !rows || index < 1 || index > total) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        auto& part = pending_[id];
        if (index == 1) {
            part = {}; part.id = id; part.name = body.text("name"); part.restart = body.yes("restart"); part.live = body.text("live");
            part.category_tabs = body.yes("category_tabs");
            part.owns_pause_entry = body.yes("owns_pause_entry"); received_[id] = 0;
            if (const auto* aliases = body.get("pause_entries")) for (const auto& [key, alias] : aliases->items)
                if (alias.type == json::Value::Type::string && !alias.string.empty()) part.pause_entries.push_back(alias.string);
        }
        if (received_[id] + 1 != index) return false;
        received_[id] = index;
        for (const auto& [key, item] : rows->items) if (auto row = parse(item); !row.id.empty()) {
            if (row.fine_step > 0 && row.fine_step < row.step && (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT) &&
                (row.kind != VISE_SETTINGS_ROW_INT || row.fine_step == std::floor(row.fine_step))) {
                auto fine = row;
                fine.id += "@fine"; fine.label += " (fine)";
                fine.step = row.fine_step; fine.fine_step = 0;
                fine.help = join_help(fine.help, "Fine row.~n~Changes the same setting as " + row.label + ".");
                part.rows.push_back(std::move(row)); part.rows.push_back(std::move(fine));
            } else part.rows.push_back(std::move(row));
        }
        if (index == total) {
            mods_[id] = std::move(part); pending_.erase(id); dirty_ = true;
        }
        return true;
    }

    void forget(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_.erase(id);
        received_.erase(id);
        if (mods_.erase(id)) dirty_ = true;
    }

    void refresh(const std::string& id, const std::vector<ini::Row>& values) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto mod = mods_.find(id);
        if (mod == mods_.end()) return;
        for (const auto& value : values) {
            for (auto& row : mod->second.rows) if (row.target == value.item->id) {
                std::optional<double> current;
                if (row.kind == VISE_SETTINGS_ROW_BOOL) current = value.on;
                else if (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT)
                    if (const auto raw = ini::parse_number(value.value)) current = *raw / row.display_factor;
                else if (row.kind == VISE_SETTINGS_ROW_LIST && !row.choice_values.empty()) {
                    const auto choice = ini::parse_number(value.value);
                    if (choice) {
                        const auto found = std::find(row.choice_values.begin(), row.choice_values.end(), *choice);
                        if (found != row.choice_values.end()) current = static_cast<double>(found - row.choice_values.begin());
                    }
                } else if (row.kind == VISE_SETTINGS_ROW_LIST) {
                    const auto found = std::find(row.options.begin(), row.options.end(), value.value);
                    if (found != row.options.end()) current = static_cast<double>(found - row.options.begin());
                }
                if (current) update(id, row.target, *current);
                break;
            }
        }
    }

    bool ranges(const std::string& id, const std::vector<ini::Row>& values) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto found = mods_.find(id);
        if (found == mods_.end()) return true;
        std::map<std::string, std::pair<double, double>> bounds;
        for (const auto& value : values) if (value.item->kind == ini::Kind::integer || value.item->kind == ini::Kind::number)
            bounds[value.item->id] = {value.min, value.max};
        bool changed = false, ok = true;
        for (auto& row : found->second.rows) {
            const auto range = bounds.find(row.target);
            if (range == bounds.end() || (row.kind != VISE_SETTINGS_ROW_INT && row.kind != VISE_SETTINGS_ROW_FLOAT) ||
                (row.min == range->second.first / row.display_factor && row.max == range->second.second / row.display_factor)) continue;
            const auto kind = row.whole ? ini::Kind::integer : ini::Kind::number;
            const auto previous = ini::default_coarse_step(kind, row.min, row.max, row.step);
            const auto automatic = std::fabs(row.coarse_step - previous) <= 1e-6;
            row.min = range->second.first / row.display_factor; row.max = range->second.second / row.display_factor;
            row.preset = std::clamp(row.preset, row.min, row.max);
            row.coarse_step = ini::default_coarse_step(kind, row.min, row.max, row.step, automatic ? 0 : row.coarse_step);
            changed = true;
            if (view_ != id || !page_) continue;
            for (auto& built : rows_) if (built.mod == id && built.setting == row.id) {
                if (!api_.settings_page_row_set_range) { ok = false; continue; }
                const auto status = api_.settings_page_row_set_range(api_.ctx, built.row,
                    static_cast<int32_t>(row.min), static_cast<int32_t>(row.max), static_cast<int32_t>(step_for(built, row)),
                    static_cast<float>(row.min), static_cast<float>(row.max), static_cast<float>(step_for(built, row)));
                if (status != VISE_OK) ok = false;
                refresh_help(built, row, found->second);
            }
        }
        if (changed && view_ == id && page_) shape_ = describe({&found->second});
        return ok;
    }

    void modifier(bool fine, uint32_t focused = 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!page_ || !api_.settings_page_row_set_range) return;
        if (fine && !focused && api_.size >= offsetof(vise_gameui_api_v1, settings_page_get_focused_row) + sizeof(api_.settings_page_get_focused_row) &&
            api_.settings_page_get_focused_row)
            (void)api_.settings_page_get_focused_row(api_.ctx, page_, &focused);
        if (modifier_row_ && (!fine || modifier_row_ != focused)) {
            const auto previous = modifier_row_;
            modifier_row_ = 0;
            for (auto& built : rows_) if (built.row == previous) if (const auto* row = lookup(built)) {
                if (set_step(built, *row, step_for(built, *row)))
                    if (const auto mod = mods_.find(built.mod); mod != mods_.end()) refresh_help(built, *row, mod->second);
            }
        }
        if (!fine || !focused || modifier_row_ == focused) return;
        for (auto& built : rows_) if (built.row == focused) if (const auto* row = lookup(built)) {
            if (row->fine_step <= 0 || row->fine_step >= row->step) return;
            if (set_step(built, *row, row->fine_step)) {
                modifier_row_ = focused;
                if (const auto mod = mods_.find(built.mod); mod != mods_.end()) refresh_help(built, *row, mod->second);
            }
            return;
        }
    }

    void enable_controller_coarse(bool enabled) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (controller_coarse_enabled_ == enabled) return;
        controller_coarse_enabled_ = enabled;
        if (!enabled) controller_.reset();
        for (auto& built : rows_) if (const auto* row = lookup(built))
            if (row->coarse_step > 0 && (row->kind == VISE_SETTINGS_ROW_INT || row->kind == VISE_SETTINGS_ROW_FLOAT))
                if (const auto mod = mods_.find(built.mod); mod != mods_.end()) refresh_help(built, *row, mod->second);
    }

    std::optional<Change> controller(float left, float right, uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        flush_help_locked(now);
        if (universal::controller::trigger(left) < universal::controller::release_threshold &&
            universal::controller::trigger(right) < universal::controller::release_threshold) { controller_.reset(); return {}; }
        if (!page_ || api_.size < offsetof(vise_gameui_api_v1, settings_page_get_focused_row) + sizeof(api_.settings_page_get_focused_row) ||
            !api_.settings_page_get_focused_row) { controller_.reset(); return {}; }
        uint32_t focused = 0;
        if (api_.settings_page_get_focused_row(api_.ctx, page_, &focused) != VISE_OK) focused = 0;
        const auto direction = controller_.step(left, right, now, focused);
        if (!direction) return {};
        for (const auto& built : rows_) if (built.row == focused) {
            auto* row = lookup(built);
            if (!row || (row->kind != VISE_SETTINGS_ROW_INT && row->kind != VISE_SETTINGS_ROW_FLOAT)) return {};
            last_slider_ = focused;
            double coarse = row->coarse_step;
            if (coarse <= 0) {
                const auto mod = mods_.find(built.mod);
                if (mod != mods_.end()) for (const auto& sibling : mod->second.rows)
                    if (sibling.target == row->target && sibling.coarse_step > 0) { coarse = sibling.coarse_step; break; }
            }
            if (coarse <= 0) return {};
            const auto value = std::clamp(slider_number(row->value + direction * coarse), row->min, row->max);
            if (value == row->value) return {};
            update(built.mod, row->target, value);
            return change_for(built.mod, *row, value);
        }
        return {};
    }

    // Brings the page in line with the settings. Only from the game's tick, while the page is closed.
    vise_status_t sync(std::string& note) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!api_.settings_page_create) return VISE_ERR_UNAVAILABLE;
        if (!dirty_ || is_open_locked()) return VISE_OK;
        std::vector<const Mod*> mods;
        for (const auto& [id, mod] : mods_) if (!mod.rows.empty()) mods.push_back(&mod);
        if (mods.empty()) {
            if (page_) (void)api_.settings_page_destroy(api_.ctx, page_);
            page_ = 0; rows_.clear(); pending_help_.clear(); shape_.clear(); view_.clear(); dirty_ = false;
            return VISE_OK;
        }
        if (view_.empty() || mods_.find(view_) == mods_.end() || mods_.at(view_).rows.empty()) {
            const auto own = mods_.find("universal_settings");
            view_ = own != mods_.end() && !own->second.rows.empty() ? own->first : mods.front()->id;
        }
        mods = {&mods_.at(view_)};
        const auto shape = describe(mods);
        if (page_ && shape == shape_) {
            for (auto& built : rows_) if (const auto* row = lookup(built)) show(built, *row);
            dirty_ = false;
            return VISE_OK;
        }
        const auto status = build(mods, note);
        if (status == VISE_OK) { shape_ = shape; dirty_ = false; }
        return status;
    }

    std::vector<Change> poll() {
        std::lock_guard<std::mutex> lock(mutex_);
        flush_help_locked(GetTickCount64());
        std::vector<Change> changes;
        for (auto& built : rows_) {
            int32_t whole = 0, changed = 0;
            float real = 0;
            if (api_.settings_page_row_poll(api_.ctx, built.row, &whole, &real, &changed) != VISE_OK || !changed) continue;
            double value = built.kind == VISE_SETTINGS_ROW_FLOAT ? slider_float(real) : whole;
            if (value == built.value) continue;
            if (built.kind == VISE_SETTINGS_ROW_ACTION) {
                if (value > built.value) {
                    const auto count = std::min(value - built.value, 128.0);
                    for (double i = 0; i < count; ++i) changes.push_back({built.mod, built.setting, "1"});
                }
                built.value = value;
                continue;
            }
            auto mod = mods_.find(built.mod);
            if (mod == mods_.end()) { built.value = value; continue; }
            for (auto& row : mod->second.rows) {
                if (row.id != built.setting) continue;
                if (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT) last_slider_ = built.row;
                built.value = value == row.value ? value : built.kind == VISE_SETTINGS_ROW_FLOAT ? slider_float(real) : whole;
                update(built.mod, row.target, value);
                changes.push_back(change_for(built.mod, row, value));
                built.value = value;
            }
        }
        return changes;
    }

    vise_status_t open(const std::string& mod = {}) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!page_) return VISE_ERR_UNAVAILABLE;
        const auto id = mod.empty() ? view_ : mod;
        if (view_ != id) {
            int32_t open = 0;
            if (api_.settings_page_is_open(api_.ctx, page_, &open) == VISE_OK && open) return VISE_ERR_UNAVAILABLE;
            const auto found = mods_.find(id);
            if (found == mods_.end() || found->second.rows.empty()) return VISE_ERR_NOT_FOUND;
            const auto previous = view_;
            view_ = id;
            std::string note;
            const std::vector<const Mod*> mods{&found->second};
            const auto status = build(mods, note);
            if (status == VISE_OK) { shape_ = describe(mods); dirty_ = false; }
            else { view_ = previous; dirty_ = true; return status; }
        }
        opened_ = GetTickCount64();
        const auto status = api_.settings_page_open(api_.ctx, page_);
        return status;
    }

    bool is_open() { std::lock_guard<std::mutex> lock(mutex_); return is_open_locked(); }
    bool controller_open() {
        std::lock_guard<std::mutex> lock(mutex_);
        int32_t open = 0;
        return page_ && api_.settings_page_is_open && api_.settings_page_is_open(api_.ctx, page_, &open) == VISE_OK && open != 0;
    }
    void reset_controller() { std::lock_guard<std::mutex> lock(mutex_); controller_.reset(); }
    bool ready() { std::lock_guard<std::mutex> lock(mutex_); return page_ != 0; }
    size_t size() { std::lock_guard<std::mutex> lock(mutex_); return rows_.size(); }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (page_ && api_.settings_page_destroy) (void)api_.settings_page_destroy(api_.ctx, page_);
        page_ = 0; opened_ = 0; dirty_ = false; api_ = {}; shape_.clear();
        rows_.clear(); mods_.clear(); pending_.clear(); received_.clear(); view_.clear(); pending_help_.clear(); modifier_row_ = 0; last_slider_ = 0; controller_.reset();
        controller_coarse_enabled_ = true;
    }

private:
    struct Built { std::string mod, setting; uint32_t row = 0, kind = 0; double value = 0; std::string help; };
    struct PendingHelp { std::string text; uint64_t due = 0; };

    static Row parse(const json::Value& item) {
        Row row;
        const auto type = item.text("type");
        row.dollars = item.text("format") == "dollars";
        row.label = item.text("label");
        row.help = item.text("help");
        row.category = item.text("category");
        if (row.category.empty()) row.category = "Settings";
        row.category_id = item.text("category_id");
        row.menu_row = item.text("menu_row");
        row.min = item.num("min"); row.max = item.num("max"); row.step = item.num("step");
        row.display_factor = item.num("display_factor", 1);
        if (row.display_factor <= 0) row.display_factor = 1;
        row.fine_step = item.num("fine_step");
        row.coarse_step = item.num("coarse_step");
        if (row.coarse_step <= 0) row.coarse_step = item.num("course_step");
        if (type == "boolean") { row.value = item.yes("value"); row.preset = item.yes("default"); }
        else { row.value = item.num("value"); row.preset = item.num("default"); }
        if (row.display_factor > 0 && row.display_factor != 1 && (type == "integer" || type == "number")) {
            row.whole = type == "integer";
            row.value /= row.display_factor; row.preset /= row.display_factor;
            row.min /= row.display_factor; row.max /= row.display_factor; row.step /= row.display_factor;
            if (row.fine_step > 0) row.fine_step /= row.display_factor;
            if (row.coarse_step > 0) row.coarse_step /= row.display_factor;
            if (row.step < 0.001) row.step = 0.001;
            if (row.dollars && row.display_factor == 1000) row.label += " ($1K)";
            else row.label += " (x" + ini::shortest(row.display_factor) + ")";
            if (!row.dollars) row.help += (row.help.empty() ? "" : "~n~") + std::string("Shown in units of ") + ini::shortest(row.display_factor) + ".";
        }
        if (type == "action") {
            if (row.label.empty() || item.text("id") != menu_action) return {};
            row.id = row.target = item.text("id"); row.kind = VISE_SETTINGS_ROW_ACTION;
            return row;
        }
        if (type == "integer") {
            row.kind = row.display_factor != 1 ? VISE_SETTINGS_ROW_FLOAT : VISE_SETTINGS_ROW_INT;
            row.whole = true;
            // VISE snaps integer setters to their row's step; float rows preserve off-grid
            // values so a coarse sibling or an arbitrary config value can be shown exactly.
            const auto aligned = [&](double value) {
                if (row.step <= 0) return true;
                const auto steps = (value - row.min) / row.step;
                return std::fabs(steps - std::round(steps)) <= 1e-6;
            };
            if (item.text("format") != "currency" && row.display_factor == 1 &&
                ((row.fine_step > 0 && row.fine_step < row.step && row.fine_step == std::floor(row.fine_step)) ||
                 !aligned(row.value) || !aligned(row.preset))) row.kind = VISE_SETTINGS_ROW_FLOAT;
        }
        else if (type == "number") row.kind = VISE_SETTINGS_ROW_FLOAT;
        else if (type == "enum") row.kind = VISE_SETTINGS_ROW_LIST;
        else if (type != "boolean") return {};
        if (item.text("format") == "dollars") row.whole = true;
        if ((type == "integer" || type == "number") && item.text("format") != "currency")
            row.coarse_step = ini::default_coarse_step(type == "integer" ? ini::Kind::integer : ini::Kind::number,
                row.min, row.max, row.step, row.coarse_step);
        if (type == "integer" && item.text("format") == "currency") {
            row.choice_values = currency_options(row.min, row.max, row.step, row.value, row.preset);
            if (row.choice_values.empty()) return {};
            for (const auto value : row.choice_values) row.options.push_back(currency_label(value));
            const auto current = std::find(row.choice_values.begin(), row.choice_values.end(), row.value);
            const auto preset = std::find(row.choice_values.begin(), row.choice_values.end(), row.preset);
            row.value = current == row.choice_values.end() ? 0 : static_cast<double>(current - row.choice_values.begin());
            row.preset = preset == row.choice_values.end() ? 0 : static_cast<double>(preset - row.choice_values.begin());
            row.kind = VISE_SETTINGS_ROW_LIST;
        }
        if (row.choice_values.empty()) if (const auto* options = item.get("options"))
            for (const auto& [key, option] : options->items) row.options.push_back(option.string);
        if (row.kind == VISE_SETTINGS_ROW_LIST && (row.options.empty() || row.options.size() > 128)) return {};
        if (!row.label.empty()) { row.id = item.text("id"); row.target = row.id; }
        return row;
    }

    // Everything that needs a new page when it changes; plain values do not.
    static std::string describe(const std::vector<const Mod*>& mods) {
        std::string out;
        const auto add = [&](const std::string& text) { out += text; out += '\x1f'; };
        for (const auto* mod : mods) {
            add(mod->id); add(mod->name); add(mod->restart ? "r" : ""); add(mod->live); add(mod->category_tabs ? "tabs" : "");
            for (const auto& row : mod->rows) {
                add(row.id); add(row.target); add(row.label); add(row.help); add(row.category); add(row.category_id); add(row.menu_row); add(std::to_string(row.kind));
                for (const double value : {row.preset, row.min, row.max, row.step, row.fine_step, row.coarse_step, row.display_factor}) add(ini::shortest(value));
                for (const auto& option : row.options) add(option);
            }
        }
        return out;
    }

    bool is_open_locked() {
        int32_t open = 0;
        if (!page_) return false;
        // Opening takes a moment; the page must not be replaced meanwhile.
        if (opened_ && GetTickCount64() - opened_ < 3000) return true;
        return api_.settings_page_is_open(api_.ctx, page_, &open) == VISE_OK && open != 0;
    }

    Row* lookup(const Built& built) {
        const auto mod = mods_.find(built.mod);
        if (mod != mods_.end()) for (auto& row : mod->second.rows) if (row.id == built.setting) return &row;
        return nullptr;
    }

    static Change change_for(const std::string& mod, const Row& row, double value) {
        Change change{mod, row.target, {}, row.kind == VISE_SETTINGS_ROW_LIST && row.choice_values.empty(), row.menu_row};
        if (row.kind == VISE_SETTINGS_ROW_BOOL) change.value = value != 0 ? "true" : "false";
        else if (row.kind == VISE_SETTINGS_ROW_LIST) {
            const auto index = std::min(row.options.size() - 1, static_cast<size_t>(std::max(0.0, value)));
            change.value = row.choice_values.empty() ? row.options[index] : ini::shortest(row.choice_values[index]);
        } else {
            const auto stored = value * row.display_factor;
            change.value = ini::shortest(row.whole ? std::round(stored) : stored);
        }
        return change;
    }

    void update(const std::string& mod, const std::string& target, double value) {
        auto found = mods_.find(mod);
        if (found == mods_.end()) return;
        for (auto& row : found->second.rows) if (row.target == target) {
            row.value = value;
            for (auto& built : rows_) if (built.mod == mod && built.setting == row.id) show(built, row);
        }
    }

    double step_for(const Built& built, const Row& row) const {
        if (modifier_row_ == built.row && row.fine_step > 0) return row.fine_step;
        return row.step;
    }

    bool set_step(const Built& built, const Row& row, double step) {
        if (!api_.settings_page_row_set_range) return false;
        return api_.settings_page_row_set_range(api_.ctx, built.row,
            static_cast<int32_t>(row.min), static_cast<int32_t>(row.max), static_cast<int32_t>(step),
            static_cast<float>(row.min), static_cast<float>(row.max), static_cast<float>(step)) == VISE_OK;
    }

    void show(Built& built, const Row& row) {
        if (row.kind == VISE_SETTINGS_ROW_ACTION) return;
        if (built.value == row.value) {
            if ((row.dollars || row.display_factor != 1) && (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT))
                if (const auto mod = mods_.find(built.mod); mod != mods_.end()) refresh_help(built, row, mod->second);
            return;
        }
        built.value = row.value;
        if (built.kind == VISE_SETTINGS_ROW_FLOAT) (void)api_.settings_page_row_set_float(api_.ctx, built.row, static_cast<float>(row.value));
        else (void)api_.settings_page_row_set_int(api_.ctx, built.row, static_cast<int32_t>(row.value));
        if ((row.dollars || row.display_factor != 1) && (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT))
            if (const auto mod = mods_.find(built.mod); mod != mods_.end()) refresh_help(built, row, mod->second);
    }

    std::string row_help(const Row& row, const Mod& mod) const {
        const auto description = format_help(row.help);
        if (row.kind == VISE_SETTINGS_ROW_ACTION) return bounded_help(description, max_help_bytes);
        std::string details;
        const auto detail = [&](const std::string& text) { details = join_help(details, text); };
        if (row.dollars) {
            const auto amount = dollar_amount(row.value * row.display_factor);
            detail("Current: " + amount + ".");
            if (row.display_factor == 1000) detail("Slider units: $1,000.");
        } else if (row.display_factor != 1 && (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT)) {
            detail("Current: " + ini::shortest(row.value * row.display_factor) + ".");
        }
        if (mod.restart) detail("Restart the game to apply.");
        std::string controls;
        if (row.kind == VISE_SETTINGS_ROW_INT || row.kind == VISE_SETTINGS_ROW_FLOAT) {
            const auto prompt = [](const char* left, const char* right, double step) {
                const auto amount = prompt_amount(step);
                return std::string(left) + " -" + amount + " | " + right + " +" + amount + ".";
            };
            double step = row.step;
            if (step <= 0) step = ini::default_step(row.whole ? ini::Kind::integer : ini::Kind::number, row.min, row.max, row.preset);
            for (const auto& built : rows_) if (built.mod == mod.id && built.setting == row.id && built.row == modifier_row_)
                if (row.fine_step > 0) { step = row.fine_step; break; }
            if (step > 0) controls = prompt("~INPUT_FRONTEND_LEFT~", "~INPUT_FRONTEND_RIGHT~", step);
            if (controller_coarse_enabled_ && row.coarse_step > 0)
                controls = join_help(controls, prompt("~INPUT_FRONTEND_LT~", "~INPUT_FRONTEND_RT~", row.coarse_step));
        }
        if (controls.empty()) {
            const auto generated = bounded_help(details, max_help_bytes);
            if (generated.empty()) return bounded_help(description, max_help_bytes);
            const auto budget = max_help_bytes - generated.size();
            const auto separator = help_separator(description, false);
            if (budget > separator && budget - separator >= 3) {
                const auto shortened = bounded_help(description, budget - separator);
                if (!shortened.empty()) return join_help(shortened, generated);
            }
            return generated;
        }
        const auto reserved = std::min(max_help_bytes, controls.size());
        const auto detail_budget = max_help_bytes - reserved;
        if (!details.empty() && detail_budget > 6) details = bounded_help(details, detail_budget - 6);
        else details.clear();
        const auto generated = join_help(details, controls, true);
        const auto budget = max_help_bytes - std::min(max_help_bytes, generated.size());
        const auto separator = help_separator(description, details.empty());
        if (!description.empty() && budget > separator && budget - separator >= 3) {
            auto shortened = bounded_help(description, budget - separator);
            const auto actual = help_separator(shortened, details.empty());
            if (shortened.size() + actual > budget) shortened = bounded_help(description, budget - actual);
            if (!shortened.empty()) return join_help(shortened, generated, details.empty());
        }
        return bounded_help(generated, max_help_bytes);
    }

    void refresh_help(Built& built, const Row& row, const Mod& mod) {
        if (api_.size < offsetof(vise_gameui_api_v1, settings_page_row_set_help) + sizeof(api_.settings_page_row_set_help) ||
            !api_.settings_page_row_set_help) return;
        const auto help = row_help(row, mod);
        if (built.help == help) return;
        built.help = help;
        uint32_t focused = 0;
        if (api_.size >= offsetof(vise_gameui_api_v1, settings_page_get_focused_row) + sizeof(api_.settings_page_get_focused_row) &&
            api_.settings_page_get_focused_row)
            (void)api_.settings_page_get_focused_row(api_.ctx, page_, &focused);
        if (!focused) focused = last_slider_;
        if (focused == built.row && !help.empty()) {
            // VISE reuses a text hash. Clear it for a UI frame so a focused row re-reads the changed text.
            auto& pending = pending_help_[built.row];
            if (pending.text.empty()) (void)api_.settings_page_row_set_help(api_.ctx, built.row, "");
            pending = {help, GetTickCount64() + 60};
            return;
        }
        pending_help_.erase(built.row);
        (void)api_.settings_page_row_set_help(api_.ctx, built.row, help.c_str());
    }

    void flush_help_locked(uint64_t now) {
        for (auto it = pending_help_.begin(); it != pending_help_.end();) {
            if (now < it->second.due) { ++it; continue; }
            (void)api_.settings_page_row_set_help(api_.ctx, it->first, it->second.text.c_str());
            it = pending_help_.erase(it);
        }
    }

    vise_status_t add_row(uint32_t section, const Row& row, const Mod& mod, uint32_t& id) {
        std::vector<const char*> options;
        for (const auto& option : row.options) options.push_back(option.c_str());
        const auto help = row_help(row, mod);
        vise_gameui_settings_row_desc_v1 desc{};
        desc.size = sizeof(desc);
        desc.kind = row.kind;
        desc.label = row.label.c_str();
        desc.help = help.c_str();
        desc.int_value = static_cast<int32_t>(row.value); desc.int_default = static_cast<int32_t>(row.preset);
        desc.int_min = static_cast<int32_t>(row.min); desc.int_max = static_cast<int32_t>(row.max); desc.int_step = static_cast<int32_t>(row.step);
        desc.float_value = static_cast<float>(row.value); desc.float_default = static_cast<float>(row.preset);
        desc.float_min = static_cast<float>(row.min); desc.float_max = static_cast<float>(row.max); desc.float_step = static_cast<float>(row.step);
        desc.options = options.empty() ? nullptr : options.data();
        desc.option_count = static_cast<uint32_t>(options.size());
        return api_.settings_page_row_add(api_.ctx, section, &desc, &id);
    }

    vise_status_t build(const std::vector<const Mod*>& mods, std::string& note) {
        if (page_) (void)api_.settings_page_destroy(api_.ctx, page_);
        page_ = 0;
        rows_.clear();
        pending_help_.clear();
        modifier_row_ = 0;
        last_slider_ = 0;
        controller_.reset();
        uint32_t page = 0;
        const auto page_title = mods.front()->name;
        if (const auto status = api_.settings_page_create(api_.ctx, page_title.c_str(), &page); status != VISE_OK) return status;
        size_t wanted = 0;
        for (const auto* mod : mods) wanted += mod->rows.size();
        const auto tabs = layout(*mods.front());
        const auto labels = tab_labels(*mods.front(), tabs);
        for (size_t tab_index = 0; tab_index < tabs.size(); ++tab_index) {
            const auto& tab = tabs[tab_index];
            uint32_t tab_id = 0;
            const auto& label = labels[tab_index];
            if (api_.settings_page_tab_add(api_.ctx, page, label.c_str(), &tab_id) != VISE_OK) break;
            for (const auto& part : tab) {
                const auto& mod = *part.mod;
                std::map<std::string, uint32_t> sections;
                for (size_t i = part.from; i < part.to; ++i) {
                    const auto& row = mod.rows[i];
                    const auto explicit_category = !row.category_id.empty();
                    const auto key = explicit_category ? row.category_id : row.category;
                    auto& section = sections[key];
                    if (!section) {
                        auto heading = explicit_category || row.category != "Settings" ? row.category : mod.name;
                        if (mod.restart) heading += " (restart to apply)";
                        if (api_.settings_page_section_add(api_.ctx, tab_id, heading.c_str(), &section) != VISE_OK) { section = 0; continue; }
                    }
                    uint32_t id = 0;
                    if (add_row(section, row, mod, id) == VISE_OK) rows_.push_back({mod.id, row.id, id, row.kind, row.value, row_help(row, mod)});
                }
            }
        }
        if (rows_.empty()) { (void)api_.settings_page_destroy(api_.ctx, page); return VISE_ERR_UNAVAILABLE; }
        page_ = page;
        note = std::to_string(rows_.size()) + (rows_.size() == 1 ? " setting from " : " settings from ") +
            std::to_string(mods.size()) + (mods.size() == 1 ? " mod in " : " mods in ") +
            std::to_string(tabs.size()) + (tabs.size() == 1 ? " tab" : " tabs");
        if (rows_.size() < wanted) note += "; " + std::to_string(wanted - rows_.size()) + " more did not fit";
        return VISE_OK;
    }

    std::mutex mutex_;
    vise_gameui_api_v1 api_{};
    std::map<std::string, Mod> mods_, pending_;
    std::map<std::string, size_t> received_;
    std::vector<Built> rows_;
    std::map<uint32_t, PendingHelp> pending_help_;
    std::string shape_;
    uint32_t page_ = 0;
    uint32_t modifier_row_ = 0;
    bool controller_coarse_enabled_ = true;
    uint32_t last_slider_ = 0;
    universal::controller::Repeater controller_;
    ULONGLONG opened_ = 0;
    bool dirty_ = false;
    std::string view_;
};

} // namespace universal::page