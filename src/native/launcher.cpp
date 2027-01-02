// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 SuperEpicFuntime contributors
#include <vise.h>
#include "vise_menu_pipe.hpp"
#include "ini_adapter.hpp"
#include "adapters.generated.hpp"
#include "settings_page.hpp"
#include "controller.hpp"
#include "own_config.hpp"
#include "file_watch.hpp"
#if __has_include("vmod.generated.hpp")
#include "vmod.generated.hpp"
#endif

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

extern "C" VISE_PLUGIN_EXPORT void VISE_CALL vise_plugin_shutdown(const vise_host_api_v1* host);

namespace {

constexpr const char* kName = "Universal Settings Bridge";
// The generated vmod header overrides this fallback when using the build tools.
#ifndef US_VERSION
#define US_VERSION "1.2.0"
#endif
#ifndef US_AUTHOR
#define US_AUTHOR "SuperEpicFuntime"
#endif
constexpr const char* kVersion = US_VERSION;
constexpr const char* kAuthor = US_AUTHOR;

struct State {
    const vise_host_api_v1* host = nullptr;
    vise_handle_t tick{}, scan{}, set{}, invoke{}, discover{}, changed{}, page{}, page_gone{}, script_reload{}, key{};
    double elapsed = 0, next_scan = 0, next_check = 0, next_page = 0;
    std::atomic<bool> running{false};
    std::atomic<bool> shift{false};
    std::atomic<bool> controller_fine{true};
    std::atomic<ULONGLONG> controller_since{0}, controller_last_poll{0};
    std::atomic<bool> controller_connected_reported{false}, controller_missing_reported{false};
    bool requested = false;
    bool enabled = false;
    bool pipe_attempted = false;
    bool announced = false;
    bool menu_reported = false;
    int hubs = -1;
    std::string hub_files;
};

struct MenuEntry {
    std::string name;
    vise_handle_t handle{};
};

struct Reload {
    std::string event, plugin;
    ULONGLONG due = 0;
    bool scripts = false;
};

struct Adapter {
    universal::ini::Mod mod;
    std::filesystem::path file;
    std::filesystem::file_time_type stamp{};
    size_t switches = 0;
    std::string content;
};

State state;
std::thread worker;
std::mutex mutex;
std::deque<std::pair<std::string, int>> commands;
std::filesystem::path runner_root;
std::filesystem::path own_config_path;
std::filesystem::path legacy_own_config_path;
std::filesystem::file_time_type own_config_stamp{};
std::string own_config_content;
universal::files::Watcher file_watcher;
universal::config::Values own_config;
std::vector<Adapter> adapters;
std::map<std::filesystem::path, std::filesystem::file_time_type> custom_adapter_files;
std::set<std::string> custom_adapter_ids;
std::set<std::string> generic_adapter_ids;
std::map<std::filesystem::path, std::filesystem::file_time_type> custom_manifest_stamps;
std::map<std::filesystem::path, std::string> custom_adapter_contents, custom_manifest_contents;
std::recursive_mutex adapters_mutex; // the saver thread writes while the game is paused
universal::page::Page page;
std::thread saver;
std::thread script_reloader;
std::atomic<bool> saving{false};
std::atomic<bool> scripts_reload_requested{false};
std::map<std::pair<std::string, std::string>, universal::page::Change> unsent; // newest value per setting
std::map<std::string, MenuEntry> entries;
std::set<std::string> entry_failures;
std::set<std::string> alias_failures;
std::map<std::string, Reload> reloads;

void log(vise_log_level_t level, const std::string& message);
std::filesystem::file_time_type stamp(const std::filesystem::path& file);
void publish_adapters();
void load_adapters(const std::filesystem::path& plugins);
void check_custom_adapters(bool notified);

std::map<std::filesystem::path, std::filesystem::file_time_type> custom_manifests(const std::filesystem::path& plugins) {
    return {{plugins / "UniversalSettings.ini", stamp(plugins / "UniversalSettings.ini")},
            {plugins / "universal_settings.ini", stamp(plugins / "universal_settings.ini")}};
}

std::string file_contents(const std::filesystem::path& path) {
    std::string text;
    if (universal::ini::read(path, text)) return text;
    if (universal::ini::file_exists(path))
        log(VISE_LOG_WARN, "universal_settings: could not read " + path.string());
    return {};
}

std::map<std::filesystem::path, std::string> manifest_contents(const std::filesystem::path& plugins) {
    return {{plugins / "UniversalSettings.ini", file_contents(plugins / "UniversalSettings.ini")},
            {plugins / "universal_settings.ini", file_contents(plugins / "universal_settings.ini")}};
}

vise_str_view_t text(const char* value) {
    size_t length = 0;
    while (value[length] != '\0') ++length;
    return {value, length};
}

void set_controller_fine(bool enabled) {
    page.enable_controller_coarse(enabled);
    if (state.controller_fine.exchange(enabled) == enabled) return;
    state.controller_since.store(0);
    state.controller_last_poll.store(0);
    state.controller_connected_reported.store(false);
    state.controller_missing_reported.store(false);
}

void publish_own_config() {
    if (!state.host) return;
    const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
    const auto body = std::string("{\"protocol\":1,\"discover_vise_menu\":") + (own_config.discovery ? "true" : "false") +
        ",\"controller_fine\":" + (own_config.controller ? "true" : "false") +
        ",\"discovery_mode\":" + universal::ini::quote(universal::ini::discovery_name(own_config.discovery_mode)) + "}";
    universal::menu_pipe::emit(state.host, "universal_settings:config", body);
}

void load_own_config() {
    if (own_config_path.empty()) return;
    const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
    if (!universal::config::load(own_config_path, own_config, legacy_own_config_path))
        log(VISE_LOG_WARN, "universal_settings: could not read " + own_config_path.filename().string() + "; using defaults for invalid values");
    own_config_stamp = stamp(own_config_path);
    own_config_content = file_contents(own_config_path);
    file_watcher.directory(own_config_path.parent_path());
    set_controller_fine(own_config.controller);
    state.enabled = own_config.discovery;
}

void apply_dollar_cap() {
    for (auto& adapter : adapters) for (auto& item : adapter.mod.switches) if (item.format == "dollars") {
        item.max = universal::ini::effective_cap(item, own_config.max_dollars, 0);
    }
}

void save_own_setting(const std::string& id, const std::string& value) {
    if (own_config_path.empty()) return;
    const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
    if (id == "discovery_mode") {
        const auto mode = universal::ini::discovery(value);
        if (!mode) {
            log(VISE_LOG_WARN, "universal_settings: invalid discovery mode: " + value);
            return;
        }
        if (own_config.discovery_mode != *mode) {
            own_config.discovery_mode = *mode;
            if (!universal::config::save_discovery(own_config_path, *mode))
                log(VISE_LOG_WARN, "universal_settings: could not save " + own_config_path.filename().string());
            own_config_stamp = stamp(own_config_path);
            own_config_content = file_contents(own_config_path);
            load_adapters(own_config_path.parent_path());
            publish_adapters();
        }
        return;
    }
    if (value != "true" && value != "false") return;
    const bool enabled = value == "true";
    const bool discovery = id == "discover_vise_menu";
    const bool controller = id == "controller_fine";
    if (!discovery && !controller) return;
    if (discovery) own_config.discovery = enabled;
    else { own_config.controller = enabled; set_controller_fine(enabled); }
    if (!universal::config::save(own_config_path, discovery ? "discover_vise_menu" : "controller_coarse", enabled))
        log(VISE_LOG_WARN, "universal_settings: could not save " + own_config_path.filename().string());
    own_config_stamp = stamp(own_config_path);
    own_config_content = file_contents(own_config_path);
}

void start(bool scan) {
    if (!state.host) return;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (scan) state.requested = true;
        if (state.running.load()) return;
        state.running.store(true);
    }
    if (worker.joinable()) worker.join();
    const auto host = state.host;
    worker = std::thread([host]() {
        for (;;) {
            std::pair<std::string, int> command;
            bool scan_now = false;
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (universal::menu_pipe::stopping.load()) { state.running.store(false); return; }
                if (!commands.empty()) { command = commands.front(); commands.pop_front(); }
                else if (state.requested) { state.requested = false; scan_now = true; }
                else { state.running.store(false); return; }
            }
            if (!command.first.empty()) {
                if (command.second < 0) universal::menu_pipe::invoke(host, command.first);
                else universal::menu_pipe::set(host, command.first, command.second != 0);
            }
            if (scan_now) universal::menu_pipe::scan(host, [] {
                const std::lock_guard<std::mutex> lock(mutex);
                return !commands.empty();
            });
        }
    });
}

void ensure_pipe() {
    if (!state.enabled || state.pipe_attempted) return;
    if (!universal::menu_pipe::enable_pipe()) return;
    state.pipe_attempted = true;
    if (state.host && state.host->log) {
        const char message[] = "universal_settings: enabled VISE's current-user-only Local Control Pipe for switch discovery";
        state.host->log(state.host->ctx, VISE_LOG_INFO, {message, sizeof(message) - 1});
    }
    state.next_scan = state.elapsed + 2;
}

void VISE_CALL on_scan(void*, vise_str_view_t, vise_str_view_t body) {
    if (body.data && body.len) {
        const auto enabled = universal::menu_pipe::field(std::string(body.data, body.len), "enabled");
        if (enabled == "false") { state.enabled = false; return; }
        if (enabled == "true") {
            state.enabled = true;
            ensure_pipe();
        }
    }
    start(true);
}

void VISE_CALL on_set(void*, vise_str_view_t, vise_str_view_t body) {
    if (!body.data || !body.len) return;
    const auto json = std::string(body.data, body.len);
    const auto id = universal::menu_pipe::field(json, "row_id");
    const auto value = universal::menu_pipe::field(json, "value");
    if (id.empty() || (value != "true" && value != "false")) return;
    {
        std::lock_guard<std::mutex> lock(mutex);
        commands.emplace_back(id, value == "true" ? 1 : 0);
    }
    start(false);
}

void VISE_CALL on_invoke(void*, vise_str_view_t, vise_str_view_t body) {
    if (!body.data || !body.len) return;
    const auto id = universal::menu_pipe::field(std::string(body.data, body.len), "row_id");
    if (id.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex);
        commands.emplace_back(id, -1);
    }
    start(false);
}

void log(vise_log_level_t level, const std::string& message) {
    if (state.host && state.host->log) state.host->log(state.host->ctx, level, {message.data(), message.size()});
}

std::filesystem::file_time_type stamp(const std::filesystem::path& file) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(file, error);
    return error ? std::filesystem::file_time_type{} : time;
}

bool publish(Adapter& adapter) {
    const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
    std::string text;
    if (universal::ini::file_exists(adapter.file)) {
        if (!universal::ini::read(adapter.file, text)) {
            log(VISE_LOG_WARN, "universal_settings: could not read " + adapter.file.string());
            return false;
        }
    } else if (!adapter.mod.create) return false;
    adapter.stamp = stamp(adapter.file);
    adapter.content = text;
    const auto parsed = universal::ini::config_lines(adapter.mod, text);
    (void)universal::ini::discover_settings(adapter.mod, parsed, own_config.discovery_mode);
    const auto rows = universal::ini::rows(adapter.mod, parsed);
    if (rows.empty()) {
        if (adapter.switches) {
            page.forget(adapter.mod.id);
            universal::menu_pipe::emit(state.host, "universal_settings:unregister",
                                       "{\"protocol\":1,\"mod_id\":" + universal::ini::quote(adapter.mod.id) + "}");
            adapter.switches = 0;
        }
        return false;
    }
    page.refresh(adapter.mod.id, rows);
    (void)page.ranges(adapter.mod.id, rows);
    const auto batches = universal::ini::batch_ranges(rows);
    for (size_t index = 0; index < batches.size(); ++index)
        universal::menu_pipe::emit(state.host, "universal_settings:register",
                                   universal::ini::registration(adapter.mod, rows, index + 1, batches.size(), batches[index]));
    adapter.switches = rows.size();
    return true;
}

void check_files(bool notified = false) {
    const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
    file_watcher.retry();
    if (const auto failure = file_watcher.failure())
        log(VISE_LOG_WARN, "universal_settings: Windows file notification unavailable (error " + std::to_string(*failure) + "); using periodic scans");
    check_custom_adapters(notified);
    for (auto& adapter : adapters)
        if (stamp(adapter.file) != adapter.stamp || (notified && file_contents(adapter.file) != adapter.content)) (void)publish(adapter);
    if (!own_config_path.empty() && (stamp(own_config_path) != own_config_stamp ||
        (notified && file_contents(own_config_path) != own_config_content))) {
        const auto previous = own_config.discovery_mode;
        load_own_config(); apply_dollar_cap(); publish_own_config();
        if (previous != own_config.discovery_mode) {
            load_adapters(own_config_path.parent_path());
            publish_adapters();
            return;
        }
        for (auto& adapter : adapters) if (std::any_of(adapter.mod.switches.begin(), adapter.mod.switches.end(),
            [](const auto& item) { return item.format == "dollars"; })) (void)publish(adapter);
    }
}

void load_adapters(const std::filesystem::path& plugins) {
    adapters.clear();
    std::vector<universal::ini::Mod> mods;
    std::set<std::string> builtin_ids;
    for (const char* text : universal::ini::embedded) {
        for (auto& mod : universal::ini::parse_manifest(text)) {
            builtin_ids.insert(mod.id);
            mods.push_back(std::move(mod));
        }
    }
    // Player-made adapters come after ours and cannot replace them.
    custom_manifest_stamps = custom_manifests(plugins);
    custom_manifest_contents = manifest_contents(plugins);
    file_watcher.directory(plugins);
    file_watcher.directory(plugins / "universal_settings" / "adapters");
    for (const auto& manifest : {plugins / "UniversalSettings.ini", plugins / "universal_settings.ini"})
        for (auto& mod : universal::ini::manifest(manifest)) mods.push_back(std::move(mod));
    const auto folder = plugins / "universal_settings" / "adapters";
    std::error_code error;
    std::map<std::filesystem::path, std::filesystem::file_time_type> current;
    std::map<std::filesystem::path, std::string> contents;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file() || universal::ini::lower(it->path().extension().string()) != ".ini") continue;
        current[it->path()] = stamp(it->path());
        contents[it->path()] = file_contents(it->path());
    }
    custom_adapter_files = std::move(current);
    custom_adapter_contents = std::move(contents);
    for (const auto& [path, time] : custom_adapter_files)
        for (auto& mod : universal::ini::manifest(path)) mods.push_back(std::move(mod));

    std::vector<std::filesystem::path> known;
    std::vector<std::filesystem::path> watched;
    std::set<std::string> ids;
    std::set<std::string> custom_ids;
    std::set<std::string> generic_ids;
    std::vector<std::string> mismatches, unavailable;
    const auto add = [&](universal::ini::Mod&& mod) {
        if (mod.id.empty() || mod.name.empty() || mod.switches.empty() || universal::ini::is_vise(mod) || !ids.insert(mod.id).second) return;
        for (auto& item : mod.switches) if (item.format == "dollars")
            item.max = universal::ini::effective_cap(item, own_config.max_dollars, 0);
        for (const auto& item : mod.switches) if (item.invalid)
            log(VISE_LOG_WARN, "universal_settings: invalid adapter setting " + mod.id + "." + item.key + "; skipped");
        if (!mod.reload_plugin.empty() && !universal::ini::valid_reload_plugin(mod.reload_plugin)) {
            log(VISE_LOG_WARN, "universal_settings: invalid targeted reload plugin for " + mod.id + ": " + mod.reload_plugin);
            mod.reload_plugin.clear();
        }
        if (!mod.reload_event.empty() && !universal::ini::valid_reload_event(mod.reload_event)) {
            log(VISE_LOG_WARN, "universal_settings: invalid reload event for " + mod.id + ": " + mod.reload_event);
            mod.reload_event.clear();
        }
        if (!mod.menu_event.empty() && !universal::ini::valid_reload_event(mod.menu_event)) {
            log(VISE_LOG_WARN, "universal_settings: invalid menu event for " + mod.id + ": " + mod.menu_event);
            mod.menu_event.clear();
        }
        if (const auto file = universal::ini::locate(mod, runner_root)) {
            known.push_back(*file);
            watched.push_back(*file);
            if (!mod.required_file.empty()) {
                const auto installed = universal::ini::installed_version(runner_root, mod.required_file);
                if (installed.empty()) unavailable.push_back(mod.name);
                else if (!mod.intended_version.empty() && !universal::ini::versions_match(mod.intended_version, installed))
                    mismatches.push_back(mod.name + " (intended " + mod.intended_version + ", installed " + installed + ")");
            }
            adapters.push_back({std::move(mod), *file, {}, 0});
        }
    };
    for (auto& mod : mods) add(std::move(mod));
    for (auto& mod : universal::ini::discover(runner_root, known, own_config.discovery_mode)) add(std::move(mod));
    file_watcher.files(watched);
    for (const auto& adapter : adapters) if (adapter.mod.id.rfind("config_", 0) != 0 && !builtin_ids.contains(adapter.mod.id))
        custom_ids.insert(adapter.mod.id);
    for (const auto& adapter : adapters) if (adapter.mod.id.rfind("config_", 0) == 0) generic_ids.insert(adapter.mod.id);
    for (const auto& old : custom_adapter_ids) if (!custom_ids.contains(old)) {
        page.forget(old);
        universal::menu_pipe::emit(state.host, "universal_settings:unregister",
            "{\"protocol\":1,\"mod_id\":" + universal::ini::quote(old) + "}");
    }
    custom_adapter_ids = std::move(custom_ids);
    for (const auto& old : generic_adapter_ids) if (!generic_ids.contains(old)) {
        page.forget(old);
        universal::menu_pipe::emit(state.host, "universal_settings:unregister",
            "{\"protocol\":1,\"mod_id\":" + universal::ini::quote(old) + "}");
    }
    generic_adapter_ids = std::move(generic_ids);
    std::sort(adapters.begin(), adapters.end(), [](const Adapter& a, const Adapter& b) {
        return universal::ini::lower(a.mod.name) < universal::ini::lower(b.mod.name);
    });
    const auto join = [](const std::vector<std::string>& items) {
        std::string out;
        for (const auto& item : items) { if (!out.empty()) out += ", "; out += item; }
        return out;
    };
    std::vector<std::string> active;
    for (const auto& adapter : adapters) active.push_back(adapter.mod.name);
    if (!active.empty()) log(VISE_LOG_INFO, "universal_settings: active adapters: " + join(active));
    if (!mismatches.empty()) {
        std::sort(mismatches.begin(), mismatches.end());
        log(VISE_LOG_WARN, "universal_settings: adapter version mismatches: " + join(mismatches) + "; settings may be incompatible");
    }
    if (!unavailable.empty()) {
        std::sort(unavailable.begin(), unavailable.end());
        log(VISE_LOG_WARN, "universal_settings: adapter versions unavailable (no Windows file-version resource): " + join(unavailable));
    }
}

void check_custom_adapters(bool notified = false) {
    if (runner_root.empty()) return;
    const auto folder = runner_root / "plugins/universal_settings/adapters";
    std::error_code error;
    std::map<std::filesystem::path, std::filesystem::file_time_type> current;
    std::map<std::filesystem::path, std::string> contents;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (it->is_regular_file() && universal::ini::lower(it->path().extension().string()) == ".ini") {
            current[it->path()] = stamp(it->path());
            if (notified) contents[it->path()] = file_contents(it->path());
        }
    if (current == custom_adapter_files && custom_manifests(runner_root / "plugins") == custom_manifest_stamps &&
        (!notified || (contents == custom_adapter_contents && manifest_contents(runner_root / "plugins") == custom_manifest_contents))) return;
    load_adapters(runner_root / "plugins");
    publish_adapters();
}

void publish_adapters() {
    size_t switches = 0, mods = 0;
    for (auto& adapter : adapters) if (publish(adapter)) { ++mods; switches += adapter.switches; }
    if (!state.announced) {
        state.announced = true;
        log(VISE_LOG_INFO, "universal_settings: found " + std::to_string(switches) + " settings in the config files of " +
                               std::to_string(mods) + " mods");
    }
}

void report_page(bool active) {
    universal::menu_pipe::emit(state.host, "universal_settings:page_state",
                               std::string("{\"protocol\":1,\"active\":") + (active ? "true" : "false") + "}");
}

std::string mod_settings_files() {
    std::set<std::string> ids;
    if (!runner_root.empty()) for (const auto& folder : {runner_root / "plugins/mod_settings", runner_root / "packages/mod_settings/plugins/mod_settings"}) {
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            if (it->path().extension() != ".json" || !it->is_regular_file()) continue;
            std::string text;
            if (!universal::ini::read(it->path(), text)) continue;
            universal::json::Value value;
            if (universal::json::Reader(text).read(value) && value.num("version") == 1) {
                const auto id = value.text("id");
                if (!id.empty() && id.size() <= 64 && std::all_of(id.begin(), id.end(), [](unsigned char c) {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
                })) ids.insert(id);
            }
        }
    }
    std::string out = "[";
    for (const auto& id : ids) { if (out.size() > 1) out += ','; out += universal::ini::quote(id); }
    return out + "]";
}

void publish_hubs(bool force = false) {
    if (!state.host) return;
    const bool mod = GetModuleHandleW(L"mod-settings.asi") || GetModuleHandleW(L"mod_settings.asi");
    const bool mcm = GetModuleHandleW(L"MCM.asi");
    const auto files = mod_settings_files();
    const int status = (mod ? 1 : 0) | (mcm ? 2 : 0);
    if (!force && state.hubs == status && state.hub_files == files) return;
    state.hubs = status; state.hub_files = files;
    universal::menu_pipe::emit(state.host, "universal_settings:hubs",
        std::string("{\"protocol\":1,\"mod_settings\":") + (mod ? "true" : "false") +
        ",\"leonida_mcm\":" + (mcm ? "true" : "false") + ",\"mod_settings_files\":" + files + "}");
}

void VISE_CALL on_discover(void*, vise_str_view_t, vise_str_view_t) {
    if (page.ready()) report_page(true);
    publish_own_config();
    publish_hubs(true);
    publish_adapters();
}

void schedule_reload(const universal::ini::Mod& mod) {
    const auto custom = universal::ini::valid_reload_event(mod.reload_event);
    const auto native = universal::ini::valid_reload_plugin(mod.reload_plugin);
    if (!custom && !native && !mod.reload_scripts && mod.live != "unknown" && mod.live != "reload") return;
    auto& reload = reloads[mod.id];
    reload.event = custom ? mod.reload_event : mod.reload_scripts ? "" : "universal_settings:reload";
    reload.plugin = native ? mod.reload_plugin : "";
    reload.scripts = mod.reload_scripts;
    reload.due = GetTickCount64() + 1000;
}

void request_scripts_reload() { scripts_reload_requested.store(true); }

bool reload_scripts() {
    using ReloadScripts = vise_status_t (VISE_CALL*)(char*, size_t, size_t*);
    for (const auto module : {GetModuleHandleW(L"vise-luau.asi"), GetModuleHandleW(nullptr)}) {
        const auto reload = module ? reinterpret_cast<ReloadScripts>(GetProcAddress(module, "vise_luau_dev_reload")) : nullptr;
        if (!reload) continue;
        char output[512]{};
        size_t length = 0;
        if (reload(output, sizeof(output), &length) != VISE_OK) return false;
        const auto result = std::string(output, std::min(length, sizeof(output) - 1));
        return result.find("\"ok\":true") != std::string::npos;
    }
    return false;
}

bool reload_native(const std::string& target) {
    if (!universal::ini::valid_reload_plugin(target)) return false;
    using ReloadPlugin = int (VISE_CALL*)(const char*);
    for (const auto module : {GetModuleHandleW(L"vise_core.dll"), GetModuleHandleW(nullptr)}) {
        const auto reload = module ? reinterpret_cast<ReloadPlugin>(GetProcAddress(module, "vise_core_reload_plugin")) : nullptr;
        if (reload) return reload(target.c_str()) != 0;
    }
    return false;
}

bool can_reload_native(const std::string& target) {
    return universal::ini::native_reload_target(runner_root, target);
}

void process_reloads() {
    std::map<std::string, Reload> due;
    bool scripts = false;
    {
        const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
        const auto now = GetTickCount64();
        for (auto it = reloads.begin(); it != reloads.end();) {
            if (now < it->second.due) { ++it; continue; }
            due.emplace(it->first, it->second);
            it = reloads.erase(it);
        }
    }
    for (const auto& [id, reload] : due) {
        const auto body = "{\"protocol\":1,\"mod_id\":" + universal::ini::quote(id) + "}";
        if (!reload.event.empty()) universal::menu_pipe::emit(state.host, reload.event.c_str(), body);
        scripts = scripts || reload.scripts;
        if (!reload.plugin.empty()) {
            if (!can_reload_native(reload.plugin))
                log(VISE_LOG_WARN, "universal_settings: " + reload.plugin + " is not a VISE native plugin; not reloading it");
            else if (reload_native(reload.plugin))
                log(VISE_LOG_INFO, "universal_settings: requested targeted reload of " + reload.plugin + " for " + id);
            else
                log(VISE_LOG_WARN, "universal_settings: could not request targeted reload of " + reload.plugin + " for " + id);
        }
    }
    if (scripts) request_scripts_reload();
}

// Writes a setting to its mod's own file, if it has one.
void save(const std::string& id, const std::string& key, const std::string& value) {
    const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
    for (auto& adapter : adapters) {
        if (adapter.mod.id != id) continue;
        for (const auto& item : adapter.mod.switches) {
            if (item.id != key) continue;
            bool changed = false;
            if (!universal::ini::write(adapter.file, item, value, adapter.mod.create, &changed)) {
                log(VISE_LOG_WARN, "universal_settings: could not save " + id + "." + key + " to " + adapter.file.string());
                (void)publish(adapter); // show what the file really says
            } else if (changed) {
                adapter.stamp = stamp(adapter.file);
                adapter.content = file_contents(adapter.file);
                log(VISE_LOG_INFO, "universal_settings: " + id + ": " + key + " = " + value + ", saved to " + adapter.file.filename().string());
                schedule_reload(adapter.mod);
                for (const auto& dependent : adapter.mod.switches) {
                    if (universal::ini::depends_on(dependent, item)) {
                        std::string text;
                        if (universal::ini::read(adapter.file, text) &&
                            !page.ranges(adapter.mod.id, universal::ini::rows(adapter.mod, text)))
                            log(VISE_LOG_WARN, "universal_settings: could not update native slider ranges for " + id);
                        (void)publish(adapter);
                        break;
                    }
                }
            }
            return;
        }
    }
}

// Files are written at once, so nothing is lost when the game is closed from the pause menu.
// The script hears about it when the game runs again.
void apply_page_changes(const std::vector<universal::page::Change>& changes) {
    for (const auto& change : changes) {
        if (change.setting == universal::page::menu_action) {
            universal::menu_pipe::emit(state.host, "universal_settings:page_set", "{\"protocol\":1,\"mod_id\":" +
                universal::ini::quote(change.mod) + ",\"setting_id\":" + universal::ini::quote(change.setting) + "}");
            continue;
        }
        if (change.mod == "universal_settings") save_own_setting(change.setting, change.value);
        else save(change.mod, change.setting, change.value);
        if (!change.menu_row.empty() && (change.value == "true" || change.value == "false")) {
            {
                const std::lock_guard<std::mutex> lock(mutex);
                commands.emplace_back(change.menu_row, change.value == "true" ? 1 : 0);
            }
            start(false);
        }
        const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
        unsent[{change.mod, change.setting}] = change;
    }
}

void poll_controller() {
    const auto now = GetTickCount64();
    const bool coarse = state.controller_fine.load();
    const bool controller_open = coarse && page.controller_open();
    auto last = state.controller_last_poll.load();
    if (controller_open && (!last || now - last >= universal::controller::poll_interval) &&
        state.controller_last_poll.compare_exchange_strong(last, now)) {
        if (!state.controller_since.load()) state.controller_since.store(now);
        const auto pad = universal::controller::poll();
        if (pad.connected && !state.controller_connected_reported.exchange(true))
            log(VISE_LOG_INFO, std::string("universal_settings: controller input from ") + pad.backend);
        else if (!pad.connected && now - state.controller_since.load() > 3000 && !state.controller_missing_reported.exchange(true))
            log(VISE_LOG_INFO, "universal_settings: no controller backend exposed input; regular slider controls still work");
        if (coarse) if (const auto change = page.controller(pad.left, pad.right, now)) apply_page_changes({*change});
    } else if (!controller_open) {
        page.reset_controller();
        state.controller_last_poll.store(0);
    }
}

void save_page_changes() {
    page.modifier(state.shift.load());
    auto changes = page.poll();
    apply_page_changes(changes);
}

void send_page_changes() {
    std::map<std::pair<std::string, std::string>, universal::page::Change> changes;
    { const std::lock_guard<std::recursive_mutex> lock(adapters_mutex); changes.swap(unsent); }
    for (const auto& [key, change] : changes) {
        using universal::ini::quote;
        universal::menu_pipe::emit(state.host, "universal_settings:page_set", "{\"protocol\":1,\"mod_id\":" + quote(change.mod) +
            ",\"setting_id\":" + quote(change.setting) + ",\"value\":" + (change.text ? quote(change.value) : change.value) +
            ",\"direct\":" + (!change.menu_row.empty() ? "true" : "false") + "}");
    }
}

int32_t VISE_CALL on_select(void*, vise_handle_t entry) {
    std::string mod;
    for (const auto& [id, item] : entries)
        if (item.handle.id == entry.id && item.handle.generation == entry.generation) { mod = id; break; }
    save_page_changes();
    const auto status = page.open(mod);
    if (status != VISE_OK) log(VISE_LOG_WARN, "universal_settings: the settings page did not open (status " + std::to_string(status) + ")");
    return 1;
}

vise_status_t add_entry(const std::string& name, vise_handle_t& handle) {
    const auto* host = state.host;
    if (host->size < offsetof(vise_host_api_v1, register_pause_entry) + sizeof(host->register_pause_entry) || !host->register_pause_entry)
        return VISE_ERR_NOT_SUPPORTED;
    vise_pause_entry_desc_v1 desc{};
    desc.size = sizeof(desc);
    desc.flags = VISE_PAUSE_ENTRY_FLAG_NONE;
    desc.label = {name.data(), name.size()};
    desc.on_select = &on_select;
    return host->register_pause_entry(host->ctx, &desc, &handle);
}

std::string entry_label(const std::string& id, const std::string& name) {
    constexpr const char* marker = " [US]";
    if (id == "universal_settings") return universal::ini::bounded_text(name, 255);
    if (universal::ini::lower(name).ends_with(" [us]")) return universal::ini::bounded_text(name, 255);
    auto label = universal::ini::bounded_text(name, 255 - std::strlen(marker));
    while (!label.empty() && label.back() == ' ') label.pop_back();
    return label + marker;
}

void refresh_entries() {
    if (!state.host || !state.host->unregister_pause_entry) return;
    const auto mods = page.names();
    for (auto entry = entries.begin(); entry != entries.end();) {
        const auto mod = mods.find(entry->first);
        if (mod != mods.end() && entry->second.name == mod->second) { ++entry; continue; }
        (void)state.host->unregister_pause_entry(state.host->ctx, entry->second.handle);
        alias_failures.erase(entry->first);
        entry = entries.erase(entry);
    }
    std::vector<std::pair<std::string, std::string>> order(mods.begin(), mods.end());
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) {
        return a.first == "universal_settings" && b.first != "universal_settings";
    });
    const auto limit = entries.contains("universal_settings") || mods.contains("universal_settings") ? 60u : 59u;
    if (entries.size() < limit) entry_failures.erase("");
    for (const auto& [id, name] : order) {
        if (name.empty()) continue;
        const auto own = entries.find(id);
        if (page.owns_pause_entry(id)) {
            if (own != entries.end()) {
                (void)state.host->unregister_pause_entry(state.host->ctx, own->second.handle);
                entries.erase(own);
            }
            if (alias_failures.insert(id).second)
                log(VISE_LOG_INFO, "universal_settings: " + name + " owns its pause menu; keeping its own");
            continue;
        }
        bool existing_alias = false;
        for (const auto& alias : page.pause_entries(id)) {
            if (alias.empty() || alias.size() > 255 || (own != entries.end() && own->second.name == alias)) continue;
            vise_handle_t handle{};
            const auto probe = add_entry(alias, handle);
            if (probe == VISE_ERR_ALREADY_REGISTERED) {
                if (own != entries.end()) {
                    (void)state.host->unregister_pause_entry(state.host->ctx, own->second.handle);
                    entries.erase(own);
                }
                if (alias_failures.insert(id).second)
                    log(VISE_LOG_INFO, "universal_settings: " + name + " already has a pause entry named " + alias + "; keeping its own");
                existing_alias = true;
                break;
            }
            if (probe == VISE_OK) (void)state.host->unregister_pause_entry(state.host->ctx, handle);
        }
        if (existing_alias) continue;
        alias_failures.erase(id);
        if (entries.contains(id) || entry_failures.contains(id)) continue;
        if (entries.size() >= limit) {
            if (entry_failures.insert("").second) log(VISE_LOG_INFO, "universal_settings: VISE Plugins entry limit reached; no more individual mod pages can be added");
            break;
        }
        const auto label = universal::ini::bounded_text(name, 255);
        vise_handle_t handle{};
        const auto existing = label + " Settings";
        if (existing.size() <= 255) {
            // VISE does not expose enumeration. A successful registration followed by removal is
            // a same-tick probe; ALREADY_REGISTERED means the mod already provides this exact page.
            const auto probe = add_entry(existing, handle);
            if (probe == VISE_ERR_ALREADY_REGISTERED) {
                entry_failures.insert(id);
                log(VISE_LOG_INFO, "universal_settings: " + name + " already has an entry in VISE Plugins; keeping its own");
                continue;
            }
            if (probe == VISE_OK) (void)state.host->unregister_pause_entry(state.host->ctx, handle);
        }
        handle = {};
        const auto probe = add_entry(label, handle);
        if (probe == VISE_ERR_ALREADY_REGISTERED) {
            entry_failures.insert(id);
            log(VISE_LOG_INFO, "universal_settings: " + name + " already has an entry in VISE Plugins; keeping its own");
            continue;
        }
        if (probe == VISE_OK) (void)state.host->unregister_pause_entry(state.host->ctx, handle);
        handle = {};
        const auto marked = entry_label(id, name);
        auto status = add_entry(marked, handle);
        if (status == VISE_OK) {
            entries[id] = {name, handle};
            log(VISE_LOG_INFO, "universal_settings: open it with Pause > VISE Plugins > " + marked);
        }
        else if (status == VISE_ERR_ALREADY_REGISTERED) {
            entry_failures.insert(id);
            log(VISE_LOG_INFO, "universal_settings: " + name + " already has an entry in VISE Plugins; keeping its own");
        } else if (status == VISE_ERR_OUT_OF_MEMORY) {
            if (entry_failures.insert("").second) log(VISE_LOG_INFO, "universal_settings: VISE Plugins is full; no more individual mod pages can be added");
        } else if (status != VISE_ERR_NOT_SUPPORTED && status != VISE_ERR_UNAVAILABLE) {
            if (entry_failures.insert(id).second) log(VISE_LOG_WARN, "universal_settings: could not add " + name + " to VISE Plugins (status " + std::to_string(status) + ")");
        }
    }
}

void update_page() {
    vise_gameui_api_v1 api{};
    const bool first = !page.ready();
    if (first) {
        if (universal::page::Page::find_api(api)) page.connect(api);
        else if (state.elapsed > 20 && !state.menu_reported) {
            state.menu_reported = true;
            if (GetModuleHandleW(L"vise-mod-settings.asi"))
                log(VISE_LOG_INFO, "universal_settings: this VISE has no native settings pages; the switches are offered to vise-mod-settings.asi");
            else
                log(VISE_LOG_WARN, "universal_settings: NO SETTINGS MENU: it needs VISE 1.2.0 or newer (or vise-mod-settings.asi on an older VISE)");
        }
    }
    std::string note;
    const auto status = page.sync(note);
    if (!note.empty()) log(VISE_LOG_INFO, "universal_settings: native Settings page: " + note);
    if (first && page.ready()) {
        report_page(true);
    } else if (first && status != VISE_OK && status != VISE_ERR_UNAVAILABLE && !state.menu_reported) {
        state.menu_reported = true;
        log(VISE_LOG_WARN, "universal_settings: NO SETTINGS MENU: VISE's native settings pages do not work on this game build (status " + std::to_string(status) + ")");
    }
    if (page.ready()) refresh_entries();
}

void VISE_CALL on_page(void*, vise_str_view_t, vise_str_view_t body) {
    universal::json::Value value;
    if (!body.data || !universal::json::Reader({body.data, body.len}).read(value)) {
        log(VISE_LOG_WARN, "universal_settings: a mod's settings could not be read");
        return;
    }
    if (value.text("id") == "universal_settings") if (auto* rows = value.get("rows")) {
        const std::lock_guard<std::recursive_mutex> lock(adapters_mutex);
        for (auto& [key, row] : rows->items) {
            const auto id = row.text("id");
            if (id == "discovery_mode") {
                if (auto* current = row.get("value"); current && current->type == universal::json::Value::Type::number)
                    current->number = own_config.discovery_mode == universal::ini::Discovery::safe ? 0 :
                        own_config.discovery_mode == universal::ini::Discovery::aggressive ? 2 : 1;
                continue;
            }
            if (id != "controller_fine" && id != "discover_vise_menu") continue;
            if (auto* current = row.get("value"); current && current->type == universal::json::Value::Type::boolean)
                current->boolean = id == "controller_fine" ? own_config.controller : own_config.discovery;
        }
    }
    if (!page.receive(value)) log(VISE_LOG_WARN, "universal_settings: a mod's settings could not be read");
    state.next_page = state.elapsed + 0.5; // more may follow
}

void VISE_CALL on_page_gone(void*, vise_str_view_t, vise_str_view_t body) {
    universal::json::Value value;
    if (body.data && universal::json::Reader({body.data, body.len}).read(value)) page.forget(value.text("id"));
}

void VISE_CALL on_changed(void*, vise_str_view_t, vise_str_view_t body) {
    universal::json::Value event;
    if (!body.data || !universal::json::Reader({body.data, body.len}).read(event) || event.text("source") == "registration") return;
    const auto* value = event.get("value");
    if (!value) return;
    using Type = universal::json::Value::Type;
    if (event.text("mod_id") == "universal_settings" && event.text("setting_id") == "controller_fine" && value->type == Type::boolean)
        set_controller_fine(value->boolean);
    if (event.text("mod_id") == "universal_settings" && event.text("setting_id") == "discovery_mode" && value->type == Type::string) {
        save_own_setting("discovery_mode", value->string);
        return;
    }
    if (event.text("mod_id") == "universal_settings" && value->type == Type::boolean) {
        save_own_setting(event.text("setting_id"), value->boolean ? "true" : "false");
        return;
    }
    if (value->type == Type::boolean) save(event.text("mod_id"), event.text("setting_id"), value->boolean ? "true" : "false");
    else if (value->type == Type::number) save(event.text("mod_id"), event.text("setting_id"), universal::ini::shortest(value->number));
    else if (value->type == Type::string) save(event.text("mod_id"), event.text("setting_id"), value->string);
}

void VISE_CALL on_reload_scripts(void*, vise_str_view_t, vise_str_view_t body) {
    universal::json::Value event;
    if (!body.data || !universal::json::Reader({body.data, body.len}).read(event) || event.num("protocol") != 1) return;
    request_scripts_reload();
}

void VISE_CALL on_key(void*, uint32_t vk, int32_t down, uint32_t modifiers) {
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) state.shift.store(down != 0);
    else state.shift.store((modifiers & VISE_KEY_MOD_SHIFT) != 0);
}

void VISE_CALL on_tick(void*, double dt) {
    state.elapsed += dt;
    if (state.enabled && state.elapsed >= state.next_scan) {
        state.next_scan = state.elapsed + (state.pipe_attempted ? 30 : 10);
        ensure_pipe();
        start(true);
    }
    save_page_changes();
    poll_controller();
    send_page_changes();
    process_reloads();
    if (state.elapsed >= state.next_page) {
        state.next_page = state.elapsed + 0.5;
        update_page();
    }
    // The mod's own menu or the player may have changed the file.
    if (state.elapsed >= state.next_check) {
        state.next_check = state.elapsed + 2;
        check_files();
        publish_hubs();
    }
}
} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!host || !info) return VISE_ERR_INVALID_ARG;
    if (host->size < offsetof(vise_host_api_v1, emit_event) + sizeof(host->emit_event) ||
        host->abi_major != VISE_ABI_MAJOR || host->abi_minor < 3) return VISE_ERR_ABI_MISMATCH;
    if (state.host) return VISE_ERR_ALREADY_REGISTERED;
    if (!host->register_tick || !host->unregister_tick || !host->subscribe_event ||
        !host->unsubscribe_event || !host->emit_event) return VISE_ERR_NOT_SUPPORTED;
    *info = {};
    info->size = sizeof(*info); info->abi_major = VISE_ABI_MAJOR; info->abi_minor = 3;
    info->name = text(kName); info->version = text(kVersion); info->author = text(kAuthor);
    state.host = host; state.elapsed = 0; state.next_scan = 0; state.next_check = 0; state.next_page = 0; state.menu_reported = false;
    state.hubs = -1; state.hub_files.clear();
    state.enabled = false; state.pipe_attempted = false; state.announced = false;
    scripts_reload_requested.store(false);
    entries.clear(); entry_failures.clear(); alias_failures.clear();
    universal::menu_pipe::stopping.store(false);
    HMODULE module = nullptr;
    wchar_t path[32768]{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&on_tick), &module) &&
        GetModuleFileNameW(module, path, 32768)) {
        const std::filesystem::path plugin(path);
        runner_root = plugin.parent_path().parent_path();
        own_config_path = plugin.parent_path() / "UniversalSettings.ini";
        legacy_own_config_path = plugin.parent_path() / "universal_settings.ini";
        if (!universal::ini::file_exists(legacy_own_config_path))
            legacy_own_config_path = plugin.parent_path() / "universal_settings_config.ini";
        load_own_config();
        load_adapters(plugin.parent_path());
        file_watcher.directory(runner_root / "plugins");
        file_watcher.directory(runner_root / "mods");
        file_watcher.directory(runner_root / "mods" / "vicehook");
        file_watcher.directory(runner_root / "scripts");
        file_watcher.directory(runner_root / "packages", true);
    }
    if (host->subscribe_event(host->ctx, text(universal::menu_pipe::scan_event), &on_scan, nullptr, &state.scan) != VISE_OK ||
        host->subscribe_event(host->ctx, text(universal::menu_pipe::set_event), &on_set, nullptr, &state.set) != VISE_OK ||
        host->subscribe_event(host->ctx, text(universal::menu_pipe::invoke_event), &on_invoke, nullptr, &state.invoke) != VISE_OK ||
        host->subscribe_event(host->ctx, text("universal_settings:discover"), &on_discover, nullptr, &state.discover) != VISE_OK ||
        host->subscribe_event(host->ctx, text("universal_settings:changed"), &on_changed, nullptr, &state.changed) != VISE_OK ||
        host->subscribe_event(host->ctx, text("universal_settings:page"), &on_page, nullptr, &state.page) != VISE_OK ||
        host->subscribe_event(host->ctx, text("universal_settings:page_gone"), &on_page_gone, nullptr, &state.page_gone) != VISE_OK ||
        host->subscribe_event(host->ctx, text("universal_settings:reload_scripts"), &on_reload_scripts, nullptr, &state.script_reload) != VISE_OK ||
        host->register_tick(host->ctx, &on_tick, nullptr, &state.tick) != VISE_OK) {
        vise_plugin_shutdown(host);
        return VISE_ERR_UNAVAILABLE;
    }
    if (host->size >= offsetof(vise_host_api_v1, unregister_key) + sizeof(host->unregister_key) &&
        host->register_key && host->unregister_key) {
        const auto status = host->register_key(host->ctx, &on_key, nullptr, &state.key);
        if (status != VISE_OK) log(VISE_LOG_INFO, "universal_settings: keyboard fine-step modifier unavailable; paired fine rows still work");
    }
    saving.store(true);
    saver = std::thread([] {
        // The game's ticks stop while it is paused, which is when the page is open.
        ULONGLONG last_save = 0;
        ULONGLONG last_check = 0;
        ULONGLONG notification = 0;
        for (bool open = false; saving.load(); Sleep(20)) {
            const bool was = open;
            open = page.ready() && page.is_open();
            const auto now = GetTickCount64();
            if ((open || was) && (open != was || now - last_save >= 100)) {
                save_page_changes(); last_save = now;
            }
            if (open) poll_controller();
            else if (was) { page.reset_controller(); state.controller_last_poll.store(0); }
            if (file_watcher.changed() && !notification) notification = now + 100;
            if ((notification && now >= notification) || (open && now - last_check >= 2000)) {
                const bool notified = notification && now >= notification;
                if (notified) notification = 0;
                check_files(notified);
                last_check = now;
            }
        }
    });
    script_reloader = std::thread([] {
        while (saving.load()) {
            if (scripts_reload_requested.exchange(false)) {
                if (reload_scripts()) log(VISE_LOG_INFO, "universal_settings: requested full Luau script reload");
                else log(VISE_LOG_WARN, "universal_settings: could not request full Luau script reload");
            }
            Sleep(100);
        }
    });
    publish_hubs(true);
    // The script asks for these with universal_settings:discover once it is up.
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (state.host != host || !host) return;
    universal::menu_pipe::stopping.store(true);
    if (worker.joinable()) worker.join();
    saving.store(false);
    if (saver.joinable()) saver.join();
    if (script_reloader.joinable()) script_reloader.join();
    save_page_changes();
    for (const auto& [id, entry] : entries) if (entry.handle.id) (void)host->unregister_pause_entry(host->ctx, entry.handle);
    entries.clear(); entry_failures.clear(); alias_failures.clear();
    page.reset();
    universal::controller::shutdown();
    unsent.clear();
    reloads.clear();
    { std::lock_guard<std::mutex> lock(mutex); commands.clear(); }
    if (state.scan.id) host->unsubscribe_event(host->ctx, state.scan);
    if (state.set.id) host->unsubscribe_event(host->ctx, state.set);
    if (state.invoke.id) host->unsubscribe_event(host->ctx, state.invoke);
    if (state.discover.id) host->unsubscribe_event(host->ctx, state.discover);
    if (state.changed.id) host->unsubscribe_event(host->ctx, state.changed);
    if (state.page.id) host->unsubscribe_event(host->ctx, state.page);
    if (state.page_gone.id) host->unsubscribe_event(host->ctx, state.page_gone);
    if (state.script_reload.id) host->unsubscribe_event(host->ctx, state.script_reload);
    if (state.key.id && host->size >= offsetof(vise_host_api_v1, unregister_key) + sizeof(host->unregister_key) && host->unregister_key)
        host->unregister_key(host->ctx, state.key);
    state.key = {}; state.shift.store(false);
    state.page = {}; state.page_gone = {}; state.script_reload = {};
    if (state.tick.id) host->unregister_tick(host->ctx, state.tick);
    state.host = nullptr; state.scan = {}; state.set = {}; state.invoke = {}; state.tick = {}; state.discover = {}; state.changed = {};
    file_watcher.clear();
    state.running.store(false); state.requested = false; state.enabled = false; state.pipe_attempted = false;
    set_controller_fine(false);
}
