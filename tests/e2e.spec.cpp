// The whole chain in one process: VISE's core and native Settings Pages, its released Luau
// plugin, and our built bridge and scripts. Only the game's own drawing is missing. Every
// setting is changed and restored in copies of the installed mods' files.
#include <vise/game_ui_runtime.hpp>
#include <vise/offline_plugin.hpp>
#include "../src/native/settings_page.hpp"
#include "adapters.generated.hpp"

#include <atomic>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <thread>

namespace {
namespace fs = std::filesystem;
namespace ini = universal::ini;
using vise::offline::Core;
using vise::core::GameUiRuntime;

GameUiRuntime& game() { static auto* runtime = new GameUiRuntime; return *runtime; }
uint32_t opened = 0;
std::vector<std::string> trouble;
int checks = 0;
std::atomic<int> mystery_loads{0};
std::atomic<int> active_logs{0}, unavailable_logs{0}, mismatch_logs{0};
std::atomic<int> menu_actions{0};
std::atomic<int> paused_adapter_logs{0}, adapter_logs{0};

void expect(bool ok, const std::string& message) {
    ++checks;
    if (ok) return;
    std::fprintf(stderr, "e2e.spec: %s\n", message.c_str());
    std::fflush(stderr);
    std::_Exit(1);
}

void sink(void*, vise_log_level_t level, vise_str_view_t message) noexcept {
    const std::string text(message.data, message.len);
    if (text.find("mystery: loaded") != std::string::npos) ++mystery_loads;
    if (text.find("menu action fixture: opened") != std::string::npos) ++menu_actions;
    if (text.find("universal_settings: active adapters:") != std::string::npos) ++active_logs;
    if (text.find("universal_settings: active adapters:") != std::string::npos) ++adapter_logs;
    if (text.find("universal_settings: active adapters:") != std::string::npos && text.find("Paused Custom") != std::string::npos)
        ++paused_adapter_logs;
    if (text.find("universal_settings: adapter versions unavailable") != std::string::npos &&
        text.find("Mystery Mod") != std::string::npos) ++unavailable_logs;
    if (text.find("universal_settings: adapter version mismatches:") != std::string::npos &&
        text.find("Versioned (intended 0.0.1, installed ") != std::string::npos) ++mismatch_logs;
    const bool version_warning = level == VISE_LOG_WARN &&
        (text.find("universal_settings: adapter version mismatches:") != std::string::npos ||
         text.find("universal_settings: adapter versions unavailable") != std::string::npos);
    const bool bad = level == VISE_LOG_ERROR || (level == VISE_LOG_WARN && text.find("universal_settings") != std::string::npos && !version_warning);
    if (level == VISE_LOG_ERROR) std::printf("  [error] %s\n", text.c_str());
    if (bad || (text.find("universal_settings") != std::string::npos && text.find("saved to") == std::string::npos && text.find("registered") == std::string::npos))
        std::printf("  %s%s\n", bad ? "[problem] " : "", text.c_str());
    if (bad) trouble.push_back(text);
}

std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
void spill(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

uint64_t now_ms() { return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }

std::string words(uint32_t hash) {
    for (const auto& [key, text] : game().settings_page_texts) if (key == hash) return text;
    return {};
}
std::string dynamic_words(uint32_t hash) {
    const auto entry = vise::core::game_ui_text_lookup_entry(hash);
    if (!entry) return {};
    const auto vtable = *static_cast<void***>(entry);
    const auto get = reinterpret_cast<bool (*)(void*, int, void*)>(vtable[1]);
    std::array<unsigned char, 0x20> record{};
    if (!get || !get(entry, 0, record.data())) return {};
    const char* text = nullptr;
    std::memcpy(&text, record.data() + 0x18, sizeof(text));
    return text ? text : "";
}

// A row as the player sees it.
struct Seen { size_t slot; std::string tab, section, label; uint32_t kind; };
std::vector<Seen> screen() {
    std::vector<Seen> out;
    auto& ui = game();
    for (size_t i = 0; i < ui.settings_page_rows.size(); ++i) {
        const auto& row = ui.settings_page_rows[i];
        if (!row.active) continue;
        for (const auto& section : ui.settings_sections) if (section.active && section.id == row.section_id)
            for (const auto& tab : ui.settings_tabs) if (tab.active && tab.id == section.tab_id)
                out.push_back({i, tab.label, section.label, words(row.label_hash), row.kind});
    }
    return out;
}
std::optional<Seen> find(const std::string& mod, const std::string& label, const std::string& category = {}) {
    std::string title;
    for (const auto& page : game().settings_pages) if (page.active && (!opened || page.id == opened)) title = page.title;
    for (const auto& row : screen())
        if ((title == mod || row.section.rfind(mod, 0) == 0 || row.tab == mod || row.tab.rfind(mod + " (", 0) == 0 ||
             (row.tab.size() >= 5 && mod.rfind(row.tab, 0) == 0)) && row.label == label &&
            (category.empty() || row.section == category || row.section.rfind(category + " (", 0) == 0)) return row;
    return std::nullopt;
}
double value(const Seen& row) {
    auto& ui = game();
    if (row.kind == VISE_SETTINGS_ROW_FLOAT) return ui.settings_page_float_values[row.slot];
    return ui.settings_page_int_values[row.slot] - (row.kind == VISE_SETTINGS_ROW_LIST ? ui.settings_page_rows[row.slot].list_base : 0);
}
// What the game does when the player moves a control.
void click(const Seen& row, double to) {
    auto& ui = game();
    if (row.kind == VISE_SETTINGS_ROW_FLOAT) {
        ui.settings_page_float_values[row.slot] = static_cast<float>(to);
        vise::core::game_ui_settings_value_changed(&ui.settings_page_float_values[row.slot]);
    } else {
        ui.settings_page_int_values[row.slot] = static_cast<int32_t>(to) + (row.kind == VISE_SETTINGS_ROW_LIST ? ui.settings_page_rows[row.slot].list_base : 0);
        vise::core::game_ui_settings_value_changed(&ui.settings_page_int_values[row.slot]);
    }
}

// Answers like VISE Menu's control pipe; remembers the toggles it was sent.
struct Pipe {
    std::atomic<bool> stop{false}, on{false};
    std::atomic<int> toggles{0};
    HANDLE pipe = INVALID_HANDLE_VALUE;
    std::thread thread;
    bool open() {
        pipe = CreateNamedPipeW(L"\\\\.\\pipe\\VISE-Menu-Control", PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                PIPE_TYPE_BYTE | PIPE_NOWAIT, 1, 65536, 65536, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) return false;
        thread = std::thread([this] {
            std::string request;
            while (!stop) {
                ConnectNamedPipe(pipe, nullptr);
                char buffer[4096]; DWORD read = 0;
                if (ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) && read) request.append(buffer, read);
                if (request.find('\n') == std::string::npos) {
                    if (GetLastError() == ERROR_BROKEN_PIPE) DisconnectNamedPipe(pipe);
                    Sleep(2);
                    continue;
                }
                std::string reply = "{\"ok\":true,\"cmd\":\"toggle\"}\n";
                if (request.find("list_rows") != std::string::npos) {
                    const bool second = request.find("\"offset\":2") != std::string::npos;
                    const auto row = [](const char* id, const char* page, const char* label, bool value) {
                        return std::string("{\"id\":\"") + id + "\",\"page\":\"" + page + "\",\"label\":\"" + label +
                            "\",\"kind\":\"toggle\",\"bindable\":true,\"value\":" + (value ? "true" : "false") + "}"; };
                    reply = std::string("{\"ok\":true,\"cmd\":\"list_rows\",\"total\":3,\"offset\":") + (second ? "2" : "0") +
                        ",\"count\":" + (second ? "1" : "2") + ",\"truncated\":" + (second ? "false" : "true") +
                        ",\"pages\":[\"self\",\"ext_demo\",\"ext_gpsarrows\"],\"rows\":[" +
                        (second ? row("ext_gpsarrows/fade", "ext_gpsarrows", "Fade", true)
                                : row("self/god_mode", "self", "God mode", false) + "," + row("ext_demo/rain", "ext_demo", "Rain", on)) +
                        "]}\n";
                } else {
                    on = request.find("true") != std::string::npos; ++toggles;
                    reply = "{\"ok\":true,\"cmd\":\"toggle\",\"value\":" + std::string(on ? "true" : "false") + "}\n";
                }
                DWORD written = 0;
                WriteFile(pipe, reply.data(), static_cast<DWORD>(reply.size()), &written, nullptr);
                request.clear();
            }
        });
        return true;
    }
    ~Pipe() { stop = true; if (thread.joinable()) thread.join(); if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe); }
};
} // namespace

extern "C" __declspec(dllexport) int VISE_CALL vise_core_get_gameui_api(void* out, uint32_t size) {
    auto api = game().api;
    // The game would open its Settings screen here.
    api.settings_page_open = [](void*, uint32_t page) -> vise_status_t { opened = page; return VISE_OK; };
    if (size < sizeof(api)) return 0;
    std::memcpy(out, &api, sizeof(api));
    return 1;
}

int main(int argc, char** argv) {
    expect(argc == 6, "usage: e2e.spec <vise-luau.asi> <bridge.asi> <scripts> <runner root> <scratch folder>");
    const fs::path runner(argv[4]), root(argv[5]), staging = root.string() + "-staged";
    for (const auto& old : {root, staging}) {
        if (fs::exists(old)) for (const auto& entry : fs::recursive_directory_iterator(old)) fs::permissions(entry, fs::perms::owner_write, fs::perm_options::add);
        fs::remove_all(old);
    }
    fs::create_directories(root / "plugins");
    fs::copy(argv[3], root / "scripts", fs::copy_options::recursive);
    fs::copy_file(argv[2], root / "plugins" / "UniversalSettings.asi");

    std::map<std::string, std::pair<ini::Mod, fs::path>> installed;
    std::map<std::string, std::string> originals;
    for (const char* text : ini::embedded) for (auto& mod : ini::parse_manifest(text)) {
        const auto file = ini::locate(mod, runner);
        if (!file) { std::printf("  (not installed: %s)\n", mod.name.c_str()); continue; }
        const auto copy = root / fs::relative(*file, runner);
        if (ini::file_exists(*file)) {
            // As mod managers deploy: a read-only hard link to their staged copy.
            const auto staged = staging / fs::relative(*file, runner);
            originals[mod.id] = slurp(*file);
            spill(staged, originals[mod.id]);
            fs::create_directories(copy.parent_path());
            fs::create_hard_link(staged, copy);
            SetFileAttributesW(copy.c_str(), FILE_ATTRIBUTE_READONLY);
        }
        for (const char* dir : ini::plugin_dirs) {
            auto plugin = mod.required_file;
            if (const auto at = plugin.find("{dir}"); at != std::string::npos) plugin.replace(at, 5, dir);
            if (!plugin.empty() && ini::file_exists(runner / plugin)) spill(root / plugin, "");
        }
        installed.emplace(mod.id, std::make_pair(mod, copy));
    }
    if (!installed.contains("panda_mart")) {
        for (const char* text : ini::embedded) for (auto& mod : ini::parse_manifest(text)) if (mod.id == "panda_mart") {
            std::string config, section;
            for (const auto& item : mod.switches) {
                if (item.section != section) { section = item.section; config += "\n[" + section + "]\n"; }
                config += item.key + " = " + item.preset + "\n";
            }
            config += "\n[catalog]\n";
            for (int index = 0; index < 150; ++index)
                config += "; Range 0 to 100\ncatalog_" + std::to_string(index) + " = 1\n";
            const auto staged = staging / "plugins/pandamart.ini";
            const auto copy = root / "plugins/pandamart.ini";
            spill(staged, config);
            fs::create_hard_link(staged, copy);
            SetFileAttributesW(copy.c_str(), FILE_ATTRIBUTE_READONLY);
            spill(root / "plugins/phonemod.asi", "");
            originals[mod.id] = config;
            installed.emplace(mod.id, std::make_pair(mod, copy));
        }
    }
    if (!installed.contains("steam-controller-plus")) {
        for (const char* text : ini::embedded) for (auto& mod : ini::parse_manifest(text)) if (mod.id == "steam-controller-plus") {
            const std::string config = "[Haptics]\nGeneralGain=100\nCrashBoost=0\nCrashMinDamage=3\nCrashMinSpeedDrop=8\n"
                "[RearButtons]\nR4=None\nL4=None\nR5=None\nL5=None\n";
            const auto staged = staging / "plugins/SteamControllerPlus.ini";
            const auto copy = root / "plugins/SteamControllerPlus.ini";
            spill(staged, config);
            fs::create_hard_link(staged, copy);
            SetFileAttributesW(copy.c_str(), FILE_ATTRIBUTE_READONLY);
            spill(root / "plugins/SteamControllerPlus.asi", "");
            originals[mod.id] = config;
            installed.emplace(mod.id, std::make_pair(mod, copy));
        }
    }
    for (const char* text : ini::embedded) for (auto& mod : ini::parse_manifest(text)) {
        if ((mod.id != "better-partner" && mod.id != "lively-npcs" && mod.id != "vise-tweaks") || installed.contains(mod.id)) continue;
        const auto relative = std::string(mod.id == "better-partner" ? "plugins/BetterPartner" :
            mod.id == "lively-npcs" ? "plugins/LivelyNPCs" : "plugins/ViseTweaks");
        std::string config;
        for (const auto& item : mod.switches) {
            if (config.find("[" + item.section + "]") == std::string::npos) config += "[" + item.section + "]\n";
            config += item.key + "=" + (item.kind == ini::Kind::toggle ? (item.preset == "1" ? "true" : "false") : item.preset) + "\n";
        }
        const auto staged = staging / (relative + ".ini"), copy = root / (relative + ".ini");
        spill(staged, config);
        fs::create_hard_link(staged, copy);
        SetFileAttributesW(copy.c_str(), FILE_ATTRIBUTE_READONLY);
        spill(root / (relative + ".asi"), "");
        originals[mod.id] = config;
        installed.emplace(mod.id, std::make_pair(mod, copy));
    }
    expect(!installed.empty(), "the runner folder has no supported mods");
    spill(root / "plugins/MysteryMod.asi", "");
    spill(root / "plugins/MysteryMod.ini", "[Main]\r\n; Label: Cool Thing\r\n; Description: Keep this comment\r\n; Default: false\r\nCoolThing = \"Yes\" ; keep me\r\nAmount = 1\r\n");
    spill(root / "scripts/MysteryMod.luau", "vise.log(\"mystery: loaded\")\n");
    if (!fs::exists(runner / "plugins/NoWitnesses.asi")) {
        spill(root / "plugins/NoWitnesses.asi", "");
        spill(root / "plugins/NoWitnesses.ini", "[NoWitnesses]\nenabled=true\nsight=50\n");
        spill(root / "scripts/no_witnesses.luau",
            "local function register() vise.events.emit(\"universal_settings:register\", { protocol=1, mod={id=\"no_witnesses\",name=\"No Witnesses\",live=\"menu\"}, settings={"
            "{id=\"sight\",label=\"Officer sight\",type=\"integer\",default=50,min=20,max=100,step=5},"
            "{id=\"enabled\",label=\"No Witnesses\",type=\"boolean\",default=true} } }) end\n"
            "vise.events.on(\"universal_settings:discover\", register)\nregister()\n");
    }
    spill(root / "scripts/menu_action_fixture.luau",
        "vise.events.on(\"fixture:open_menu\", function(p) if p.mod_id == \"menu_action\" then vise.log(\"menu action fixture: opened\") end end)\n"
        "local function register() vise.events.emit(\"universal_settings:register\", { protocol=1, mod={id=\"menu_action\",name=\"Action Fixture\",menu_event=\"fixture:open_menu\"}, settings={} }) end\n"
        "vise.events.on(\"universal_settings:discover\", register)\nregister()\n");
    spill(root / "plugins/orphan.ini", "Lost = true\n");
    spill(root / "vise_core.dll", "");
    spill(root / "vise.ini", "[vise]\nauto_skip_intro=false\n");
    spill(root / "plugins/vise.asi", "");
    spill(root / "plugins/vise.ini", "[vise]\nsetting=true\n");
    spill(root / "plugins/UniversalSettings.ini", "[mod]\nid=versioned\nname=Versioned\nfile={dir}/versioned.ini\n"
          "requires={dir}/versioned.asi\nmod_version=0.0.1\n[switch]\nkey=Enabled\nlabel=Enabled\ndefault=1\n"
          "[switch]\nkey=Amount\nlabel=Amount\ntype=integer\nmin=0\nmax=10\nstep=5\nfine_step=1\ndefault=0\n"
          "[switch]\nkey=Floor\nlabel=Floor\ntype=integer\nmin=0\nmax=10\nstep=1\ndefault=0\n"
          "[switch]\nkey=Ceiling\nlabel=Ceiling\ntype=integer\nmin=0\nmax=10\nstep=1\ndefault=10\n"
          "[switch]\nkey=Bounded\nlabel=Bounded\ntype=integer\nmin=0\nmax=10\nstep=1\nmin_from=Floor\nmax_from=Ceiling\ndefault=5\n");
    spill(root / "plugins/versioned.ini", "Enabled=1\nAmount=0\nFloor=0\nCeiling=10\nBounded=5\n");
    wchar_t system[32768]{};
    expect(GetSystemDirectoryW(system, 32768) != 0, "the system directory could not be found");
    fs::copy_file(fs::path(system) / "kernel32.dll", root / "plugins/versioned.asi", fs::copy_options::overwrite_existing);

    Pipe pipe;
    const bool piped = pipe.open();

    game().settings_pages_symbols_ok = true;
    game().image_base = 0x140000000ull;
    vise::core::game_ui_set_settings_pages_ready(game(), true);
    (void)vise::core::make_game_ui_api(game());

    Core core(&sink);
    core.set_pause_menu_enabled(true);
    ::OfflineModule bridge_module(root / "plugins/UniversalSettings.asi"), luau_module{fs::path(argv[1])};
    Core::Plugin bridge(core), luau(core);
    const auto bridge_start = vise::offline::start_offline_plugin(bridge_module, bridge);
    expect(bridge_start.error == vise::offline::PluginLoadError::none, "the bridge did not start: " + bridge_start.message);
    const auto luau_start = vise::offline::start_offline_plugin(luau_module, luau);
    expect(luau_start.error == vise::offline::PluginLoadError::none, "vise-luau did not start: " + luau_start.message);
    using Watch = vise_status_t (VISE_CALL*)(vise_str_view_t);
    const auto watch = luau_module.symbol<Watch>("vise_luau_watch_directory");
    const auto scripts = (root / "scripts").string();
    expect(watch && watch({scripts.data(), scripts.size()}) == VISE_OK, "the scripts folder was refused");

    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.05) expect(core.dispatch(0.05) == VISE_OK, "dispatch failed");
        expect(trouble.empty(), trouble.empty() ? "" : trouble.front());
    };
    run(3);
    expect(mystery_loads >= 1, "the matching script did not load initially");
    expect(active_logs == 1 && unavailable_logs == 1 && mismatch_logs == 1,
           "active adapters, unavailable versions, and mismatches were not logged once each");
    const auto own_config = slurp(root / "plugins/UniversalSettings.ini");
    expect(own_config.find("discover_vise_menu = true") != std::string::npos &&
           own_config.find("controller_coarse = true") != std::string::npos &&
           own_config.find("controller_step_toggle") == std::string::npos,
           "Universal Settings did not create its own config with defaults");

    expect(core.pause_entry_count() > 1, "individual mods are missing from VISE Plugins");
    expect(core.pause_entry_count() <= 60, "the plugin used VISE's entire global entry budget");
    std::map<std::string, uint32_t> menu;
    for (uint32_t id = 1; id <= 256; ++id) {
        opened = 0;
        if (!core.dispatch_pause_select_row(id) || !opened) continue;
        for (const auto& page : game().settings_pages) if (page.active && page.id == opened) menu[page.title] = id;
    }
    expect(!menu.contains("Mod Settings"), "the Mod Settings backup page is still registered");
    expect(menu.contains("Universal Settings") && menu.contains("Mystery Mod"), "Universal Settings or a discovered mod has no individual entry");
    expect(menu.contains("PandaMart"), "PandaMart did not register a native entry");
    expect(menu.contains("SteamControllerPlus"), "SteamControllerPlus did not register under default discovery");
    expect(menu.contains("Better Partner") && menu.contains("Lively NPCs") && menu.contains("ViseTweaks"),
           "current mod adapters did not register under default discovery");
    expect(menu.contains("Action Fixture"), "a cooperating mod with only a menu action had no native entry");
    expect(menu.size() == core.pause_entry_count(), "an entry did not open its own native page");
    if (installed.contains("gta6_custom_radio")) expect(!menu.contains("GTA6 Custom Radio"),
           "Custom Radio's own native/root pause menu was duplicated");
    expect(!menu.contains("Tab Test - Four") && !menu.contains("Tab Test - Eight") && !menu.contains("Tab Test - Nine"),
           "temporary tab fixtures were left in the release");
    std::atomic<bool> paused{false};
    std::atomic<uint32_t> active{0};
    const auto select = [&](const std::string& name) {
        active = 0;
        { std::lock_guard<std::mutex> lock(game().settings_pages_mutex);
          game().settings_page_active_id = 0; game().settings_page_active_screen = nullptr; }
        const auto entry = menu.find(name);
        expect(entry != menu.end(), name + " is not registered in VISE Plugins");
        opened = 0;
        expect(core.dispatch_pause_select_row(entry->second) && opened, name + " did not open from VISE Plugins");
        if (paused) active = opened;
        for (const auto& page : game().settings_pages) if (page.active && page.id == opened) expect(page.title == name, name + " opened the wrong native page");
    };
    if (fs::exists(root / "scripts/no_witnesses.luau")) {
        expect(menu.contains("No Witnesses"), "No Witnesses did not register a native entry");
        select("No Witnesses");
        expect(find("No Witnesses", "Officer sight").has_value() && !find("No Witnesses", "Enabled"),
               "generic No Witnesses switches replaced or duplicated the cooperating sight slider");
    }
    select("Universal Settings");
    expect(find("Universal Settings", "Discover VISE Menu switches").has_value(), "our own switch is missing");
    expect(!menu.contains("VISE"), "VISE's own settings were added");
    select("Action Fixture");
    const auto action = find("Action Fixture", "Open Mod Menu");
    expect(action.has_value() && action->kind == VISE_SETTINGS_ROW_ACTION &&
           words(game().settings_page_rows[action->slot].help_hash) == "Opens this mod's own menu.",
           "the cooperating menu event was not shown as a native action");
    for (int count = 1; count <= 2; ++count) {
        { std::lock_guard<std::mutex> lock(game().settings_pages_mutex);
          game().settings_page_rows[action->slot].action_count = count;
          game().settings_page_rows[action->slot].changed = true; }
        run(0.2);
        expect(menu_actions == count, "a native menu action did not emit its event exactly once");
        run(0.2);
        expect(menu_actions == count, "an unchanged native action was emitted again");
    }
    select("Mystery Mod");
    const auto mystery_row = find("Mystery Mod", "Cool Thing");
    expect(mystery_row.has_value() && !find("Mystery Mod", "Amount") && game().settings_page_rows[mystery_row->slot].int_default == 0 &&
           words(game().settings_page_rows[mystery_row->slot].help_hash).find("Keep this comment") != std::string::npos,
           "an unknown mod's switch, comment default, or help was not found, or its number was taken for one");
    expect(!menu.contains("Orphan"), "a config without its plugin was shown");
    select("Versioned");
    const auto coarse = find("Versioned", "Amount"), fine = find("Versioned", "Amount (fine)");
    expect(coarse.has_value() && fine.has_value() && coarse->kind == VISE_SETTINGS_ROW_FLOAT && fine->kind == VISE_SETTINGS_ROW_FLOAT &&
           game().settings_page_rows[coarse->slot].float_step == 5 && game().settings_page_rows[fine->slot].float_step == 1 &&
           words(game().settings_page_rows[fine->slot].help_hash).find("same setting") != std::string::npos,
           "coarse and fine slider controls were not shown with distinct steps");
    click(*fine, 1);
    run(0.2);
    expect(value(*coarse) == 1 && value(*fine) == 1 && slurp(root / "plugins/versioned.ini").find("Amount=1") != std::string::npos,
           "the fine slider did not update its coarse sibling and original setting");
    click(*coarse, 5);
    run(0.2);
    expect(value(*coarse) == 5 && value(*fine) == 5 && slurp(root / "plugins/versioned.ini").find("Amount=5") != std::string::npos,
           "the coarse slider did not update its fine sibling and original setting");
    const auto floor = find("Versioned", "Floor"), ceiling = find("Versioned", "Ceiling"), bounded = find("Versioned", "Bounded");
    expect(floor.has_value() && ceiling.has_value() && bounded.has_value(), "dynamic range fixture rows were missing");
    click(*floor, 3);
    run(0.2);
    expect(game().settings_page_rows[bounded->slot].int_min == 3, "a native slider minimum did not update while open");
    click(*ceiling, 7);
    run(0.2);
    expect(game().settings_page_rows[bounded->slot].int_max == 7, "a native slider maximum did not update while open");
    if (installed.count("gps_arrows")) {
        select("GPS Arrows");
        std::vector<std::string> sections;
        for (const auto& row : screen()) if (sections.empty() || sections.back() != row.section) sections.push_back(row.section);
        expect(sections == std::vector<std::string>({"General", "Route", "Arrows", "Turn Signs"}), "the original config sections are not shown in order");
    }
    if (installed.count("fluid_smoke_dynamics")) {
        select("Fluid Smoke Dynamics");
        size_t quality = 0;
        for (const auto& section : game().settings_sections)
            if (section.active && section.label == "Simple: Quality") ++quality;
        expect(quality == 2, "repeated headings from the original config were merged");
        const auto gravity = find("Fluid Smoke Dynamics", "Gravity");
        expect(gravity.has_value() && gravity->tab != "Settings" &&
               gravity->section == "Simple: Motion", "the crashing Gravity row was not moved to a smaller native tab");
        const auto fine_gravity = find("Fluid Smoke Dynamics", "Gravity (fine)");
        expect(fine_gravity.has_value() && fine_gravity->tab == gravity->tab &&
               game().settings_page_rows[fine_gravity->slot].float_step == 0.01f,
               "Gravity's fine native slider was missing or separated from its coarse row");
        size_t tab_count = 0;
        bool general = false, shape = false, advanced = false;
        std::string labels_seen;
        for (const auto& tab : game().settings_tabs) if (tab.active) {
            ++tab_count;
            labels_seen += (labels_seen.empty() ? "" : ", ") + tab.label;
            general = general || tab.label == "General";
            shape = shape || tab.label == "Shape / Smoke" || tab.label == "High Smoke" || tab.label == "Low Smoke";
            advanced = advanced || tab.label == "Advanced";
            size_t count = 0;
            for (const auto& row : screen()) if (row.tab == tab.label) ++count;
            expect(count <= universal::page::safe_tab_rows, "a Fluid Smoke tab exceeded the native row-maker safety limit");
            for (const auto& row : screen()) if (row.tab == tab.label)
                expect(row.label != "Restore All (this mod)", "a custom Restore All action was left on a tab");
        }
        expect(tab_count >= 5 && general && shape && advanced && gravity->tab != "Settings 2",
               "Fluid Smoke's options were not split into more navigable, descriptively named tabs: " + labels_seen + "; Gravity: " + gravity->tab);

        const auto enabled = find("Fluid Smoke Dynamics", "Enabled");
        expect(enabled.has_value() && enabled->tab != gravity->tab, "restore-all test needs rows on different tabs");
        const auto& a = game().settings_page_rows[enabled->slot];
        const auto& b = game().settings_page_rows[gravity->slot];
        const auto a_default = a.int_default;
        const auto b_default = b.float_default;
        game().settings_page_int_values[enabled->slot] = a_default ? 0 : 1;
        game().settings_page_float_values[gravity->slot] = b_default == 0 ? 1.0f : 0.0f;
        auto& api = game().api;
        uint32_t other = 0, other_tab = 0, other_section = 0, other_row = 0;
        expect(api.settings_page_create(api.ctx, "Other", &other) == VISE_OK &&
               api.settings_page_tab_add(api.ctx, other, "Settings", &other_tab) == VISE_OK &&
               api.settings_page_section_add(api.ctx, other_tab, "Other", &other_section) == VISE_OK,
               "the restore-all scope test could not create another page");
        vise_gameui_settings_row_desc_v1 other_desc{};
        other_desc.size = sizeof(other_desc); other_desc.kind = VISE_SETTINGS_ROW_BOOL; other_desc.label = "Other"; other_desc.int_default = 0; other_desc.int_value = 1;
        expect(api.settings_page_row_add(api.ctx, other_section, &other_desc, &other_row) == VISE_OK,
               "the restore-all scope test could not add another page's row");
        std::vector<unsigned char> fake_screen(0x1240);
        uint32_t current_tab = 0;
        for (const auto& tab : game().settings_tabs) if (tab.active && tab.page_id == opened) { current_tab = tab.tab_key; break; }
        std::memcpy(fake_screen.data() + 0x1234, &current_tab, sizeof(current_tab));
        game().settings_page_active_id = opened;
        game().settings_page_active_screen = fake_screen.data();
        game().settings_page_active_last_ms = now_ms();
        vise::core::game_ui_settings_restore_all(fake_screen.data());
        expect(game().settings_page_int_values[enabled->slot] == a_default &&
               game().settings_page_float_values[gravity->slot] == b_default,
               "Restore All did not reset rows across tabs of the active mod");
        bool other_unchanged = false;
        for (size_t i = 0; i < game().settings_page_rows.size(); ++i)
            if (game().settings_page_rows[i].id == other_row) other_unchanged = game().settings_page_int_values[i] == 1;
        expect(other_unchanged, "Restore All changed another mod's page");
        game().settings_page_active_screen = nullptr;
        (void)api.settings_page_destroy(api.ctx, other);

    }
    if (piped) {
        for (int i = 0; i < 200 && !menu.contains("Demo"); ++i) { run(0.25); Sleep(10); }
        for (uint32_t id = 1; id <= 256 && !menu.contains("Demo"); ++id) {
            opened = 0;
            if (!core.dispatch_pause_select_row(id) || !opened) continue;
            for (const auto& page : game().settings_pages) if (page.active && page.id == opened) menu[page.title] = id;
        }
        select("Demo");
        expect(find("Demo", "Rain").has_value(), "the VISE Menu extension switch was not discovered");
    }
    select("Universal Settings");
    expect(screen().size() >= 2 && screen().size() <= 3 && find("Universal Settings", "Discover VISE Menu switches").has_value() &&
           (screen().size() == 2 || find("Universal Settings", "Automatic config discovery").has_value()) &&
           !find("Universal Settings", "Controller Y step toggle") &&
           find("Universal Settings", "Controller L2/R2 coarse adjustment").has_value(),
           "another mod leaked onto our own page or a Universal Settings control is missing");
    // From here on the page is open and the game paused: no ticks, as in the game.
    paused = true;
    std::thread keeps_open([&] {
        while (paused) {
            { std::lock_guard<std::mutex> lock(game().settings_pages_mutex);
              const auto current = active.load();
              if (current) { game().settings_page_active_id = current; game().settings_page_active_screen = &opened; game().settings_page_active_last_ms = now_ms(); } }
            Sleep(20);
        }
    });
    const auto until = [](const auto& done) { for (int i = 0; i < 2000; ++i) { if (done()) return true; Sleep(5); } return false; };
    select("Universal Settings");
    const auto paused_adapter = root / "plugins/universal_settings/adapters/paused.ini";
    spill(root / "plugins/paused.ini", "Enabled=true\n");
    spill(paused_adapter, "[mod]\nid=paused_custom\nname=Paused Custom\nfile={dir}/paused.ini\n"
        "[switch]\nkey=Enabled\nlabel=Enabled\ndefault=1\n");
    expect(until([&] { return paused_adapter_logs.load() > 0; }), "player-managed adapters were not detected while the native page was paused");
    run(0.2);
    const auto previous_adapter_logs = adapter_logs.load();
    fs::remove(paused_adapter);
    expect(until([&] { return adapter_logs.load() > previous_adapter_logs; }), "player-managed adapter removal was not detected while paused");
    run(0.2);
    for (const auto& [id, entry] : installed) {
        const auto& [mod, file] = entry;
        if (mod.owns_pause_entry) continue;
        select(mod.name);
        expect(!screen().empty() && !find("Universal Settings", "Discover VISE Menu switches"), mod.name + " contains settings from another mod");
        const auto original = slurp(file);
        const auto rows = ini::rows(mod, original);
        const auto all = ini::script_file(mod.file) ? ini::script_lines(original) : ini::lines(original);
        const auto expected = std::count_if(mod.switches.begin(), mod.switches.end(), [&](const auto& item) {
            return !item.invalid && !item.key.empty() &&
                ((!item.if_present && !ini::script_file(mod.file)) || ini::find(all, item));
        });
        expect(rows.size() == static_cast<size_t>(expected), mod.name + ": some settings are missing");
        for (const auto& row : rows) {
            const auto name = mod.name + ": " + row.item->label;
            const auto label = row.item->display_factor != 1 ? row.item->label +
                (row.item->format == "dollars" && row.item->display_factor == 1000 ? " ($1K)" :
                 " (x" + ini::shortest(row.item->display_factor) + ")") : row.item->label;
            const auto seen = find(mod.name, label, ini::section_title(row.category));
            expect(seen.has_value(), name + " is not on the page");
            const auto& item = *row.item;
            if (item.format == "dollars") {
                const auto help = words(game().settings_page_rows[seen->slot].help_hash);
                expect(help.find("Current: " + universal::page::dollar_amount(std::strtod(row.value.c_str(), nullptr))) != std::string::npos,
                       name + ": exact dollar amount is missing from slider help");
            }
            const auto start = slurp(file);
            const auto number = [&](const std::string& shown) -> double {
                if (item.kind == ini::Kind::toggle) return shown == "true";
                if (item.kind != ini::Kind::list) return std::strtod(shown.c_str(), nullptr);
                for (size_t i = 0; i < item.options.size(); ++i) if (item.options[i].second == shown) return static_cast<double>(i);
                return -1;
            };
            const double before = number(row.value);
            const bool numeric_choice = item.format == "currency";
            const auto native_value = [&]() -> double {
                if (!numeric_choice) return value(*seen);
                const auto& hashes = game().settings_page_rows[seen->slot].option_hashes;
                const auto index = static_cast<size_t>(value(*seen));
                if (index >= hashes.size()) return -1;
                return universal::page::currency_value(words(hashes[index])).value_or(-1);
            };
            const auto choice_index = [&](double wanted) -> double {
                const auto& hashes = game().settings_page_rows[seen->slot].option_hashes;
                for (size_t i = 0; i < hashes.size(); ++i) {
                    const auto choice = universal::page::currency_value(words(hashes[i]));
                    if (choice && std::fabs(*choice - wanted) < 1e-4) return static_cast<double>(i);
                }
                return -1;
            };
            const auto factor = item.display_factor;
            expect(std::fabs(native_value() * factor - before) < 1e-4, name + " does not show the file's value");
            double after = before == 0 ? 1 : 0;
            if (item.kind == ini::Kind::list) after = before + 1 < static_cast<double>(item.options.size()) ? before + 1 : before - 1;
            else if (item.kind != ini::Kind::toggle) after = before + item.step <= item.max + 1e-9 ? before + item.step : before - item.step;
            const auto click_value = [&](double wanted) {
                if (!numeric_choice) return wanted / factor;
                const auto index = choice_index(wanted);
                expect(index >= 0, name + ": numeric choice is missing");
                return index;
            };
            const auto in_file = [&](double wanted) {
                const auto now = ini::rows(mod, slurp(file));
                return now.size() == rows.size() && std::all_of(now.begin(), now.end(), [&](const ini::Row& other) {
                    const auto old = std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.item == other.item; });
                    return old != rows.end() && (other.item == &item ? std::fabs(number(other.value) - wanted) < 1e-4 : other.value == old->value); });
            };
            click(*seen, click_value(after));
            const auto saved = until([&] { return in_file(after); });
            if (!saved) {
                const auto current = ini::rows(mod, slurp(file));
                std::string actual = "<missing>";
                for (const auto& found : current) if (found.item == &item) actual = found.value;
                std::string mismatch;
                for (const auto& current_row : current) {
                    const auto old = std::find_if(rows.begin(), rows.end(), [&](const auto& candidate) { return candidate.item == current_row.item; });
                    if (current_row.item != &item && old != rows.end() && current_row.value != old->value)
                        mismatch += (mismatch.empty() ? "" : ", ") + current_row.item->key + ":" + current_row.value + "/" + old->value;
                }
                int32_t is_open = 0;
                (void)game().api.settings_page_is_open(game().api.ctx, opened, &is_open);
                expect(false, name + " was not saved while paused, or another setting changed with it (before " +
                       ini::shortest(before) + ", wanted " + ini::shortest(after) + ", file " + actual + ", page " + ini::shortest(value(*seen)) +
                       ", target index " + ini::shortest(click_value(after)) + ", changed " + std::to_string(game().settings_page_rows[seen->slot].changed) +
                       ", open " + std::to_string(is_open) + ", active " + std::to_string(game().settings_page_active_id) +
                       "/" + std::to_string(active.load()) + ", opened " + std::to_string(opened) +
                       ", rows " + std::to_string(current.size()) + "/" + std::to_string(rows.size()) + ", mismatch " + mismatch + ")");
            }
            if (item.format == "dollars") {
                expect(until([&] {
                    const auto& native = game().settings_page_rows[seen->slot];
                    return native.dynamic_help_hash != 0 && native.help_hash == native.dynamic_help_hash &&
                        dynamic_words(native.help_hash).find("Current: " + universal::page::dollar_amount(after)) != std::string::npos;
                }),
                       name + ": slider help did not update to the exact changed dollar amount");
            }
            click(*seen, click_value(before));
            if (original.empty()) { expect(until([&] { return in_file(before); }), name + " was not restored"); fs::remove(file); }
            else if (!ini::find(ini::lines(original), item)) {
                expect(until([&] { return in_file(before); }), name + " was not restored");
                auto restored = slurp(file);
                const auto added_lines = ini::lines(restored);
                const auto added = ini::find(added_lines, item);
                expect(added != nullptr, name + ": a missing setting was not written");
                restored.erase(added->start, added->end - added->start);
                if (!item.section.empty()) {
                    const auto old = ini::lines(start);
                    const auto had_section = std::any_of(old.begin(), old.end(), [&](const auto& line) {
                        return line.header && ini::lower(line.section) == ini::lower(item.section);
                    });
                    if (!had_section) for (const auto& line : added_lines) if (line.header && line.start < added->start &&
                        ini::lower(line.section) == ini::lower(item.section)) { restored.erase(line.start, line.end - line.start); break; }
                }
                expect(restored == start || (!start.empty() && start.back() != '\n' &&
                       restored == start + (start.find("\r\n") == std::string::npos ? "\n" : "\r\n")),
                       name + ": restoring a missing key changed unrelated config content");
            }
            else if (item.kind == ini::Kind::integer || item.kind == ini::Kind::number) {
                // 1 may come back as 1.00; the rest of the file must be untouched.
                const auto rest = [&](std::string text) {
                    const auto all = ini::lines(text);
                    if (const auto* line = ini::find(all, item)) text.erase(line->value_start, line->value_end - line->value_start);
                    return text;
                };
                const auto restored = until([&] { return in_file(before); });
                const auto after_rest = rest(slurp(file)), start_rest = rest(start);
                size_t difference = 0;
                while (difference < after_rest.size() && difference < start_rest.size() && after_rest[difference] == start_rest[difference]) ++difference;
                expect(restored && after_rest == start_rest, name + ": more than the number differs after changing it there and back (offset " +
                       std::to_string(difference) + ", file " + after_rest.substr(difference, 45) + ", start " + start_rest.substr(difference, 45) + ")");
            } else expect(until([&] { return slurp(file) == start; }), name + ": the file differs after changing it there and back");
        }
        if (id == "fluid_smoke_dynamics") {
            for (const auto& [key, negative] : std::vector<std::pair<std::string, double>>{
                     {"SmokeColorTemperature", -0.5}, {"WindX", -1}, {"WindY", -1}}) {
                const auto item = std::find_if(mod.switches.begin(), mod.switches.end(), [&](const auto& setting) { return setting.key == key; });
                expect(item != mod.switches.end(), mod.name + ": negative slider fixture is missing");
                const auto row = find(mod.name, item->label);
                expect(row.has_value(), mod.name + ": negative slider was not shown");
                expect(row->kind == VISE_SETTINGS_ROW_FLOAT, mod.name + ": negative range was replaced with a choice");
                const auto before = value(*row);
                const auto wanted = before == negative ? negative + item->step : negative;
                const auto matches = [&](double wanted) {
                    for (const auto& current : ini::rows(mod, slurp(file))) if (current.item == &*item)
                        return std::fabs(std::strtod(current.value.c_str(), nullptr) - wanted) < 1e-4;
                    return false;
                };
                click(*row, wanted);
                expect(until([&] { return matches(wanted); }), mod.name + ": negative slider was not saved");
                click(*row, before);
                expect(until([&] { return matches(before); }), mod.name + ": negative slider was not restored");
            }
        }
    }
    for (const auto& [id, entry] : installed) {
        const auto name = fs::relative(entry.second, root);
        if (originals.contains(id)) expect(slurp(staging / name) == originals.at(id), entry.first.name + ": the staged copy was changed");
    }
    expect(slurp(root / "vise.ini") == "[vise]\nauto_skip_intro=false\n" &&
           slurp(root / "plugins/vise.ini") == "[vise]\nsetting=true\n", "VISE's own configs were changed");
    select("Mystery Mod");
    const auto mystery = find("Mystery Mod", "Cool Thing");
    click(*mystery, 0);
    expect(until([&] { return slurp(root / "plugins/MysteryMod.ini") ==
        "[Main]\r\n; Label: Cool Thing\r\n; Description: Keep this comment\r\n; Default: false\r\nCoolThing = \"No\" ; keep me\r\nAmount = 1\r\n"; }),
        "the file's own style was not kept");
    spill(root / "plugins/MysteryMod.ini", "[Main]\r\n; Label: Cool Thing\r\n; Description: Keep this comment\r\n; Default: false\r\nCoolThing = \"Yes\" ; keep me\r\nAmount = 1\r\n");
    expect(until([&] { return value(*mystery) == 1; }), "an external config edit did not refresh the open native page while paused");
    spill(root / "plugins/MysteryMod.ini", "[Main]\r\n; Label: Cool Thing\r\n; Description: Keep this comment\r\n; Default: false\r\nCoolThing = \"No\" ; keep me\r\nAmount = 1\r\n");
    expect(until([&] { return value(*mystery) == 0; }), "the external config fixture was not restored");
    const auto mystery_path = root / "plugins/MysteryMod.ini";
    const auto mystery_temp = root / "plugins/MysteryMod.tmp";
    const auto mystery_stamp = fs::last_write_time(mystery_path);
    spill(mystery_temp, "[Main]\r\n; Label: Cool Thing\r\n; Description: Keep this comment\r\n; Default: false\r\nCoolThing = \"Yes\" ; keep me\r\nAmount = 1\r\n");
    fs::last_write_time(mystery_temp, mystery_stamp);
    expect(MoveFileExW(mystery_temp.c_str(), mystery_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0,
           "the external notification fixture could not replace the config");
    bool notified = false;
    for (int i = 0; i < 240 && !notified; ++i) { notified = value(*mystery) == 1; if (!notified) Sleep(5); }
    expect(notified, "a Windows notification did not refresh a paused INI with an unchanged timestamp promptly");
    spill(mystery_path, "[Main]\r\n; Label: Cool Thing\r\n; Description: Keep this comment\r\n; Default: false\r\nCoolThing = \"No\" ; keep me\r\nAmount = 1\r\n");
    expect(until([&] { return value(*mystery) == 0; }), "the external config fixture was not restored after notification");
    if (piped) {
        select("Demo");
        const auto rain = find("Demo", "Rain");
        expect(rain.has_value(), "the VISE Menu extension switch was not discovered");
        click(*rain, 1);
        expect(until([&] { return pipe.toggles == 1 && pipe.on; }), "the VISE Menu switch did not apply while the game was paused");
    }

    paused = false;
    keeps_open.join();
    { std::lock_guard<std::mutex> lock(game().settings_pages_mutex);
      game().settings_page_active_id = 0; game().settings_page_active_screen = nullptr; }
    Sleep(3100);
    run(3);
    for (int i = 0; i < 100 && mystery_loads < 2; ++i) { run(0.1); Sleep(10); }
    expect(mystery_loads >= 2, "the matching script did not trigger the full Luau reload");
    select("Universal Settings");
    expect(find("Universal Settings", "Discover VISE Menu switches").has_value(), "Universal Settings broke during full Luau reload");
    select("Mystery Mod");
    expect(find("Mystery Mod", "Cool Thing").has_value(), "the discovered mod broke during full Luau reload");
    expect(value(*find("Mystery Mod", "Cool Thing")) == 0, "the choice was undone when the game went on");
    spill(root / "plugins/MysteryMod.ini", "[Main]\r\nCoolThing = Yes\r\nAmount = 1\r\n; changed elsewhere\r\n");
    Sleep(3100);
    run(4);
    expect(value(*find("Mystery Mod", "Cool Thing")) == 1, "a change made outside the menu was not picked up");
    size_t pages = 0;
    for (const auto& page : game().settings_pages) pages += page.active;
    expect(pages == 1 && core.pause_entry_count() > 1, "an old page or entry was left behind");

    if (piped) {
        menu.clear();
        for (uint32_t id = 1; id <= 256; ++id) {
            opened = 0;
            if (!core.dispatch_pause_select_row(id) || !opened) continue;
            for (const auto& current : game().settings_pages) if (current.active && current.id == opened) menu[current.title] = id;
        }
        select("Demo");
        const auto rain = find("Demo", "Rain");
        expect(rain.has_value(), "the VISE Menu extension switch was not discovered");
        expect(!menu.contains("Gpsarrows") || !installed.count("gps_arrows"), "GPS Arrows is listed twice");
        expect(!menu.contains("Self"), "a trainer page was shown");
        expect(pipe.toggles == 1 && pipe.on, "the direct VISE Menu switch was sent twice after resuming");
        click(*rain, 0);
        for (int i = 0; i < 300 && pipe.toggles < 2; ++i) { run(0.05); Sleep(10); }
        expect(pipe.toggles == 2 && !pipe.on, "the switch did not reach VISE Menu after resuming");
    } else std::printf("  (VISE Menu's control pipe is in use by a running game: discovery not tested)\n");

    const auto entry_for = [&](const std::string& name) {
        for (uint32_t id = 1; id <= 256; ++id) {
            opened = 0;
            if (!core.dispatch_pause_select_row(id) || !opened) continue;
            for (const auto& page : game().settings_pages) if (page.active && page.id == opened && page.title == name) return id;
        }
        return 0u;
    };
    const auto close_page = [&] {
        { std::lock_guard<std::mutex> lock(game().settings_pages_mutex);
          game().settings_page_active_id = 0; game().settings_page_active_screen = nullptr; }
        Sleep(3100);
    };
    const auto adapter = root / "plugins/universal_settings/adapters/dynamic.ini";
    const auto manifest = [&](const std::string& label) {
        return "[mod]\nid=dynamic_custom\nname=Dynamic Custom\nfile={dir}/dynamic.ini\nmenu_event=fixture:dynamic_menu\n"
               "[switch]\nkey=Enabled\nlabel=" + label + "\ndefault=1\n";
    };
    spill(root / "plugins/dynamic.ini", "Enabled=true\n");
    spill(adapter, manifest("Enabled"));
    run(3);
    expect(entry_for("Dynamic Custom") != 0 && find("Dynamic Custom", "Enabled").has_value() &&
           find("Dynamic Custom", "Open Mod Menu").has_value(),
           "adding a player-managed adapter did not create its native entry");
    close_page();
    spill(adapter, manifest("Edited"));
    run(3);
    expect(entry_for("Dynamic Custom") != 0 && find("Dynamic Custom", "Edited").has_value() &&
           !find("Dynamic Custom", "Enabled"), "editing a player-managed adapter did not replace its native setting");
    close_page();
    fs::remove(adapter);
    run(3);
    expect(entry_for("Dynamic Custom") == 0, "removing a player-managed adapter did not remove its native entry");

    spill(root / "plugins/binding.ini", "[Controls]\nOther=keep ; untouched\n");
    spill(root / "plugins/universal_settings/adapters/binding.ini",
        "[mod]\nid=binding_fixture\nname=Binding Fixture\nfile={dir}/binding.ini\n"
        "[switch]\nsection=Controls\nkey=Hotkey\nlabel=Hotkey\ntype=list\noptions=keys\nbinding_block=blocked\ndefault=J\n");
    run(3);
    expect(entry_for("Binding Fixture") != 0, "a missing binding did not get a native entry");
    const auto binding = find("Binding Fixture", "Hotkey");
    expect(binding.has_value(), "a missing binding was not shown");
    const auto& binding_row = game().settings_page_rows[binding->slot];
    const auto binding_current = game().settings_page_int_values[binding->slot];
    expect(binding_current != binding_row.int_default &&
           words(binding_row.option_hashes[binding_current - binding_row.list_base]) == "Missing (restore default)" &&
           words(binding_row.option_hashes[binding_row.int_default - binding_row.list_base]) == "J",
           "a missing binding was indistinguishable from its default in the native choice");
    std::vector<unsigned char> binding_screen(0x1240);
    uint32_t binding_tab = 0;
    for (const auto& tab : game().settings_tabs) if (tab.active && tab.page_id == opened) { binding_tab = tab.tab_key; break; }
    std::memcpy(binding_screen.data() + 0x1234, &binding_tab, sizeof(binding_tab));
    { std::lock_guard<std::mutex> lock(game().settings_pages_mutex);
      game().settings_page_active_id = opened; game().settings_page_active_screen = binding_screen.data();
      game().settings_page_active_last_ms = now_ms(); }
    vise::core::game_ui_settings_restore_all(binding_screen.data());
    expect(until([&] { return slurp(root / "plugins/binding.ini").find("Hotkey = J") != std::string::npos; }),
           "native Restore All did not restore a missing binding");
    expect(slurp(root / "plugins/binding.ini").find("Other=keep ; untouched") != std::string::npos,
           "restoring a missing binding changed unrelated config");
    game().settings_page_active_screen = nullptr;

    select("Universal Settings");
    expect(!find("Universal Settings", "Controller Y step toggle"), "the removed Y control is still on Universal Settings");
    select("PandaMart");
    const auto panda_price = find("PandaMart", "Leonida Keys Trailer price ($1K)");
    expect(panda_price.has_value(), "PandaMart's price is missing");
    const auto panda_help = words(game().settings_page_rows[panda_price->slot].help_hash);
    expect(panda_help.find("~INPUT_FRONTEND_Y~") == std::string::npos &&
           panda_help.find("~n~~n~~INPUT_FRONTEND_LEFT~ -5 | ~INPUT_FRONTEND_RIGHT~ +5.") != std::string::npos &&
           panda_help.find("~n~~INPUT_FRONTEND_LT~") != std::string::npos &&
           panda_help.find("~INPUT_FRONTEND_RT~") != std::string::npos && panda_help.find('\n') == std::string::npos,
           "PandaMart did not show D-pad then trigger icons in native bottom help");
    click(*panda_price, 50);
    expect(until([&] { return slurp(root / "plugins/pandamart.ini").find("leonida_keys_trailer = 50000") != std::string::npos; }),
           "PandaMart did not preserve its normal $5,000 stock movement");
    expect(until([&] {
        const auto help = dynamic_words(game().settings_page_rows[panda_price->slot].help_hash);
        return help.find("Current: $50,000.") != std::string::npos && help.find("~INPUT_FRONTEND_LT~") != std::string::npos &&
            help.find('\n') == std::string::npos;
    }),
           "live native help did not preserve the controller line-break token");

    luau.stop();
    bridge.stop();
    expect(screen().empty(), "the page outlived the plugin");
    std::printf("e2e.spec: passed (%d checks)\n", checks);
    std::fflush(stdout);
    std::_Exit(0);
}
