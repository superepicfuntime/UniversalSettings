#include "../src/native/launcher.cpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace {

struct Mock {
    vise_tick_fn tick = nullptr;
    vise_event_fn set = nullptr;
    vise_event_fn scan = nullptr;
    std::map<uint32_t, std::pair<std::string, uint32_t>> entries;
    std::set<std::string> existing;
    std::vector<std::string> events;
    uint32_t next = 0;
};

void expect(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "native.spec: %s\n", message); std::abort(); }
}

extern "C" __declspec(dllexport) int VISE_CALL vise_core_reload_plugin(const char* target) {
    static int calls = 0;
    if (std::string(target) == "safe.asi") ++calls;
    if (std::string(target) == "count") return calls;
    return std::string(target) == "safe.asi";
}

extern "C" __declspec(dllexport) vise_status_t VISE_CALL vise_luau_dev_reload(char* output, size_t capacity, size_t* length) {
    static int calls = 0;
    ++calls;
    if (output && capacity > 16) std::memcpy(output, "{\"ok\":true}", 11);
    if (length) *length = 11;
    return VISE_OK;
}

vise_status_t VISE_CALL subscribe(void* ctx, vise_str_view_t name, vise_event_fn callback, void*, vise_handle_t* out) {
    if (std::string(name.data, name.len) == universal::menu_pipe::set_event)
        static_cast<Mock*>(ctx)->set = callback;
    if (std::string(name.data, name.len) == universal::menu_pipe::scan_event)
        static_cast<Mock*>(ctx)->scan = callback;
    *out = {1, 1};
    return VISE_OK;
}
vise_status_t VISE_CALL unsubscribe(void*, vise_handle_t) { return VISE_OK; }
vise_status_t VISE_CALL tick(void* ctx, vise_tick_fn callback, void*, vise_handle_t* out) {
    static_cast<Mock*>(ctx)->tick = callback; *out = {2, 1}; return VISE_OK;
}
vise_status_t VISE_CALL untick(void*, vise_handle_t) { return VISE_OK; }
vise_status_t VISE_CALL emit(void* ctx, vise_str_view_t event, vise_str_view_t, uint32_t) {
    static_cast<Mock*>(ctx)->events.emplace_back(event.data, event.len);
    return VISE_OK;
}
vise_status_t VISE_CALL pause(void* ctx, const vise_pause_entry_desc_v1* desc, vise_handle_t* out) {
    const std::string label(desc->label.data, desc->label.len);
    auto& mock = *static_cast<Mock*>(ctx);
    if (mock.existing.contains(label)) return VISE_ERR_ALREADY_REGISTERED;
    for (const auto& [id, entry] : mock.entries) if (entry.first == label) return VISE_ERR_ALREADY_REGISTERED;
    const auto id = ++mock.next;
    mock.entries[id] = {label, desc->flags};
    *out = {id, 1};
    return VISE_OK;
}
vise_status_t VISE_CALL unpause(void* ctx, vise_handle_t handle) { static_cast<Mock*>(ctx)->entries.erase(handle.id); return VISE_OK; }

}

void layouts() {
    using namespace universal::page;
    Mod mod; mod.id = "large"; mod.name = "Large"; mod.rows.resize(200);
    for (size_t i = 0; i < mod.rows.size(); ++i) mod.rows[i].category = "Section " + std::to_string(i / 20);
    const auto tabs = layout(mod);
    size_t rows = 0;
    for (const auto& tab : tabs) {
        size_t here = 0;
        for (const auto& part : tab) here += part.to - part.from;
        expect(!tab.empty() && tab.front().mod == &mod && here > 0 && here <= safe_tab_rows, "a tab is empty, contains another mod or is too long for the native game");
        for (const auto& part : tab) expect(part.to - part.from == 20, "a small section was split across tabs");
        rows += here;
    }
    expect(tabs.size() == 4 && rows == 200, "a large mod's rows were lost across its own tabs");
    Mod grouped; grouped.id = "grouped"; grouped.name = "Grouped"; grouped.rows.resize(104);
    for (size_t i = 0; i < grouped.rows.size(); ++i) grouped.rows[i].category = "Section " + std::to_string(i / 20);
    const auto more = layout(grouped);
    expect(more.size() == 5, "a medium mod did not get more navigable tabs");
    for (const auto& tab : more) {
        size_t count = 0;
        for (const auto& part : tab) count += part.to - part.from;
        expect(count <= preferred_tab_rows, "a medium mod exceeded the preferred tab size without a large section");
    }
    Mod oversized; oversized.id = "oversized"; oversized.name = "Oversized"; oversized.rows.resize(45);
    const auto whole = layout(oversized);
    expect(whole.size() == 1 && whole[0].front().to == 45, "a section that fits the safety cap was split unnecessarily");
    mod.rows.clear(); mod.rows.resize(safe_tab_rows * max_tabs + 1);
    expect(layout(mod).size() == max_tabs, "a mod exceeded VISE's tab limit");
    Mod named; named.id = "named"; named.name = "Named"; named.rows.resize(12);
    for (size_t i = 0; i < named.rows.size(); ++i) {
        named.rows[i].category = i < 4 ? "Simple" : i < 8 ? "Advanced" : "Simple";
        named.rows[i].category_id = std::to_string(i / 4);
    }
    const std::vector<Tab> named_tabs{{{&named, 0, 4}}, {{&named, 4, 8}}, {{&named, 8, 12}}};
    const auto names = tab_labels(named, named_tabs);
    expect(names == std::vector<std::string>({"Simple", "Advanced", "Simple 2"}), "tab names did not reflect categories or distinguish repeats");
    Mod continuation; continuation.id = "continuation"; continuation.name = "Continuation"; continuation.rows.resize(8);
    for (auto& row : continuation.rows) { row.category = "General"; row.category_id = "general"; }
    const std::vector<Tab> continued{{{&continuation, 0, 4}}, {{&continuation, 4, 8}}};
    expect(tab_labels(continuation, continued) == std::vector<std::string>({"General", "General Cont."}),
           "a continued section did not identify its continuation");
    Mod grouped_names; grouped_names.id = "names"; grouped_names.name = "Names"; grouped_names.rows.resize(3);
    grouped_names.rows[0].category = "Simple: General";
    grouped_names.rows[1].category = "Simple: Shape";
    grouped_names.rows[2].category = "Advanced: Rendering";
    const std::vector<Tab> named_groups{{{&grouped_names, 0, 1}}, {{&grouped_names, 1, 2}}, {{&grouped_names, 2, 3}}};
    expect(tab_labels(grouped_names, named_groups) == std::vector<std::string>({"General", "Shape", "Advanced"}),
           "Simple/Advanced prefixes were not simplified in tab names");
}

void modifiers() {
    expect(universal::controller::sdl_triggers(16384, -1).left > 0.49f &&
           universal::controller::sdl_triggers(16384, -1).right == 0 &&
           universal::controller::xinput_triggers(0, 255).right == 1,
           "SDL3 or XInput trigger normalization was wrong");
    universal::controller::Repeater light;
    expect(light.step(0.2f, 0, 1000, 1) == -1 && light.step(0.15f, 0, 1010, 1) == 0 &&
           light.step(0.15f, 0, 1260, 1) == -1 && light.step(0, 0, 1270, 1) == 0 &&
           light.step(0, 0.2f, 1280, 1) == 1,
           "light trigger presses or the release hysteresis were not detected");
    static uint32_t next = 0;
    static std::map<uint32_t, float> steps;
    static std::map<uint32_t, float> values;
    static uint32_t focused = 0;
    static int32_t open = 0;
    vise_gameui_api_v1 api{};
    api.size = sizeof(api);
    api.settings_page_create = [](void*, const char*, uint32_t* out) { *out = 1; return VISE_OK; };
    api.settings_page_destroy = [](void*, uint32_t) { return VISE_OK; };
    api.settings_page_tab_add = [](void*, uint32_t, const char*, uint32_t* out) { *out = 1; return VISE_OK; };
    api.settings_page_section_add = [](void*, uint32_t, const char*, uint32_t* out) { *out = 1; return VISE_OK; };
    api.settings_page_row_add = [](void*, uint32_t, const vise_gameui_settings_row_desc_v1* desc, uint32_t* out) {
        *out = ++next; steps[*out] = desc->float_step; values[*out] = desc->float_value; return VISE_OK;
    };
    api.settings_page_row_set_range = [](void*, uint32_t row, int32_t, int32_t, int32_t, float, float, float step) {
        steps[row] = step; return VISE_OK;
    };
    api.settings_page_is_open = [](void*, uint32_t, int32_t* out) { *out = open; return VISE_OK; };
    api.settings_page_get_focused_row = [](void*, uint32_t, uint32_t* row) { *row = focused; return VISE_OK; };
    api.settings_page_row_set_float = [](void*, uint32_t row, float value) { values[row] = value; return VISE_OK; };
    universal::page::Page modifier_page;
    modifier_page.connect(api);
    universal::json::Value body;
    expect(universal::json::Reader("{\"id\":\"modifier\",\"name\":\"Modifier\",\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"amount\",\"label\":\"Amount\",\"type\":\"number\",\"value\":0,\"default\":0,\"min\":0,\"max\":1,\"step\":0.05,\"fine_step\":0.01},"
        "{\"id\":\"sink\",\"label\":\"Sink\",\"type\":\"number\",\"value\":0.2,\"default\":0,\"min\":0,\"max\":0.9,\"step\":0.05,\"fine_step\":0.01,\"coarse_step\":0.1}]}").read(body) &&
        modifier_page.receive(body), "modifier fixture did not register");
    std::string note;
    expect(modifier_page.sync(note) == VISE_OK && next == 4 && steps[1] == 0.05f && steps[2] == 0.01f, "modifier fixture rows were not built");
    expect(!modifier_page.controller_open(), "controller polling treated the page-open grace period as an open page");
    open = 1;
    expect(modifier_page.controller_open(), "controller polling did not detect a strictly open settings page");
    open = 0;
    modifier_page.modifier(true, 1);
    expect(steps[1] == 0.01f, "Shift did not apply the fine step to the focused coarse row");
    modifier_page.modifier(false);
    expect(steps[1] == 0.05f, "releasing Shift did not restore the coarse step");
    modifier_page.modifier(true, 2);
    expect(steps[2] == 0.01f, "the fine sibling was changed by Shift");
    on_key(nullptr, VK_SHIFT, 1, 0);
    expect(state.shift.load(), "the VISE keyboard hook did not detect Shift");
    on_key(nullptr, VK_SHIFT, 0, 0);
    expect(!state.shift.load(), "the VISE keyboard hook did not clear Shift");
    set_controller_fine(true);
    expect(state.controller_fine.load(), "the controller opt-in did not enable polling");
    set_controller_fine(false);
    expect(!state.controller_fine.load(), "the controller opt-in did not disable polling");
    focused = 1;
    const auto first = modifier_page.controller(0, 1, 1000);
    expect(first.has_value() && first->setting == "amount" && first->value == "0.5" &&
           values[1] == 0.5f && values[2] == 0.5f, "R2 did not apply one coarse step to both slider rows");
    expect(!modifier_page.controller(0, 1, 1100).has_value(), "holding R2 repeated too soon");
    const auto repeat = modifier_page.controller(0, 1, 1400);
    expect(repeat.has_value() && repeat->value == "1", "holding R2 did not repeat at the intended interval");
    expect(!modifier_page.controller(1, 1, 1500).has_value(), "pressing both triggers did not cancel adjustment");
    expect(!modifier_page.controller(0, 0, 1600).has_value(), "releasing triggers changed the value");
    const auto left = modifier_page.controller(1, 0, 1700);
    expect(left.has_value() && left->value == "0.5", "L2 did not decrease by the coarse step");
    focused = 2;
    expect(!modifier_page.controller(1, 0, 1800).has_value(), "holding a trigger across a focus change adjusted another row");
    focused = 3;
    expect(!modifier_page.controller(0, 0, 1900).has_value(), "releasing the trigger changed a slider");
    const auto sink_first = modifier_page.controller(1, 0, 2000);
    expect(sink_first.has_value() && sink_first->value == "0.1", "the first coarse decrease did not reach 0.1");
    expect(!modifier_page.controller(0, 0, 2100).has_value(), "releasing the trigger changed the sink slider");
    const auto sink_zero = modifier_page.controller(1, 0, 2200);
    expect(sink_zero.has_value() && sink_zero->value == "0" && values[3] == 0 && values[4] == 0,
           "coarse decreases left floating-point residue at the slider minimum");
}

int main() {
    layouts();
    modifiers();
    namespace ini = universal::ini;
    universal::config::Values own_values;
    expect(universal::config::parse("[settings]\ndiscover_vise_menu=false\ncontroller_coarse=false\n", own_values) &&
           !own_values.discovery && !own_values.controller, "Universal Settings' own config values were not read");
    own_values = {};
    expect(universal::config::parse("[settings]\ncontroller_fine=false\ncontroller_coarse=true\n", own_values) && own_values.controller,
           "the canonical controller config key did not take precedence over its legacy alias");
    const auto config_folder = std::filesystem::current_path() / "build/native/own-config-test";
    std::filesystem::create_directories(config_folder);
    const auto canonical = config_folder / "universal_settings.ini";
    const auto legacy = config_folder / "universal_settings_config.ini";
    { std::ofstream file(canonical); file << "[mod]\nid=custom\nname=Custom\n"; }
    { std::ofstream file(legacy); file << "[settings]\ndiscover_vise_menu=false\ncontroller_coarse=false\n"; }
    own_values = {};
    expect(universal::config::load(canonical, own_values, legacy) && !own_values.discovery && !own_values.controller,
           "legacy own settings were not carried into the standard config file");
    std::string merged;
    expect(ini::read(canonical, merged) && merged.find("[mod]") != std::string::npos &&
           merged.find("discover_vise_menu = false") != std::string::npos &&
           merged.find("controller_coarse = false") != std::string::npos,
           "merging own settings damaged custom adapters or lost legacy values");
    std::filesystem::remove(canonical);
    std::filesystem::remove(legacy);
    std::filesystem::remove(config_folder);
    expect(ini::valid_reload_plugin("safe.asi") && !ini::valid_reload_plugin("vise-luau.asi") &&
           !ini::valid_reload_plugin("universal_settings_bridge.asi") && !ini::valid_reload_plugin("../other.asi") &&
           !ini::valid_reload_plugin("") && reload_native("safe.asi") && !reload_native("bad.asi"),
           "native reload was not limited to an explicit safe filename");
    expect(ini::valid_reload_event("sample:reload") && !ini::valid_reload_event("universal_settings:reload") &&
           !ini::valid_reload_event("bad event"), "invalid reload events were accepted");
    const auto reload_manifest = ini::parse_manifest("[mod]\nid=sample\nrequires={dir}/safe.asi\nreload_plugin=1\nreload_event=sample:reload\n[switch]\nkey=x\n")[0];
    expect(reload_manifest.reload_plugin == "safe.asi" && reload_manifest.reload_event == "sample:reload",
           "the explicit reload target or event was not parsed");
    const auto scripts_manifest = ini::parse_manifest("[mod]\nid=script\nreload_scripts=1\n[switch]\nkey=x\n")[0];
    expect(scripts_manifest.reload_scripts && reload_scripts(), "full Luau reload opt-in was not parsed or called");
    std::set<std::string> ids;
    std::map<std::string, ini::Mod> builtins;
    for (const char* text : ini::embedded) {
        const auto mods = ini::parse_manifest(text);
        expect(mods.size() == 1 && !mods[0].switches.empty() && ids.insert(mods[0].id).second, "an adapter is empty or not unique");
        builtins.emplace(mods[0].id, mods[0]);
        expect(!ini::is_vise(mods[0]), "VISE itself must use its own menu");
        if (mods[0].id == "gps_arrows" || mods[0].id == "fluid_smoke_dynamics")
            expect(mods[0].live == "watch" && !mods[0].restart, "a known live file watcher was marked restart-only");
        std::set<std::string> keys;
        for (const auto& item : mods[0].switches)
            expect(!item.invalid && !item.key.empty() && !item.label.empty() && keys.insert(item.id).second && item.on.empty() == item.off.empty(),
                   "an adapter switch is incomplete or repeated");
        for (const auto& item : mods[0].switches)
            expect(ini::shown(item, item.preset).has_value(), ("an adapter default is not one of its own values: " + mods[0].id + "." + item.key).c_str());
    }
    const auto setting = [&](const std::string& id, const std::string& key) -> const ini::Switch& {
        for (const auto& item : builtins.at(id).switches) if (item.key == key) return item;
        expect(false, "an adapter setting is missing");
        static const ini::Switch empty;
        return empty;
    };
    expect(setting("native_quit", "skip_confirmation").preset == "1" &&
           setting("native_quit", "save_before_quit").preset == "0" &&
           setting("native_quit", "language").restart == false, "Native Quit defaults or live language override are wrong");
    expect(setting("fair_races", "cheat_power").kind == ini::Kind::list &&
           ini::shown(setting("fair_races", "cheat_power"), "log") == "Log only" &&
           setting("fair_races", "velocity").options.size() == 2, "Fair Races' documented native states were lost");
    expect(setting("gps_arrows", "Source").options.size() == 2 && builtins.at("gps_arrows").create,
           "GPS Arrows' documented source or first-run config was lost");
    expect(setting("sprint_indoors", "PromptStyle").preset == "minimal" &&
           ini::shown(setting("sprint_indoors", "TravelFade"), "overlay") == "Mod fade",
           "Sprint Indoors' documented prompt or fade choices were lost");
    expect(setting("gta6_custom_radio", "controls_preset").options.size() == 5 &&
           ini::shown(setting("gta6_custom_radio", "mode"), "radio_off") == "When the game radio is off" &&
           ini::shown(setting("gta6_custom_radio", "youtube_preload"), "songs") == "Number of songs" &&
           setting("gta6_custom_radio", "show_custom").restart == false,
           "Custom Radio's documented controls, preload or live setting were lost");
    expect(builtins.at("gta6_custom_radio").pause_entries == std::vector<std::string>({"Custom Radio Settings"}),
           "Custom Radio's root pause entry alias was lost");
    expect(builtins.at("gta6_custom_radio").owns_pause_entry, "Custom Radio's direct native pause ownership was lost");
    expect(setting("vice_garage", "cars go to").preset == "lots first" &&
           ini::shown(setting("vice_garage", "cars"), "nose in") == "Nose in" &&
           setting("vice_garage_boats", "registering").suffix == "%" &&
           ini::shown(setting("vice_garage_boats", "registering"), "100%") == "100",
           "ViceGarage's documented parking or boat fee values were lost");
    expect(setting("panda_mart", "drawn_home_whole_floors").kind == ini::Kind::toggle &&
           setting("panda_mart", "pandamed_platinum").preset == "500000" &&
           setting("that_rv_life", "door_side").preset == "right" &&
           setting("that_rv_life", "ball_walk_dribble").preset == "1",
           "PandaMart or That RV Life defaults were lost");
    expect(builtins.at("adrenaline_plus").restart && setting("adrenaline_plus", "MaxShots").min == 3 &&
           setting("adrenaline_plus", "MaxShots").max == 99 && setting("adrenaline_plus", "MaxShots").preset == "20" &&
           builtins.at("trunk_plus").restart && setting("trunk_plus", "AmmoPacks").min == 3 &&
           setting("trunk_plus", "Vests").max == 99 && setting("trunk_plus", "ExplosivesPacks").preset == "10" &&
           builtins.at("zombix_plus").restart && setting("zombix_plus", "MaxBottles").min == 5 &&
           setting("zombix_plus", "MaxBottles").max == 99 && setting("zombix_plus", "FullHeal").preset == "1" &&
           ini::shown(setting("zombix_plus", "FullHeal"), "0") == "false",
           "documented capacity and healing settings were lost");
    expect(builtins.at("make_way").restart && builtins.at("make_way").create &&
           setting("make_way", "Enabled").preset == "1" && setting("make_way", "TrafficPriority").preset == "1" &&
           setting("make_way", "Diagnostics").preset == "0" &&
           ini::shown(setting("make_way", "TrafficPriority"), "0") == "false",
           "MakeWay's documented defaults or restart behavior were lost");
    expect(builtins.at("x3_gps").live == "watch" && !builtins.at("x3_gps").restart &&
           builtins.at("x3_gps").create && setting("x3_gps", "stops").preset == "1" &&
           ini::shown(setting("x3_gps", "stops"), "0") == "Off" &&
           setting("x3_gps", "arrows").preset == "1" && setting("x3_gps", "voice").preset == "1" &&
           setting("x3_gps", "minimap_zoom").min == 30 && setting("x3_gps", "arrows_distance").max == 600 &&
           setting("x3_gps", "find_kind").options.size() == 19,
           "x3GPS's documented defaults, ranges or live watcher were lost");
    const auto x3_config = "[x3gps]\nshortest_distance=0\narrows=0\nturn_signs=0\nturn_signals=1\nstops=0\nvoice=0\n";
    const auto x3_rows = ini::rows(builtins.at("x3_gps"), x3_config);
    const auto x3_registration = ini::registration(builtins.at("x3_gps"), x3_rows, 1, 1);
    expect(x3_registration.find("\"id\":\"x3gps.stops\",\"label\":\"Map clicks add stops\",\"type\":\"enum\",\"default\":\"Every click\",\"value\":\"Off\"") != std::string::npos &&
           x3_registration.find("\"id\":\"x3gps.voice\",\"label\":\"Spoken directions\",\"type\":\"enum\",\"default\":\"Calm\",\"value\":\"Off\"") != std::string::npos,
           "x3GPS's deployed values were replaced with its documented defaults");
    expect(builtins.at("faster_startup").intended_version == "1.2.5" &&
           setting("faster_startup", "step_aside").if_present && setting("faster_startup", "skip_intro_film").if_present &&
           setting("faster_startup", "skip_controller_message").if_present && setting("faster_startup", "first_stick_counts").if_present,
           "new Faster Startup settings were not preserved without affecting older configs");
    expect(builtins.at("subtitles_plus").intended_version == "1.2.0" &&
           ini::shown(setting("subtitles_plus", "language"), "fr") == "French" &&
           setting("subtitles_plus", "tv_distance").min == 1 && setting("subtitles_plus", "tv_cutoff").max == 200 &&
           setting("subtitles_plus", "delay_ms").min == -5000 && setting("subtitles_plus", "delay_ms").step == 100 &&
           setting("subtitles_plus", "size").if_present && setting("subtitles_plus", "check_for_updates").if_present,
           "Subtitles Plus 1.2 settings, ranges or version were lost");
    const auto conditional = ini::parse_manifest("[mod]\nid=conditional\n[switch]\nkey=New\nlabel=New\nif_present=1\n")[0];
    expect(ini::rows(conditional, "").empty() && ini::rows(conditional, "New=no").size() == 1 &&
           !ini::write(std::filesystem::temp_directory_path() / ("universal-settings-conditional-" + std::to_string(GetCurrentProcessId())), conditional.switches[0], "true", true),
           "an unavailable setting was shown or wrote a missing key");
    const auto& temperature = setting("fluid_smoke_dynamics", "SmokeColorTemperature");
    expect(temperature.min == -1 && temperature.max == 1 && ini::shown(temperature, "-0.5") == "-0.5" &&
           ini::written(temperature, "0", "-0.5") == "-0.50" && !ini::shown(temperature, "-1.1"),
           "a negative float range or config value was lost");
    expect(universal::page::slider_float(-0.00004f) == -0.00004 &&
           universal::page::slider_float(-0.5f) == -0.5, "small negative slider values were rounded to zero");
    const double residue = 2.7755575615628914e-17;
    expect(residue > 0 && universal::page::slider_number(residue) == 0, "floating-point residue at zero was not normalized");
    expect(universal::page::currency_label(1000000) == "$1M" &&
           universal::page::currency_label(500000) == "$500K" &&
           universal::page::currency_label(3250000) == "$3.25M" &&
           universal::page::currency_label(1234567) == "$1,234,567" &&
           universal::page::currency_value("$3.25M") == 3250000 &&
           universal::page::currency_value("$1,234,567") == 1234567,
           "currency shorthand lost readability or exact values");
    const auto choices = universal::page::currency_options(0, 1000000000, 50000, 3250000, 3000000);
    expect(choices.size() <= 128 && std::find(choices.begin(), choices.end(), 3250000) != choices.end() &&
           std::find(choices.begin(), choices.end(), 3000000) != choices.end() &&
           std::find(choices.begin(), choices.end(), 3300000) != choices.end(),
           "currency choices lost the current/default value or nearby steps");
    const auto unaligned = universal::page::currency_options(0, 1000000000, 50000, 180000, 180000);
    expect(std::find(unaligned.begin(), unaligned.end(), 230000) != unaligned.end(),
           "a currency step from an unaligned current value was lost");
    expect(setting("panda_mart", "starfish_island_mansion").format == "dollars" &&
           setting("panda_mart", "starfish_island_mansion").kind == ini::Kind::integer &&
           setting("panda_mart", "starfish_island_mansion").display_factor == 1000 &&
           setting("panda_mart", "drawn_home_whole_floors").format.empty(),
           "PandaMart prices did not return to native sliders");
    auto above = setting("panda_mart", "starfish_island_mansion");
    above.dollar_cap = 0;
    expect(ini::effective_cap(above, 2000000, 0) == 3250000,
           "a documented price above the configured ceiling was not preserved");
    const auto& panda_price = setting("panda_mart", "unsold_vehicle");
    expect(panda_price.dollar_cap == 1000000000 &&
           ini::effective_cap(panda_price, 2000000, 0) == 1000000000 &&
           ini::shown(panda_price, "1000000000", 2000000) == "1000000000" &&
           ini::written(panda_price, "5400", "1000000000", 2000000) == "1000000000" &&
           !ini::shown(panda_price, "1000000001", 2000000) &&
           ini::effective_cap(panda_price, 2000000, 1100000000) == 1100000000 &&
           setting("panda_mart", "drawn_home_square_metre").dollar_cap == 0 &&
           setting("vice_garage", "price home 2").dollar_cap == 0 &&
           ini::effective_cap(setting("vice_garage", "price home 2"), 2000000, 0) == 2000000,
           "PandaMart's documented billion-dollar price range was not isolated from other mods");
    const auto invalid_cap = ini::parse_manifest("[mod]\nid=bad_cap\nformat=dollars\ndollar_cap=-1\n"
        "[switch]\nkey=price\ntype=integer\nmin=0\nmax=10\ndefault=1\n")[0];
    expect(invalid_cap.switches[0].invalid, "an invalid documented dollar ceiling was accepted");
    expect(setting("vice_garage", "price home 2").format == "dollars" &&
           setting("vice_garage_boats", "price home 2").format == "dollars" &&
           setting("vice_garage_boats", "registering").format.empty(),
           "ViceGarage prices did not return to native sliders");
    expect(ini::default_step(ini::Kind::integer, 0, 100, 50) == 1 &&
           ini::default_step(ini::Kind::integer, 0, 1000000000, 3250000) == 200000 &&
           ini::default_step(ini::Kind::number, 0, 1, 0.5) == 0.01,
           "automatic slider steps did not follow the range and default");
    const auto fine = ini::parse_manifest("[mod]\nid=fine\n[switch]\nkey=amount\nlabel=Amount\ntype=number\nmin=0\nmax=1\nstep=0.05\nfine_step=0.001\ndefault=0\n")[0];
    expect(fine.switches[0].fine_step == 0.001 && fine.switches[0].decimals == 3 &&
           ini::written(fine.switches[0], "0.00", "0.001") == "0.001" &&
           ini::registration(fine, ini::rows(fine, "amount=0"), 1, 1).find("\"fine_step\":0.001") != std::string::npos,
           "fine slider precision or metadata was lost");
    expect(ini::parse_manifest("[mod]\nid=bad\n[switch]\nkey=x\ntype=integer\nmin=0\nmax=10\nstep=5\nfine_step=0.5\n")[0].switches[0].invalid &&
           ini::parse_manifest("[mod]\nid=bad\n[switch]\nkey=x\ntype=number\nmin=0\nmax=1\nstep=0.05\nfine_step=0.05\n")[0].switches[0].invalid,
           "invalid fine slider steps were accepted");
    expect(setting("gps_arrows", "Sink").fine_step == 0.01 && setting("fluid_smoke_dynamics", "Gravity").fine_step == 0.01 &&
           setting("gta6_custom_radio", "world_share").fine_step == 1 && setting("fair_races", "cap_margin").fine_step == 0.001,
           "built-in fine slider controls were lost");
    expect(setting("gps_arrows", "MarkerOpacity").coarse_step == 0.25 &&
           setting("gta6_custom_radio", "world_share").coarse_step == 10 &&
           setting("native_first_person", "fov_on_foot").coarse_step == 5 &&
           ini::default_coarse_step(ini::Kind::number, 0, 1, 0.05) == 0.5 &&
           ini::default_coarse_step(ini::Kind::integer, 0, 5, 1) == 5,
           "manual or automatic coarse slider steps were lost");
    const auto course_alias = ini::parse_manifest("[mod]\nid=course\n[switch]\nkey=x\ntype=number\nmin=0\nmax=1\nstep=0.05\ncourse_step=0.2\n")[0];
    expect(course_alias.switches[0].coarse_step == 0.2 &&
           ini::registration(course_alias, ini::rows(course_alias, "x=0"), 1, 1).find("\"coarse_step\":0.2") != std::string::npos,
           "the course_step adapter alias was not normalized");
    const auto dynamic = ini::parse_manifest("[mod]\nid=dynamic\n[switch]\nkey=floor\ntype=integer\nmin=0\nmax=10\ndefault=2\n"
        "[switch]\nkey=amount\ntype=integer\nmin=0\nmax=10\nmin_from=floor\ndefault=0\n"
        "[switch]\nkey=enabled\ndefault=0\n[switch]\nkey=conditional\ntype=integer\nmin=0\nmax=10\nmin_if=enabled|4\ndefault=0\n")[0];
    const auto dynamic_rows = ini::rows(dynamic, "floor=3\namount=4\nconditional=0\n");
    expect(dynamic_rows.size() == 4 && dynamic_rows[1].min == 3 && dynamic_rows[1].value == "4" &&
           ini::effective_min(dynamic.switches[1], {}) == 2,
           "a numeric minimum did not follow its source or documented default");
    expect(ini::rows(dynamic, "floor=3\namount=2\n").size() == 3 &&
           ini::rows(dynamic, "floor=3\namount=4\n").size() == 4,
           "an amount outside its dynamic minimum was shown");
    expect(ini::effective_min(dynamic.switches[3], ini::lines("enabled=1")) == 4 &&
           ini::effective_min(dynamic.switches[3], ini::lines("enabled=0")) == 0,
           "a conditional minimum did not follow its switch");
    const auto dynamic_registration = ini::registration(dynamic, dynamic_rows, 1, 1);
    expect(dynamic_registration.find("\"min\":3") != std::string::npos && dynamic_registration.find("\"default\":3") != std::string::npos,
           "a dynamic minimum or clamped default was not published");
    expect(ini::versions_match("4.1.7", "4.1.7.0") && ini::versions_match("1.0", "1.0.0") &&
           !ini::versions_match("4.1.7", "4.1.14.0") && ini::versions_match("", "4.1.14"),
           "adapter version matching did not normalize trailing zeros or detect mismatches");
    expect(builtins.at("fair_races").intended_version == "0.4.1" &&
           builtins.at("fluid_smoke_dynamics").intended_version == "4.1.7",
           "known adapter versions were lost");
    wchar_t system[32768]{};
    expect(GetSystemDirectoryW(system, 32768) != 0 && !ini::installed_version(system, "kernel32.dll").empty(),
           "a plugin's Windows file-version resource could not be read");
    universal::json::Value negative_json;
    expect(universal::json::Reader("{\"value\":-0.5,\"min\":-1}").read(negative_json) &&
           negative_json.num("value") == -0.5 && negative_json.num("min") == -1,
           "negative slider values did not survive the event JSON parser");

    const auto folder = std::filesystem::temp_directory_path() / ("universal-settings-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(folder / "mods");
    const auto file = folder / "mods" / "demo.ini";
    const auto put = [](const std::filesystem::path& path, const std::string& body) { std::ofstream(path, std::ios::binary) << body; };
    const auto get = [&] { std::string body; ini::read(file, body); return body; };
    const auto item = [](const char* section, const char* key, const char* on = "", const char* off = "") {
        ini::Switch s; s.section = section; s.key = s.id = key; s.on = on; s.off = off; return s; };
    std::filesystem::create_directories(folder / "plugins" / "mod_settings");
    put(folder / "plugins" / "mod_settings" / "one.json", "{\"version\":1,\"id\":\"one\"}");
    put(folder / "plugins" / "mod_settings" / "two.json", "{\"version\":1,\"id\":\"two\"}");
    put(folder / "plugins" / "mod_settings" / "bad.json", "{\"version\":2,\"id\":\"bad\"}");
    runner_root = folder;
    expect(mod_settings_files() == "[\"one\",\"two\"]", "Mod Settings file ownership was not detected");
    runner_root.clear();

    put(file, "\xEF\xBB\xBF[A]\r\nEnabled=1  ; note = 0\r\nLoud = TRUE\r\n[B]\r\nenabled=0\r\nmode=log\r\ncount=5\r\n");
    WIN32_FILE_ATTRIBUTE_DATA before{};
    expect(GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &before) != 0, "the config timestamp could not be read");
    Sleep(20);
    expect(ini::write(file, item("B", "Enabled"), "true") && ini::write(file, item("A", "loud"), "false") &&
           ini::write(file, item("B", "mode", "log", "off"), "false"), "a switch was not written");
    WIN32_FILE_ATTRIBUTE_DATA after{};
    expect(GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &after) != 0 &&
           (before.ftLastWriteTime.dwHighDateTime != after.ftLastWriteTime.dwHighDateTime ||
            before.ftLastWriteTime.dwLowDateTime != after.ftLastWriteTime.dwLowDateTime),
           "an INI polling watcher could not see the atomic replacement");
    expect(get() == "\xEF\xBB\xBF[A]\r\nEnabled=1  ; note = 0\r\nLoud = FALSE\r\n[B]\r\nenabled=1\r\nmode=off\r\ncount=5\r\n",
           "wrong section, style or comment after a write");
    expect(!ini::write(file, item("B", "count"), "false") && get().find("count=5") != std::string::npos, "a number was overwritten as a switch");
    expect(ini::write(file, item("A", "Extra"), "true") && get().find("Loud = FALSE\r\nExtra = ") < get().find("[B]"),
           "a missing key was added to the wrong section");
    expect(!ini::write(folder / "none.ini", item("", "x"), "true"), "a missing file was created without permission");
    expect(ini::write(folder / "none.toml", item("", "x"), "false", true), "a file with built-in defaults was not created");
    std::string created;
    expect(ini::read(folder / "none.toml", created) && created == "x = false\n", "a new TOML file needs true/false");
    // Mod managers deploy read-only hard links to their own copy, which must never change.
    put(folder / "staged.ini", "x=1\n");
    std::filesystem::create_hard_link(folder / "staged.ini", folder / "linked.ini");
    SetFileAttributesW((folder / "linked.ini").c_str(), FILE_ATTRIBUTE_READONLY);
    expect(ini::write(folder / "linked.ini", item("", "x"), "false"), "a read-only deployed file was not written");
    std::string staged, linked;
    expect(ini::read(folder / "staged.ini", staged) && staged == "x=1\n" && ini::read(folder / "linked.ini", linked) && linked == "x=0\n" &&
           (GetFileAttributesW((folder / "staged.ini").c_str()) & FILE_ATTRIBUTE_READONLY), "the mod manager's own copy was changed");
    SetFileAttributesW((folder / "staged.ini").c_str(), FILE_ATTRIBUTE_NORMAL);
    put(folder / "wide.ini", std::string("\xFF\xFEx\0=\0", 6));
    expect(!ini::write(folder / "wide.ini", item("", "x"), "true"), "a UTF-16 file was edited as bytes");

    auto typed = ini::parse_manifest("[mod]\nid=t\n[switch]\nkey=margin\ntype=number\nmin=0.9\nmax=1.2\nstep=0.01\ndefault=1.00\n"
        "[switch]\nkey=cap\ntype=list\noption=off|Off\noption=own|Own speed\ndefault=own\n[switch]\nkey=fov\ntype=integer\nmin=70\nmax=120\nstep=1\ndefault=90\n")[0];
    put(folder / "typed.ini", "margin=1.00 ; x\ncap=OFF\nfov = default\n");
    std::string typed_text;
    expect(ini::write(folder / "typed.ini", typed.switches[0], "1.05") && ini::write(folder / "typed.ini", typed.switches[1], "Own speed"), "a number or choice was not written");
    expect(!ini::write(folder / "typed.ini", typed.switches[0], "3") && !ini::write(folder / "typed.ini", typed.switches[2], "80"),
           "a number outside its range was written, or a word was replaced by a number");
    expect(ini::read(folder / "typed.ini", typed_text) && typed_text == "margin=1.05 ; x\ncap=own\nfov = default\n", "numbers or choices were written in the wrong notation");
    expect(ini::rows(typed, typed_text).size() == 2, "a value the menu cannot show was shown");
    auto invalid = ini::parse_manifest("[mod]\nid=invalid\n[switch]\nkey=x\ntype=list\noption_range=1|2|0\n")[0];
    expect(invalid.switches[0].invalid && ini::rows(invalid, "x=1\n").empty(), "an invalid choice range was published");
    const auto& fee = setting("vice_garage_boats", "registering");
    put(folder / "boats.ini", "registering = 100% ; keep\n");
    expect(ini::write(folder / "boats.ini", fee, "105"), "the boat fee suffix prevented a change");
    std::string boats;
    expect(ini::read(folder / "boats.ini", boats) && boats == "registering = 105% ; keep\n" &&
           !ini::write(folder / "boats.ini", fee, "401"), "the boat fee suffix or range was not preserved");
    const auto& garage = builtins.at("vice_garage");
    const auto garage_custom = ini::rows(garage, "get for free = 2, 5\ncars = nose out\n");
    expect(std::none_of(garage_custom.begin(), garage_custom.end(), [](const auto& row) { return row.item->key == "get for free"; }),
           "a custom garage list would have been overwritten by a None/All choice");
    const auto& rv = builtins.at("that_rv_life");
    put(folder / "rv_config.txt", "# keep\n door_side = left\n");
    const auto rv_rows = ini::rows(rv, "# keep\n door_side = left\n");
    expect(std::any_of(rv_rows.begin(), rv_rows.end(), [](const auto& row) {
        return row.item->key == "door_side" && row.value == "Left";
    }), "the plain-text RV config was not read");
    expect(ini::write(folder / "rv_config.txt", setting("that_rv_life", "ball_sound"), "false"), "a missing RV key was not appended safely");
    std::string rv_text;
    expect(ini::read(folder / "rv_config.txt", rv_text) && rv_text.find("# keep\n door_side = left\n") == 0 &&
           rv_text.find("ball_sound = 0") != std::string::npos, "the RV config's existing content changed");

    const auto& fov = setting("native_first_person", "fov_on_foot");
    const auto& third = setting("native_first_person", "fov_third_person");
    const auto& vehicle = setting("native_first_person", "fov_third_person_vehicle");
    expect(fov.max == 120 && fov.max_when == 150 && !fov.max_if.empty(), "Native First Person's conditional FOV range was lost");
    expect(third.options.size() == 52 && vehicle.options.size() == 52 &&
           ini::shown(third, "default") == "Game default" && ini::shown(third, "120") == "120" &&
           ini::shown(vehicle, "default") == "Inherit on-foot setting" && !ini::shown(third, "121"),
           "third-person FOV choices or sentinel values were not preserved");
    put(folder / "fov.ini", "unlock_fov_cap=false\nfov_on_foot=120\n");
    expect(!ini::write(folder / "fov.ini", fov, "130"), "FOV exceeded the cap while the bypass was off");
    put(folder / "fov.ini", "unlock_fov_cap=true\nfov_on_foot=120\n");
    expect(ini::write(folder / "fov.ini", fov, "150"), "the enabled FOV bypass did not allow 150");
    std::string fov_text;
    expect(ini::read(folder / "fov.ini", fov_text) && fov_text == "unlock_fov_cap=true\nfov_on_foot=150\n",
           "the FOV bypass changed another key");
    put(folder / "fov.ini", "fov_third_person = default ; preserve\n");
    expect(ini::write(folder / "fov.ini", third, "95") && ini::write(folder / "fov.ini", third, "Game default") &&
           ini::read(folder / "fov.ini", fov_text) && fov_text == "fov_third_person = default ; preserve\n",
           "the third-person sentinel or comment was lost");

    const auto& ammo = builtins.at("vi_ammo_capacity");
    const auto& ammo_cap = setting("vi_ammo_capacity", "max_cap");
    const auto& pistol = setting("vi_ammo_capacity", "pistol");
    const auto ammo_rows = ini::rows(ammo, "[general]\nmax_cap=200\n[ammo]\npistol=150\nrifle=300\n");
    const auto ammo_row = [&](const std::string& key) -> const ini::Row* {
        for (const auto& row : ammo_rows) if (row.item->key == key) return &row;
        return nullptr;
    };
    expect(ammo_cap.max == 65535 && pistol.max_from == "general.max_cap" &&
           ammo_row("pistol") && ammo_row("pistol")->max == 200 && ammo_row("max_cap") &&
           ammo_row("max_cap")->max == 65535 && !ammo_row("rifle"),
           "ammo limits did not follow the configured ceiling");
    const auto ammo_registration = ini::registration(ammo, ammo_rows, 1, 1);
    expect(ammo_registration.find("\"max\":200") != std::string::npos &&
           ammo_registration.find("\"default\":200") != std::string::npos &&
           ammo_registration.find("\"id\":\"ammo.rifle\"") == std::string::npos,
           "an ammo limit outside the configured ceiling was published");
    expect(ini::effective_max(pistol, {}) == 9999, "a missing ammo ceiling did not use its documented default");
    put(folder / "ammo.ini", "[general]\nmax_cap=200\n[ammo]\npistol=150\n");
    expect(!ini::write(folder / "ammo.ini", pistol, "201") && ini::write(folder / "ammo.ini", pistol, "200"),
           "an ammo change exceeded the configured ceiling");

    auto grouped = ini::parse_manifest("[mod]\nid=grouped\nname=Grouped\n"
        "[switch]\nsection=General\nkey=first\nlabel=First\ndefault=1\n"
        "[switch]\nsection=General\nkey=second\nlabel=Second\ndefault=0\n"
        "[switch]\nsection=Audio\nkey=first\nlabel=Audio first\ndefault=0\n"
        "[switch]\nsection=Audio\nkey=missing\nlabel=Missing\ndefault=1\n")[0];
    const auto grouped_text = "[Audio]\nfirst=0\n[general]\nsecond=0\nfirst=1\n";
    const auto grouped_rows = ini::rows(grouped, grouped_text);
    expect(grouped_rows.size() == 4 && grouped_rows[0].item->id == "Audio.first" &&
           grouped_rows[1].item->id == "General.second" && grouped_rows[2].item->id == "General.first" &&
           grouped_rows[3].item->id == "Audio.missing", "settings were not ordered by the original config, or a missing key was dropped");
    expect(grouped_rows[0].category == "Audio" && grouped_rows[1].category == "general" &&
           grouped_rows[1].category_id == grouped_rows[2].category_id && grouped_rows[0].category_id != grouped_rows[1].category_id,
           "same-named keys or config sections were mixed together");
    const auto registration = ini::registration(grouped, grouped_rows, 1, 1);
    expect(registration.find("\"category\":\"General\"") != std::string::npos &&
           registration.find("\"category_id\":\"sectiongeneral:1\"") != std::string::npos,
           "section data did not reach the registration event");

    auto comments = ini::parse_manifest("[mod]\nid=comments\nname=Comments\n"
        "[switch]\nkey=a\nlabel=A\n[switch]\nkey=b\nlabel=B\n[switch]\nkey=c\nlabel=C\n")[0];
    const auto comment_rows = ini::rows(comments, "; --- Simple: Quality\nb=1\n; === Another ===\na=0\n; --- Simple: Quality\nc=1\n");
    expect(comment_rows.size() == 3 && comment_rows[0].item->key == "b" && comment_rows[1].item->key == "a" &&
           comment_rows[2].item->key == "c" && comment_rows[0].category == "Simple: Quality" &&
           comment_rows[0].category == comment_rows[2].category && comment_rows[0].category_id != comment_rows[2].category_id &&
           comment_rows[1].category == "Another", "comment headings or repeated headings were lost");
    const auto quoted = ini::lines("[A]\n; Label: Friendly\n; Description: Keep this setting\n; Default: false\nEnabled = \"Yes\" ; inline # note\n");
    const auto* quoted_line = &quoted.back();
    const auto comment_info = ini::metadata(*quoted_line);
    expect(quoted_line->value == "Yes" && quoted_line->comment == "inline # note" &&
           comment_info.label == "Friendly" && comment_info.help.find("Keep this setting") != std::string::npos && comment_info.preset == "false",
           "quoted values or adjacent comment metadata were not parsed");
    put(folder / "quoted.ini", "[A]\nEnabled = \"Yes\" ; inline # note\n");
    expect(ini::write(folder / "quoted.ini", item("A", "Enabled"), "false") &&
           ini::read(folder / "quoted.ini", typed_text) &&
           typed_text == "[A]\nEnabled = \"No\" ; inline # note\n",
           "editing a quoted scalar lost its quotes or inline comment");
    const auto from_comments = ini::parse_manifest("[mod]\nid=comments\n[switch]\nkey=Enabled\n")[0];
    const auto comment_registration = ini::registration(from_comments, ini::rows(from_comments,
        "; Label: Friendly\n; Description: Keep this setting\n; Default: false\nEnabled=1\n"), 1, 1);
    expect(comment_registration.find("\"label\":\"Friendly\"") != std::string::npos &&
           comment_registration.find("\"description\":\"Keep this setting\"") != std::string::npos &&
           comment_registration.find("\"default\":false") != std::string::npos,
           "an adapter without explicit metadata did not use config comments");
    auto supplemental = ini::parse_manifest("[mod]\nid=supplemental\nname=Supplemental\nfile={dir}/supplemental.ini\n"
        "[switch]\nkey=Known\nlabel=Explicit\n[switch]\nsection=Feature\nkey=Mode\nlabel=Mode\ntype=list\n"
        "option=true|Enabled\noption=false|Disabled\ndefault=true\n")[0];
    expect(ini::discover_settings(supplemental, "[Feature]\nKnown=0\nMode=true\nNew=yes\nCount=1\n"
        "; Label: Friendly\n; Description: New setting\n; Default: false\nOther=on\n[Feature2]\nNew=off\n") &&
           supplemental.switches.size() == 5, "new boolean settings were not discovered alongside explicit settings");
    const auto supplemental_rows = ini::rows(supplemental, "[Feature]\nKnown=0\nMode=true\nNew=yes\nCount=1\n"
        "; Label: Friendly\n; Description: New setting\n; Default: false\nOther=on\n[Feature2]\nNew=off\n");
    expect(supplemental_rows.size() == 5 && supplemental_rows[0].item->label == "Explicit" &&
           supplemental_rows[1].value == "Enabled" && supplemental_rows[2].value == "true" &&
           supplemental_rows[3].item->label == "Friendly" && supplemental_rows[3].item->help == "New setting" &&
           supplemental_rows[3].item->preset == "false" && supplemental_rows[4].item->section == "Feature2",
           "explicit settings, comments, numeric values or repeated sections were mishandled during discovery");
    expect(!ini::discover_settings(supplemental, "[Feature]\nKnown=0\nMode=true\nNew=yes\nCount=1\n"
        "; Label: Friendly\n; Description: New setting\n; Default: false\nOther=on\n[Feature2]\nNew=off\n") &&
           ini::discover_settings(supplemental, "[Feature]\nKnown=0\nMode=true\nCount=1\n") &&
           supplemental.switches.size() == 2, "unchanged discovery was not stable or removed keys were retained");
    supplemental.discover = false;
    expect(!ini::discover_settings(supplemental, "[Feature]\nNew=true\n") && supplemental.switches.size() == 2,
           "explicit adapter discovery could not be disabled");
    auto supplemental_script = ini::parse_manifest("[mod]\nid=script\nfile=scripts/example.luau\n"
        "[switch]\nsection=SETTINGS\nkey=Known\nlabel=Known\n")[0];
    expect(ini::discover_settings(supplemental_script, "local SETTINGS = {\nKnown = false,\nNew = true,\nCount = 1,\n}\n") &&
           supplemental_script.switches.size() == 2 && supplemental_script.switches[1].key == "New",
           "new script settings were not discovered safely");

    auto mods = ini::parse_manifest("[mod]\nid=demo\nname=Demo\nfile={dir}/demo.ini\nrequires={dir}/demo.asi\n[switch]\nsection=A\nkey=Enabled\nlabel=On\n");
    expect(mods.size() == 1 && mods[0].switches[0].id == "A.Enabled", "manifest parsing failed");
    expect(!ini::locate(mods[0], folder), "a mod without its plugin was accepted");
    put(folder / "mods" / "demo.asi", "");
    expect(ini::locate(mods[0], folder) == folder / "mods/demo.ini", "an installed mod was not found");
    mods[0].file = "{dir}/../../secret.ini";
    expect(!ini::locate(mods[0], folder), "a path outside the runner was accepted");
    std::filesystem::create_directories(folder / "plugins");
    wchar_t executable[32768]{};
    expect(GetModuleFileNameW(nullptr, executable, 32768) != 0, "the test executable could not be found");
    std::filesystem::copy_file(executable, folder / "plugins" / "safe.asi", std::filesystem::copy_options::overwrite_existing);
    put(folder / "plugins" / "plain.asi", "plain");
    expect(ini::native_reload_target(folder, "safe.asi") && !ini::native_reload_target(folder, "plain.asi"),
           "a plain plugin was considered eligible for targeted reload");
    put(folder / "plugins" / "vise.asi", "");
    put(folder / "plugins" / "vise.ini", "[vise]\nsetting=true\n");
    for (const auto& discovered : ini::discover(folder, {})) expect(!ini::is_vise(discovered), "VISE's config was auto-discovered");
    put(folder / "plugins" / "unknown.asi", "");
    put(folder / "plugins" / "unknown.ini", "[general]\nsetting=true\n");
    std::filesystem::create_directories(folder / "scripts");
    put(folder / "scripts" / "scripted.luau", "local x = true\n");
    put(folder / "scripts" / "scripted.ini", "[general]\nsetting=true\n");
    const auto unknown = ini::discover(folder, {});
    expect(!unknown.empty() && unknown[0].live == "unknown" && !unknown[0].restart,
           "an unknown config watcher was incorrectly promised to require restart");
    bool scripted = false;
    for (const auto& mod : unknown) if (mod.id == "config_scripted") scripted = mod.reload_scripts;
    expect(scripted, "a config beside its own Luau script did not opt in to reload");
    expect(ini::is_vise(ini::parse_manifest("[mod]\nid=vise_runner\nfile=anything.ini\n")[0]),
           "a custom adapter could add VISE itself");
    const std::string raw = "{\"ok\":true,\"offset\":0,\"pages\":[\"main\",\"ext_mod\"],\"rows\":[]}";
    expect(universal::menu_pipe::without_pages(raw) == "{\"ok\":true,\"offset\":0,\"rows\":[]}", "pipe pages were not stripped");
    expect(universal::menu_pipe::field("{\"row_id\":\"ext_mod/toggle\",\"value\":true}", "row_id") == "ext_mod/toggle",
           "pipe row id was not parsed");
    expect(universal::menu_pipe::next_offset(20, "{\"ok\":true,\"count\":7,\"truncated\":true}") == 27,
           "short pipe page skipped rows");
    expect(universal::menu_pipe::next_offset(20, "{\"ok\":true,\"count\":7,\"truncated\":false}") == -1,
           "completed pipe page continued");
    universal::menu_pipe::MenuExtension ext{};
    ext.size = sizeof(ext); ext.major = 1; ext.minor = 3;
    ext.get_toggle = [](const char*, int32_t* out) -> vise_status_t { *out = 0; return VISE_OK; };
    ext.run_row = [](const char* id) -> vise_status_t {
        return std::string(id) == "settings_key_bindings/local_control_pipe_stream_deck" ? VISE_OK : VISE_ERR_NOT_FOUND;
    };
    expect(universal::menu_pipe::enable_pipe_ext(&ext), "public VISE pipe toggle was not invoked");
    ext.get_toggle = [](const char*, int32_t* out) -> vise_status_t { *out = 1; return VISE_OK; };
    expect(universal::menu_pipe::enable_pipe_ext(&ext), "already-enabled VISE pipe was rejected");
    Mock mock;
    vise_host_api_v1 host{};
    host.size = sizeof(host); host.abi_major = VISE_ABI_MAJOR; host.abi_minor = 3; host.ctx = &mock;
    host.subscribe_event = &subscribe; host.unsubscribe_event = &unsubscribe;
    host.register_tick = &tick; host.unregister_tick = &untick; host.emit_event = &emit;
    host.register_pause_entry = &pause; host.unregister_pause_entry = &unpause;
    vise_plugin_info_v1 info{};
    expect(vise_plugin_init(&host, &info) == VISE_OK, "init failed");
    expect(info.abi_minor == 3, "minimum ABI changed");
    expect(std::string(info.version.data, info.version.len) == US_VERSION &&
           std::string(info.author.data, info.author.len) == US_AUTHOR, "plugin metadata differs from vmod.json");
    state.host = &host;
    auto supplemental_script_mod = ini::parse_manifest("[mod]\nid=supplemental\nname=Supplemental\nfile=scripts/supplemental.luau\n"
        "[switch]\nsection=SETTINGS\nkey=Known\nlabel=Known\n")[0];
    const auto supplemental_file = folder / "scripts" / "supplemental.luau";
    put(supplemental_file, "local SETTINGS = {\nKnown = false,\nNew = true,\n}\n");
    adapters.push_back({supplemental_script_mod, supplemental_file, {}, 0});
    auto& supplemental_adapter = adapters.back();
    expect(publish(supplemental_adapter) && supplemental_adapter.switches == 2 &&
           std::count(mock.events.begin(), mock.events.end(), "universal_settings:register") == 1,
           "publishing an adapter did not discover new script settings");
    save("supplemental", "SETTINGS.New", "false");
    std::string supplemental_text;
    expect(ini::read(supplemental_file, supplemental_text) && supplemental_text.find("New = false") != std::string::npos,
           "a discovered script setting could not be saved through its original adapter");
    put(supplemental_file, "local SETTINGS = {\nKnown = false,\n}\n");
    expect(publish(supplemental_adapter) && supplemental_adapter.switches == 1 &&
           supplemental_adapter.mod.switches.size() == 1, "a removed discovered script setting remained registered");
    put(supplemental_file, "local SETTINGS = {\n}\n");
    expect(!publish(supplemental_adapter) && supplemental_adapter.switches == 0 &&
           std::count(mock.events.begin(), mock.events.end(), "universal_settings:unregister") == 1,
           "an empty script-backed adapter was not unregistered");
    adapters.clear();
    const auto register_page = [](const std::string& id, const std::string& name, const std::string& alias = {}, bool owns = false) {
        universal::json::Value value;
        const auto body = "{\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"index\":1,\"total\":1,\"pause_entries\":[" +
            (alias.empty() ? "" : "\"" + alias + "\"") + "],\"owns_pause_entry\":" + (owns ? "true" : "false") +
            ",\"rows\":[{\"id\":\"on\",\"label\":\"On\",\"type\":\"boolean\"}]}";
        expect(universal::json::Reader(body).read(value) && page.receive(value), "test mod did not register");
    };
    register_page("universal_settings", "Universal Settings");
    register_page("sample", "Sample");
    mock.existing.insert("Already Here Settings");
    register_page("already", "Already Here");
    refresh_entries();
    expect(mock.entries.size() == 2 && entries.contains("universal_settings") && entries.contains("sample") &&
           !entries.contains("already") && !entry_failures.contains("universal_settings"),
           "the backup page was registered or individual entries were not preserved");
    for (const auto& [id, entry] : mock.entries)
        expect(entry.first != "Mod Settings" && entry.second == VISE_PAUSE_ENTRY_FLAG_NONE, "an entry is the backup page or not bundled in VISE Plugins");
    page.forget("sample");
    refresh_entries();
    expect(mock.entries.size() == 1 && !entries.contains("sample"), "a removed mod kept its entry");
    for (int i = 0; i < 65; ++i) register_page("extra" + std::to_string(i), "Extra " + std::to_string(i));
    refresh_entries();
    expect(mock.entries.size() == 60 && entries.contains("universal_settings"), "the entry limit did not preserve Universal Settings' own page");
    for (int i = 0; i < 65; ++i) page.forget("extra" + std::to_string(i));
    refresh_entries();
    mock.existing.insert("Custom Radio Settings");
    register_page("gta6_custom_radio", "GTA6 Custom Radio", "Custom Radio Settings");
    refresh_entries();
    expect(!entries.contains("gta6_custom_radio"), "a mod's known root pause entry was duplicated");
    mock.existing.erase("Custom Radio Settings");
    refresh_entries();
    expect(entries.contains("gta6_custom_radio"), "a missing alias did not fall back to the mod's own entry");
    mock.existing.insert("Custom Radio Settings");
    refresh_entries();
    expect(!entries.contains("gta6_custom_radio"), "an alias registered later did not remove the duplicate");
    page.forget("gta6_custom_radio");
    register_page("owned", "Owned", "", true);
    refresh_entries();
    expect(!entries.contains("owned"), "a mod with its own direct native menu was duplicated");
    page.forget("owned");
    mock.existing.insert("Already Here");
    vise_handle_t own{};
    expect(add_entry("Already Here", own) == VISE_ERR_ALREADY_REGISTERED && !own.id,
           "an existing VISE Plugins entry was not detected");
    runner_root = folder;
    const auto previous = vise_core_reload_plugin("count");
    schedule_reload(reload_manifest);
    reloads["sample"].due = 0;
    process_reloads();
    process_reloads();
    expect(vise_core_reload_plugin("count") == previous + 1 &&
           std::count(mock.events.begin(), mock.events.end(), "sample:reload") == 1,
           "the explicit reload event or targeted plugin reload was not emitted once");
    expect(ini::native_reload_target(folder, "safe.asi"), "the safe reload target vanished");
    std::filesystem::remove_all(folder);
    mock.entries.clear();
    if (worker.joinable()) worker.join();
    state.running.store(true);
    const char enabled[] = "{\"enabled\":true}";
    const char disabled[] = "{\"enabled\":false}";
    mock.scan(nullptr, {}, {enabled, sizeof(enabled) - 1});
    expect(state.enabled, "discovery switch did not enable scanning");
    mock.scan(nullptr, {}, {disabled, sizeof(disabled) - 1});
    expect(!state.enabled, "discovery switch did not disable scanning");
    const char request[] = "{\"row_id\":\"ext_mod/toggle\",\"value\":true}";
    mock.set(nullptr, {}, {request, sizeof(request) - 1});
    expect(commands.size() == 1 && commands.back().first == "ext_mod/toggle", "queued setting was dropped");
    commands.clear(); state.running.store(false);
    vise_plugin_shutdown(&host);
    std::puts("native.spec: passed");
}
