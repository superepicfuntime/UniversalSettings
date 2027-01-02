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
    Mod category_tabs; category_tabs.category_tabs = true; category_tabs.rows.resize(6);
    for (size_t i = 0; i < category_tabs.rows.size(); ++i) {
        category_tabs.rows[i].category = "Tab " + std::to_string(i);
        category_tabs.rows[i].category_id = std::to_string(i);
    }
    expect(layout(category_tabs).size() == 6 && tab_labels(category_tabs, layout(category_tabs))[5] == "Tab 5",
           "explicit categories did not create separate native tabs");
}

void file_notifications() {
    const auto root = std::filesystem::temp_directory_path() / ("universal-settings-watch-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    const auto file = root / "settings.ini";
    const auto nested = root / "new" / "nested";
    const auto put = [](const std::filesystem::path& path, const std::string& text) {
        std::ofstream(path, std::ios::binary) << text;
    };
    const auto wait = [](universal::files::Watcher& watcher) {
        for (int i = 0; i < 200; ++i) { if (watcher.changed()) return true; Sleep(10); }
        return false;
    };
    put(file, "enabled=true\n");
    universal::files::Watcher watcher;
    watcher.file(file);
    watcher.directory(nested);
    expect(!watcher.changed(), "adding a file watch immediately signaled a change");
    put(file, "enabled=false\n");
    expect(wait(watcher), "editing an INI did not raise a Windows notification");
    put(root / "replacement.tmp", "enabled=true\n");
    expect(MoveFileExW((root / "replacement.tmp").c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0 &&
           wait(watcher), "atomically replacing an INI did not raise a Windows notification");
    std::filesystem::create_directories(nested);
    expect(wait(watcher), "a missing watched folder was not detected through its parent");
    watcher.directory(nested);
    put(nested / "custom.ini", "[mod]\n");
    expect(wait(watcher), "adding a custom adapter did not raise a Windows notification");
    for (int i = 0; i < 10; ++i) { (void)watcher.changed(); Sleep(10); }
    watcher.files({file});
    watcher.files({});
    expect(!watcher.changed(), "removing a watched file did not prune its stale directory notification");
    put(file, "enabled=false\n");
    Sleep(100);
    expect(!watcher.changed(), "a pruned file directory was still being watched");
    watcher.clear();
    std::filesystem::remove_all(root);
}

void modifiers() {
    expect(universal::controller::sdl_triggers(16384, -1).left > 0.49f &&
           universal::controller::sdl_triggers(16384, -1).right == 0 &&
           universal::controller::xinput_triggers(0, 255).right == 1,
           "SDL3 or XInput trigger normalization was wrong");
    universal::controller::Triggers merged;
    universal::controller::choose(merged, universal::controller::sdl_triggers(100, 0));
    universal::controller::choose(merged, universal::controller::xinput_triggers(255, 0));
    expect(merged.left == 1, "a stronger backend did not replace a weaker trigger");
    universal::controller::Repeater light;
    expect(light.step(0.2f, 0, 1000, 1) == -1 && light.step(0.15f, 0, 1010, 1) == 0 &&
           light.step(0.15f, 0, 1260, 1) == -1 && light.step(0, 0, 1270, 1) == 0 &&
           light.step(0, 0.2f, 1280, 1) == 1,
           "light trigger presses or the release hysteresis were not detected");
    static uint32_t next = 0;
    static std::map<uint32_t, float> steps;
    static std::map<uint32_t, float> values;
    static std::map<uint32_t, std::string> helps;
    static std::map<uint32_t, std::vector<std::string>> help_calls;
    static std::map<uint32_t, bool> changed;
    static std::map<uint32_t, uint32_t> kinds;
    static uint32_t focused = 0;
    static int32_t open = 0;
    vise_gameui_api_v1 api{};
    api.size = sizeof(api);
    api.settings_page_create = [](void*, const char*, uint32_t* out) { *out = 1; return VISE_OK; };
    api.settings_page_destroy = [](void*, uint32_t) { return VISE_OK; };
    api.settings_page_tab_add = [](void*, uint32_t, const char*, uint32_t* out) { *out = 1; return VISE_OK; };
    api.settings_page_section_add = [](void*, uint32_t, const char*, uint32_t* out) { *out = 1; return VISE_OK; };
    api.settings_page_row_add = [](void*, uint32_t, const vise_gameui_settings_row_desc_v1* desc, uint32_t* out) {
        *out = ++next; steps[*out] = desc->float_step; values[*out] = desc->float_value;
        helps[*out] = desc->help ? desc->help : ""; kinds[*out] = desc->kind; return VISE_OK;
    };
    api.settings_page_row_set_range = [](void*, uint32_t row, int32_t, int32_t, int32_t, float, float, float step) {
        steps[row] = step; return VISE_OK;
    };
    api.settings_page_is_open = [](void*, uint32_t, int32_t* out) { *out = open; return VISE_OK; };
    api.settings_page_get_focused_row = [](void*, uint32_t, uint32_t* row) { *row = focused; return VISE_OK; };
    api.settings_page_row_set_float = [](void*, uint32_t row, float value) { values[row] = value; return VISE_OK; };
    api.settings_page_row_set_help = [](void*, uint32_t row, const char* help) {
        helps[row] = help; help_calls[row].push_back(help); return VISE_OK;
    };
    api.settings_page_row_poll = [](void*, uint32_t row, int32_t* whole, float* real, int32_t* dirty) {
        *whole = static_cast<int32_t>(values[row]); *real = values[row]; *dirty = changed[row] ? 1 : 0; changed[row] = false; return VISE_OK;
    };
    universal::page::Page modifier_page;
    modifier_page.connect(api);
    universal::json::Value body;
    expect(universal::json::Reader("{\"id\":\"modifier\",\"name\":\"Modifier\",\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"amount\",\"label\":\"Amount\",\"type\":\"number\",\"value\":0,\"default\":0,\"min\":0,\"max\":1,\"step\":0.05,\"fine_step\":0.01},"
        "{\"id\":\"sink\",\"label\":\"Sink\",\"type\":\"number\",\"value\":0.2,\"default\":0,\"min\":0,\"max\":0.9,\"step\":0.05,\"fine_step\":0.01,\"coarse_step\":0.1}]}").read(body) &&
        modifier_page.receive(body), "modifier fixture did not register");
    std::string note;
    expect(modifier_page.sync(note) == VISE_OK && next == 4 && steps[1] == 0.05f && steps[2] == 0.01f, "modifier fixture rows were not built");
    expect(helps[1].find("~INPUT_FRONTEND_LEFT~ -0.05 | ~INPUT_FRONTEND_RIGHT~ +0.05.") != std::string::npos &&
           helps[2].find("~INPUT_FRONTEND_LEFT~ -0.01 | ~INPUT_FRONTEND_RIGHT~ +0.01.") != std::string::npos &&
           helps[2].find("Fine adjustment:") == std::string::npos, "regular and fine row D-pad steps were missing or duplicated");
    expect(!modifier_page.controller_open(), "controller polling treated the page-open grace period as an open page");
    open = 1;
    expect(modifier_page.controller_open(), "controller polling did not detect a strictly open settings page");
    open = 0;
    modifier_page.modifier(true, 1);
    expect(steps[1] == 0.01f &&
           helps[1].find("~INPUT_FRONTEND_LEFT~ -0.01 | ~INPUT_FRONTEND_RIGHT~ +0.01.") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_LT~ -0.2 | ~INPUT_FRONTEND_RT~ +0.2.") != std::string::npos,
           "Shift did not apply or show the fine D-pad step without changing the trigger step");
    modifier_page.modifier(false);
    expect(steps[1] == 0.05f &&
           helps[1].find("~INPUT_FRONTEND_LEFT~ -0.05 | ~INPUT_FRONTEND_RIGHT~ +0.05.") != std::string::npos,
           "releasing Shift did not restore the regular D-pad step");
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
    expect(first.has_value() && first->setting == "amount" && first->value == "0.2" &&
           values[1] == 0.2f && values[2] == 0.2f, "R2 did not apply one coarse step to both slider rows");
    expect(!modifier_page.controller(0, 1, 1100).has_value(), "holding R2 repeated too soon");
    const auto repeat = modifier_page.controller(0, 1, 1400);
    expect(repeat.has_value() && repeat->value == "0.4", "holding R2 did not repeat at the intended interval");
    expect(!modifier_page.controller(1, 1, 1500).has_value(), "pressing both triggers did not cancel adjustment");
    expect(!modifier_page.controller(0, 0, 1600).has_value(), "releasing triggers changed the value");
    const auto left = modifier_page.controller(1, 0, 1700);
    expect(left.has_value() && left->value == "0.2", "L2 did not decrease by the coarse step");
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

    next = 0; steps.clear(); values.clear(); helps.clear(); help_calls.clear(); focused = 1;
    expect(universal::page::format_help("One. Two; three. e.g. Next") == "One.~n~Two~n~three. e.g. Next" &&
           universal::page::format_help("Already~n~split. Next") == "Already~n~split.~n~Next",
           "general help formatting did not preserve tokens and split sentences safely");
    expect(universal::page::bounded_help("hello ~INPUT_FRONTEND_RT~ world", 20).find("~INPUT_") == std::string::npos,
           "help truncation split a native button token");
    expect(universal::page::join_help("One.~n~", "Two.", true) == "One.~n~~n~Two." &&
           universal::page::join_help("One.~n~~n~", "Two.", true) == "One.~n~~n~Two." &&
           universal::page::prompt_amount(0.0000001) == "1e-07" &&
           universal::page::prompt_amount(1e20) == "1e+20",
           "help separators or compact step amounts were not preserved");
    const auto help_manifest = universal::ini::parse_manifest("[mod]\nid=help\n[switch]\nkey=x\nhelp=0 is off; 1 is on. ; note\n")[0];
    expect(help_manifest.switches[0].help == "0 is off; 1 is on." &&
           universal::ini::lines("x=1; comment")[0].value == "1" &&
           universal::ini::lines("x=1; comment")[0].comment == "comment",
           "manifest help lost a literal semicolon or config comments were parsed as help");
    universal::page::Page prompts_page;
    prompts_page.connect(api);
    body = {};
    expect(universal::json::Reader("{\"id\":\"prompts\",\"name\":\"Prompts\",\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"generic\",\"label\":\"Generic\",\"help\":\"Description\",\"type\":\"integer\",\"value\":13,\"default\":0,\"min\":0,\"max\":100,\"step\":1},"
        "{\"id\":\"explicit\",\"label\":\"Explicit\",\"type\":\"integer\",\"value\":0,\"default\":0,\"min\":0,\"max\":100,\"step\":5,\"fine_step\":1},"
        "{\"id\":\"switch\",\"label\":\"Switch\",\"help\":\"Switch description\",\"type\":\"boolean\",\"value\":true,\"default\":false}]}").read(body) &&
        prompts_page.receive(body) && prompts_page.sync(note) == VISE_OK,
        "controller prompt fixture did not register");
    expect(kinds[1] == VISE_SETTINGS_ROW_INT &&
           helps[1] == "Description~n~~n~~INPUT_FRONTEND_LEFT~ -1 | ~INPUT_FRONTEND_RIGHT~ +1.~n~~INPUT_FRONTEND_LT~ -10 | ~INPUT_FRONTEND_RT~ +10.",
           "the native row did not show D-pad before trigger prompts");
    expect(steps[1] == 1 && values[1] == 13, "generic integer sliders did not preserve their value");
    expect(helps[2].find("~INPUT_FRONTEND_LEFT~ -5 | ~INPUT_FRONTEND_RIGHT~ +5.") == 0 &&
           helps[2].find("~INPUT_FRONTEND_LT~ -20 | ~INPUT_FRONTEND_RT~ +20") != std::string::npos &&
           helps[2].find("~INPUT_FRONTEND_LEFT~") < helps[2].find("~INPUT_FRONTEND_LT~") &&
           helps[3].find("~INPUT_FRONTEND_LT~") != std::string::npos &&
           helps[3].find("~INPUT_FRONTEND_LEFT~ -1 | ~INPUT_FRONTEND_RIGHT~ +1.") != std::string::npos &&
           helps[4] == "Switch description" && helps[4].find("~INPUT_FRONTEND_LEFT~") == std::string::npos,
           "controller prompts appeared on the wrong rows or in the wrong order");
    prompts_page.enable_controller_coarse(false);
    Sleep(75); prompts_page.poll();
    expect(helps[1] == "Description~n~~n~~INPUT_FRONTEND_LEFT~ -1 | ~INPUT_FRONTEND_RIGHT~ +1." &&
           helps[1].find("~INPUT_FRONTEND_LT~") == std::string::npos,
           "disabling coarse adjustment removed D-pad prompts or left trigger prompts behind");
    prompts_page.enable_controller_coarse(true);
    Sleep(75); prompts_page.poll();
    expect(helps[1].find("~INPUT_FRONTEND_LT~") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_LEFT~") < helps[1].find("~INPUT_FRONTEND_LT~"),
           "re-enabling coarse adjustment did not restore the ordered trigger prompts");

    for (const auto& live : {"watch", "menu", "reload", "unknown"}) {
        for (const bool restart : {false, true}) {
            universal::page::Page live_page;
            live_page.connect(api);
            body = {};
            const auto fixture = std::string("{\"id\":\"live\",\"name\":\"Live\",\"live\":\"") + live +
                "\",\"restart\":" + (restart ? "true" : "false") +
                ",\"index\":1,\"total\":1,\"rows\":[{\"id\":\"on\",\"label\":\"On\",\"help\":\"Description\",\"type\":\"boolean\",\"value\":true,\"default\":false}]}";
            expect(universal::json::Reader(fixture).read(body) && live_page.receive(body) && live_page.sync(note) == VISE_OK,
                   "live metadata fixture did not register");
            expect(helps[next] == (restart ? "Description~n~Restart the game to apply." : "Description"),
                   "native help announced a live path or hid a required restart");
        }
    }

    next = 0; steps.clear(); values.clear(); helps.clear(); help_calls.clear(); changed.clear(); focused = 1;
    universal::page::Page panda_page;
    panda_page.connect(api);
    body = {};
    expect(universal::json::Reader("{\"id\":\"panda\",\"name\":\"Panda\",\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"price\",\"label\":\"Price\",\"help\":\"" + std::string(240, 'x') + "\",\"type\":\"integer\",\"format\":\"dollars\","
        "\"display_factor\":1000,\"value\":45000,\"default\":45000,\"min\":0,\"max\":1000000,\"step\":5000,\"coarse_step\":500000}]}").read(body) &&
        panda_page.receive(body) && panda_page.sync(note) == VISE_OK, "PandaMart step fixture did not register");
    expect(helps[1].size() <= universal::page::max_help_bytes && helps[1].find("...") != std::string::npos &&
           helps[1].find("Current: $45,000.") != std::string::npos &&
           helps[1].find("Slider units: $1,000.") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_LEFT~ -5 | ~INPUT_FRONTEND_RIGHT~ +5.") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_LT~ -500 | ~INPUT_FRONTEND_RT~ +500.") != std::string::npos,
           "long help clipped D-pad steps, a complete +500 trigger amount, or calculated details");
    expect(helps[1].find("~INPUT_FRONTEND_LEFT~") < helps[1].find("~INPUT_FRONTEND_LT~") &&
           helps[1].find("~n~~n~~INPUT_FRONTEND_LEFT~") != std::string::npos &&
           helps[1].find("...") < helps[1].find("Current:"),
           "long help did not prioritize and separate controller prompts from the description");
    const auto panda_change = panda_page.controller(0, 1, 1000);
    expect(panda_change && panda_change->value == "545000" && helps[1].empty(),
           "changing a focused scaled slider did not clear and refresh its calculated current help");
    Sleep(75); panda_page.poll();
    expect(helps[1].find("Current: $545,000.") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_RT~ +500.") != std::string::npos &&
           helps[1].size() <= universal::page::max_help_bytes,
           "live calculated help lost its current amount or clipped the trigger after a change");
    next = 0; steps.clear(); values.clear(); helps.clear(); help_calls.clear(); changed.clear(); focused = 1;
    universal::page::Page budget_page;
    budget_page.connect(api);
    body = {};
    expect(universal::json::Reader("{\"id\":\"budget\",\"name\":\"Budget\",\"restart\":true,\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"large\",\"label\":\"Large\",\"help\":\"" + std::string(240, 'x') + "\",\"type\":\"integer\","
        "\"value\":1e20,\"default\":1e20,\"min\":0,\"max\":1e21,\"step\":1e20,\"coarse_step\":1e20},"
        "{\"id\":\"@menu_event\",\"label\":\"Open Mod Menu\",\"help\":\"" + std::string(240, 'x') + "\",\"type\":\"action\"}]}").read(body) &&
        budget_page.receive(body) && budget_page.sync(note) == VISE_OK, "extreme controller help fixture did not register");
    expect(helps[1].size() <= universal::page::max_help_bytes && helps[1].find("Restart the game to apply.") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_LEFT~ -1e+20 | ~INPUT_FRONTEND_RIGHT~ +1e+20.") != std::string::npos &&
           helps[1].find("~INPUT_FRONTEND_LT~ -1e+20 | ~INPUT_FRONTEND_RT~ +1e+20.") != std::string::npos &&
           helps[2].size() <= universal::page::max_help_bytes && helps[2] == std::string(240, 'x'),
           "large steps clipped controller prompts or action help got slider prompts");
    next = 0; steps.clear(); values.clear(); helps.clear(); help_calls.clear(); changed.clear(); focused = 1;
    universal::page::Page scaled_page;
    scaled_page.connect(api);
    body = {};
    expect(universal::json::Reader("{\"id\":\"scaled\",\"name\":\"Scaled\",\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"amount\",\"label\":\"Amount\",\"type\":\"number\",\"display_factor\":10,\"value\":25,\"default\":25,\"min\":0,\"max\":100,\"step\":1,\"coarse_step\":10}]}").read(body) &&
        scaled_page.receive(body) && scaled_page.sync(note) == VISE_OK &&
        helps[1].find("Current: 25.") != std::string::npos, "non-dollar scaled values did not show their actual current value");
    expect(scaled_page.controller(0, 1, 1000).has_value(), "a scaled non-dollar slider did not adjust");
    Sleep(75); scaled_page.poll();
    expect(helps[1].find("Current: 35.") != std::string::npos, "live help did not recalculate a non-dollar scaled value");
    next = 0; steps.clear(); values.clear(); helps.clear(); help_calls.clear(); changed.clear(); focused = 1;
    universal::page::Page capped_page;
    capped_page.connect(api);
    body = {};
    expect(universal::json::Reader("{\"id\":\"capped\",\"name\":\"Capped\",\"index\":1,\"total\":1,\"rows\":["
        "{\"id\":\"amount\",\"label\":\"Amount\",\"type\":\"integer\",\"value\":300,\"default\":300,\"min\":1,\"max\":65535,\"step\":1}]}").read(body) &&
        capped_page.receive(body) && capped_page.sync(note) == VISE_OK &&
        helps[1].find("~INPUT_FRONTEND_RT~ +4000.") != std::string::npos, "the full ammo range did not show its coarse step");
    const auto cap_manifest = universal::ini::parse_manifest("[mod]\nid=capped\n[switch]\nkey=cap\ntype=integer\nmin=1\nmax=65535\ndefault=9999\n"
        "[switch]\nkey=amount\ntype=integer\nmin=1\nmax=65535\nmax_from=cap\nstep=1\ndefault=300\n")[0];
    expect(capped_page.ranges("capped", universal::ini::rows(cap_manifest, "cap=9999\namount=300\n")), "changing an ammo ceiling failed");
    Sleep(75); capped_page.poll();
    expect(helps[1].find("~INPUT_FRONTEND_RT~ +500.") != std::string::npos,
           "a dependent range did not refresh its coarse prompt to 5% of the new range");
}

int main() {
    layouts();
    file_notifications();
    modifiers();
    namespace ini = universal::ini;
    universal::config::Values own_values;
    expect(universal::config::parse("[settings]\ndiscover_vise_menu=false\ncontroller_coarse=false\n", own_values) &&
           !own_values.discovery && !own_values.controller && own_values.discovery_mode == ini::Discovery::standard,
           "Universal Settings' own config values were not read");
    expect(universal::config::parse("[settings]\ndiscovery_mode=aggressive\n", own_values) &&
           own_values.discovery_mode == ini::Discovery::aggressive &&
           !universal::config::parse("[settings]\ndiscovery_mode=invalid\n", own_values),
           "automatic discovery modes were not validated");
    expect(universal::config::parse("[settings]\ncontroller_step_toggle=true\n", own_values) &&
           universal::config::parse("[settings]\ncontroller_step_toggle=invalid\n", own_values),
           "the removed Y opt-in was not safely ignored");
    own_values = {};
    expect(universal::config::parse("[settings]\ncontroller_fine=false\ncontroller_coarse=true\n", own_values) && own_values.controller,
           "the canonical controller config key did not take precedence over its legacy alias");
    std::string shipped;
    expect(ini::read("src/config/UniversalSettings.ini", shipped), "the shipped config was not found");
    for (auto at = shipped.find("\r\n"); at != std::string::npos; at = shipped.find("\r\n", at)) shipped.erase(at, 1);
    expect(shipped == universal::config::template_text &&
           universal::config::parse(shipped, own_values) && own_values.discovery && own_values.controller &&
           own_values.discovery_mode == ini::Discovery::standard && own_values.max_dollars == 2000000 &&
           universal::config::documentation().find("Beside UniversalSettings.asi") != std::string::npos &&
           universal::config::example().find("; [mod]") != std::string::npos &&
           universal::config::example().find("; type=list") != std::string::npos,
           "the shipped config, embedded documentation or defaults are out of sync");
    const auto template_lines = ini::lines(shipped);
    for (const auto& [key, comments] : universal::config::setting_documentation()) {
        ini::Switch setting; setting.section = "settings"; setting.key = key;
        const auto* line = ini::find(template_lines, setting);
        expect(line && line->preceding == comments && comments.find('\n') != std::string::npos,
               "shipped setting documentation was not adjacent to its key");
    }
    own_values = {}; own_values.discovery = false; own_values.controller = false;
    own_values.discovery_mode = ini::Discovery::aggressive; own_values.max_dollars = 4000000;
    const auto rendered = universal::config::render(own_values);
    universal::config::Values rendered_values;
    expect(universal::config::parse(rendered, rendered_values) && !rendered_values.discovery &&
           !rendered_values.controller && rendered_values.discovery_mode == ini::Discovery::aggressive &&
           rendered_values.max_dollars == 4000000 && rendered.find(universal::config::documentation_marker) == 0 &&
           rendered.find("discovery_mode = aggressive") != std::string::npos &&
           rendered.find("max_dollars = 4000000") != std::string::npos &&
           rendered.find("; safe: boolean words only") != std::string::npos,
           "rendering migrated config values damaged the documentation or defaults");
    const auto config_folder = std::filesystem::current_path() / "build/native/own-config-test";
    std::filesystem::create_directories(config_folder);
    const auto canonical = config_folder / "UniversalSettings.ini";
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
    { std::ofstream file(canonical); file << "[settings]\ndiscover_vise_menu = true\ncontroller_coarse = true\nmax_dollars = 2000000\n"; }
    { std::ofstream file(legacy); file << "[settings]\ndiscover_vise_menu=false\ncontroller_coarse=false\ncontroller_step_toggle=true\nmax_dollars=4000000\n"; }
    own_values = {};
    expect(universal::config::load(canonical, own_values, legacy) && !own_values.discovery && !own_values.controller &&
           own_values.max_dollars == 4000000 && ini::read(canonical, merged) &&
           merged.find("controller_step_toggle") == std::string::npos &&
           merged.find(universal::config::migration_marker) != std::string::npos,
           "a pre-generated default config blocked legacy migration");
    { std::ofstream file(canonical); file << "[settings]\ndiscover_vise_menu = true\ncontroller_coarse = true\nmax_dollars = 2000000\n"
        << universal::config::migration_marker << "\n"; }
    own_values = {};
    expect(universal::config::load(canonical, own_values, legacy) && own_values.discovery && own_values.controller &&
           own_values.max_dollars == 2000000, "legacy settings overrode a later explicit reset");
    const auto lowercase = config_folder / "universal_settings.ini";
    { std::ofstream file(lowercase); file << "[settings]\ndiscover_vise_menu=false\n"; }
    { std::ofstream file(canonical); file << "[settings]\ndiscover_vise_menu=true\ncontroller_coarse=true\nmax_dollars=2000000\n"; }
    own_values = {};
    expect(universal::config::load(canonical, own_values, lowercase) && !own_values.discovery,
           "the previous lowercase config was not migrated to UniversalSettings.ini");
    const std::string original = "[settings]\r\ndiscover_vise_menu=true\r\ncontroller_coarse=true\r\n"
        "controller_step_toggle=false\r\ndiscovery_mode=default\r\nmax_dollars=2000000\r\n\r\n[mod]\r\nid=custom\r\nname=Custom\r\n";
    { std::ofstream file(canonical, std::ios::binary); file << "\xEF\xBB\xBF" << original; }
    expect(universal::config::load(canonical, own_values) && ini::read(canonical, merged) &&
           merged.rfind("\xEF\xBB\xBF", 0) == 0 && merged.find("[mod]\r\nid=custom\r\nname=Custom\r\n") != std::string::npos &&
           merged.find("discover_vise_menu=true\r\n") != std::string::npos &&
           merged.find("; safe: boolean words only; default: also 1/0 when adjacent comments identify both states.\r\n; aggressive: also boolean-looking 1/0 keys and numeric ranges in comments (or percent values).\r\n; Explicit adapters win; discover=0 opts a mod out. Default: default.\r\ndiscovery_mode=default\r\n") != std::string::npos &&
           merged.find("\r\n; Example custom adapter:\r\n") != std::string::npos,
           "adding config documentation damaged a custom adapter, BOM or CRLF line endings");
    expect(universal::config::load(canonical, own_values) && ini::read(canonical, merged) &&
           merged.find(universal::config::documentation_marker) == merged.rfind(universal::config::documentation_marker) &&
           merged.find(universal::config::example_marker) == merged.rfind(universal::config::example_marker),
           "config documentation or the example was duplicated on reload");
    { std::ofstream file(canonical, std::ios::binary); file << "[settings]\n"
        "; Paired (fine) rows stay fixed. Default: true.\ncontroller_coarse=true\n"
        "; My custom note\ncontroller_step_toggle=false\n"; }
    expect(universal::config::load(canonical, own_values) && ini::read(canonical, merged) &&
           merged.find("stay fixed") == std::string::npos && merged.find("keep their fine step") != std::string::npos &&
           merged.find("; My custom note") != std::string::npos && merged.find("controller_step_toggle=false") != std::string::npos,
           "config documentation was not replaced without removing custom notes or an obsolete key");
    { std::ofstream file(canonical, std::ios::binary); file <<
        "; Universal Settings configuration\n; Location: <runner>/plugins/UniversalSettings.ini (beside UniversalSettings.asi).\n"
        "; discover_vise_menu = true/false (default: true)\n; controller_coarse = true/false (default: true)\n"
        "; My custom note\n\n[settings]\ndiscover_vise_menu=true\ncontroller_coarse=true\n"; }
    expect(universal::config::load(canonical, own_values) && ini::read(canonical, merged) &&
           merged.find("; discover_vise_menu = true/false (default: true)") == std::string::npos &&
           merged.find("; controller_coarse = true/false (default: true)") == std::string::npos &&
           merged.find("; My custom note") != std::string::npos &&
           merged.find("; Disable the pipe itself in VISE Menu > Settings > Key Bindings. Default: true.\ndiscover_vise_menu=true") != std::string::npos,
           "legacy top-level documentation was not moved beside settings without removing custom notes");
    std::filesystem::remove(canonical);
    { std::ofstream file(legacy); file << "[settings]\ndiscover_vise_menu=false\ncontroller_coarse=false\n"
        "discovery_mode=aggressive\nmax_dollars=4000000\n"; }
    own_values = {};
    expect(universal::config::load(canonical, own_values, legacy) && !own_values.discovery && !own_values.controller &&
           own_values.discovery_mode == ini::Discovery::aggressive && own_values.max_dollars == 4000000 &&
           ini::read(canonical, merged) && merged.find("discovery_mode = aggressive") != std::string::npos &&
           merged.find("max_dollars = 4000000") != std::string::npos &&
           merged.find(universal::config::documentation_marker) == 0 &&
           merged.find(universal::config::example_marker) != std::string::npos &&
           merged.find(universal::config::migration_marker) != std::string::npos,
           "a generated config did not retain migrated values and documentation");
    std::filesystem::remove(canonical);
    std::filesystem::remove(legacy);
    std::filesystem::remove(lowercase);
    std::filesystem::remove(config_folder);
    expect(ini::valid_reload_plugin("safe.asi") && !ini::valid_reload_plugin("vise-luau.asi") &&
           !ini::valid_reload_plugin("UniversalSettings.asi") && !ini::valid_reload_plugin("universal_settings_bridge.asi") &&
           !ini::valid_reload_plugin("../other.asi") &&
           !ini::valid_reload_plugin("") && reload_native("safe.asi") && !reload_native("bad.asi"),
           "native reload was not limited to an explicit safe filename");
    expect(ini::valid_reload_event("sample:reload") && !ini::valid_reload_event("universal_settings:reload") &&
           !ini::valid_reload_event("bad event"), "invalid reload events were accepted");
    const auto reload_manifest = ini::parse_manifest("[mod]\nid=sample\nrequires={dir}/safe.asi\nreload_plugin=1\nreload_event=sample:reload\n[switch]\nkey=x\n")[0];
    expect(reload_manifest.reload_plugin == "safe.asi" && reload_manifest.reload_event == "sample:reload",
           "the explicit reload target or event was not parsed");
    const auto menu_manifest = ini::parse_manifest("[mod]\nid=sample\nmenu_event=sample:menu\n[switch]\nkey=x\n")[0];
    expect(menu_manifest.menu_event == "sample:menu" && ini::registration(menu_manifest, {}, 1, 1).find("\"menu_event\":\"sample:menu\"") != std::string::npos,
           "a custom adapter's menu event was not published");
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
    expect(setting("better-partner", "prompts").preset == "1" &&
           setting("better-partner", "debug_level").options.size() == 3 &&
           ini::shown(setting("better-partner", "debug_level"), "2") == "2" &&
           ini::shown(setting("better-partner", "wheel_icon_style"), "default") == "Fork atlas" &&
           builtins.at("better-partner").menu_pages[0] == "ext_better_partner" &&
           setting("better-partner", "raise_vise_source_limit").restart == true,
           "Better Partner settings or current numeric debug aliases were lost");
    expect(setting("lively-npcs", "people").options.size() == 6 &&
           setting("lively-npcs", "frames").options.size() == 5 &&
           ini::shown(setting("lively-npcs", "temper"), "mixed") == "Mixed" &&
           ini::shown(setting("lively-npcs", "gun"), "brutal") == "Brutal" &&
           builtins.at("lively-npcs").menu_pages[0] == "ext_lively_npcs" &&
           builtins.at("lively-npcs").live == "watch",
           "Lively NPCs' documented choices or live watcher were lost");
    expect(setting("trunk_plus", "MGAmmo").max == 9999 && setting("trunk_plus", "MGAmmo").if_present &&
           ini::shown(setting("trunk_plus", "MGAmmo"), "0") == "0" &&
           setting("vi_ammo_capacity", "in_game_menu").restart == true &&
           setting("vi_ammo_capacity", "in_game_menu").if_present,
           "Trunk Plus or VI Ammo Capacity's new settings were lost");
    expect(setting("better_exhaust_flames", "day_flame").preset == "0.6" &&
           setting("better_exhaust_flames", "day_flame").max == 1 &&
           setting("better_exhaust_flames", "toggle_key").if_present &&
           builtins.at("better_exhaust_flames").live == "watch" &&
           setting("vise-tweaks", "startup_skip").preset == "1" &&
           builtins.at("vise-tweaks").restart,
           "Better Exhaust Flames or ViseTweaks controls were lost");
    expect(setting("steam-controller-plus", "CrashBoost").help.find("~n~Never weakens native rumble.") != std::string::npos &&
           setting("steam-controller-plus", "R4").help.find("live") == std::string::npos &&
           setting("gps_arrows", "KeepDistance").help.find("~n~An empty original value") != std::string::npos &&
           setting("x3_gps", "minimap_zoom").help.find("~n~Higher: closer. Lower: more of the map.") != std::string::npos &&
           setting("native_quit", "language").help.empty() &&
           setting("gta6_custom_radio", "show_custom").help.find("Multiple stations") != std::string::npos &&
           setting("lively-npcs", "frames").help.find("90%") != std::string::npos &&
           setting("vise-gunstats", "loss_per_m").help.find("~n~Only increases remaining damage") != std::string::npos,
           "reviewed help lost verified details, native line breaks, or a removed live note");
    expect(builtins.at("honest-races").restart && setting("honest-races", "max_speed").min == 0.3 &&
           setting("honest-races", "max_speed").max == 2 && setting("honest-races", "game_speed_changes").preset == "0" &&
           builtins.at("x3_inferno").live == "watch" && builtins.at("x3_inferno").create &&
           setting("x3_inferno", "duration").max == 600 &&
           setting("x3_inferno", "smoke_time").max == 1000 &&
           builtins.at("immersive_clothing").live == "watch" && builtins.at("immersive_clothing").create &&
           setting("immersive_clothing", "threads").restart &&
           setting("immersive_clothing", "iterations").max == 30 && setting("immersive_clothing", "budget").min == 0.05,
           "Reddit-list mod settings or their verified limits were lost");
    expect(builtins.at("vise-caliber").restart && setting("vise-caliber", "strength").max == 1 &&
           builtins.at("vise-gunstats").restart && setting("vise-gunstats", "Deever Tech DSG").min == 2 &&
           setting("vise-gunstats", "Deever Tech DSG").if_present &&
           setting("vise-lethal", "your_bullets").min == 0.1 &&
           setting("vise-lethal", "enemy_bullets").max == 1000 &&
           builtins.at("vise-vests").restart && setting("vise-vests", "strength").max == 2 &&
           builtins.at("vise-wounds").restart && setting("vise-wounds", "retreat").preset == "0.65",
           "Realistic Guns adapters lost their settings or valid ranges");
    expect(ini::shown(setting("side_mission_markers", "side_style"), "0x1234") == "0x1234" &&
           ini::shown(setting("side_mission_markers", "side_style"), "safehouse") == "Safehouse" &&
           builtins.at("side_mission_markers").create && builtins.at("under_cover_carry").create &&
           builtins.at("under_cover_carry").restart && ini::shown(setting("under_cover_carry", "GunLimit"), "list") == "Selected categories" &&
           setting("special-weapons-buyable", "carry").max == 10,
           "Reddit-list choices or special weapon limits were lost");
    const auto& special = builtins.at("special-weapons-buyable");
    const auto special_rows = ini::rows(special, "[coil_shocker]\nenabled=0\nprice=450\n[flare_gun]\nenabled=1\n"
        "[max_ammo]\nenabled=1\n[rubber_pistol_ammo]\nenabled=0\n");
    expect(special.restart && !special.discover && special_rows.size() == 14 &&
           std::any_of(special_rows.begin(), special_rows.end(), [](const auto& row) {
               return row.item->section == "coil_shocker" && row.item->key == "enabled" && row.value == "false";
           }) &&
           std::any_of(special_rows.begin(), special_rows.end(), [](const auto& row) {
               return row.item->section == "max_ammo" && row.item->key == "enabled" && row.value == "true";
           }), "Special Weapons Buyable repeated sections or optional ammo were not read");
    const auto& gunstats = builtins.at("vise-gunstats");
    const auto gunstats_rows = ini::rows(gunstats, "enabled=1\n[spread]\nDuke 556=stock\n[aim_error]\nDuke 556=0.03\n"
        "[burst]\nDeever Tech DSG=2\n[pellet_spread]\nFortune & Son Moreland 850=0.0175\n");
    expect(gunstats_rows.size() == 5 && std::none_of(gunstats_rows.begin(), gunstats_rows.end(), [](const auto& row) {
               return row.item->section == "spread" && row.item->key == "Duke 556";
           }), "Gun Stats exposed or overwrote a stock sentinel");
    const auto& wounds = builtins.at("vise-wounds");
    const auto wounds_rows = ini::rows(wounds, "local SETTINGS = {\n  enabled = false,\n  retreat = 0.25,\n}\n");
    expect(wounds_rows.size() == 2 && std::any_of(wounds_rows.begin(), wounds_rows.end(), [](const auto& row) {
               return row.item->key == "retreat" && row.value == "0.25";
           }), "Realistic Wounds did not read its original Luau settings");
    const auto& steam = builtins.at("steam-controller-plus");
    expect(steam.name == "SteamControllerPlus" && steam.live == "watch" && steam.create && !steam.discover &&
           steam.switches.size() == 8 && setting("steam-controller-plus", "GeneralGain").max == 300 &&
           setting("steam-controller-plus", "CrashBoost").max == 100 &&
           setting("steam-controller-plus", "CrashMinDamage").preset == "3" &&
           setting("steam-controller-plus", "CrashMinSpeedDrop").preset == "8",
           "SteamControllerPlus haptic settings or live detection were lost");
    const auto steam_rows = ini::rows(steam, "[Haptics]\nGeneralGain=80\nCrashBoost=0\nCrashMinDamage=3\nCrashMinSpeedDrop=8\n"
        "[RearButtons]\nR4=Focus\nL4=Horn\nR5=None\nL5=Phone\n");
    const auto steam_registration = ini::registration(steam, steam_rows, 1, 1);
    expect(steam_rows.size() == 8 && steam_registration.find("\"value\":\"Focus\"") != std::string::npos &&
           steam_registration.find("\"value\":\"None\"") != std::string::npos &&
           steam_registration.find("\"default\":\"None\"") != std::string::npos &&
           steam_registration.find("\"value\":0") != std::string::npos &&
           ini::shown(setting("steam-controller-plus", "L4"), "Horn") == "Horn" &&
           ini::written(setting("steam-controller-plus", "L4"), "Horn", "Nitrous") == "Nitrous" &&
           ini::written(setting("steam-controller-plus", "L4"), "Horn", "Headlights") == "Headlights",
           "SteamControllerPlus paddle actions or numeric defaults were not discovered");
    expect(ini::rows(steam, "[Haptics]\nCrashBoost=200\n").size() == 7 &&
           ini::written(setting("steam-controller-plus", "CrashBoost"), "200", "50") == "50",
           "an unsupported legacy crash boost was exposed or a valid change was rejected");
    expect(setting("native_quit", "skip_confirmation").preset == "1" &&
           setting("native_quit", "save_before_quit").preset == "0" &&
           setting("native_quit", "language").restart == false, "Native Quit defaults or live language override are wrong");
    expect(setting("fair_races", "cheat_power").kind == ini::Kind::list &&
           ini::shown(setting("fair_races", "cheat_power"), "log") == "Log only" &&
           setting("fair_races", "velocity").options.size() == 2, "Fair Races' documented native states were lost");
    expect(setting("gps_arrows", "Source").options.size() == 2 && builtins.at("gps_arrows").create,
           "GPS Arrows' documented source or first-run config was lost");
    expect(setting("sprint_indoors", "PromptStyle").preset == "minimal" &&
           ini::shown(setting("sprint_indoors", "TravelFade"), "overlay") == "Overlay" &&
           ini::shown(setting("sprint_indoors", "FastTravelKey"), "J") == "J" &&
           ini::shown(setting("sprint_indoors", "FastTravelButton"), "DPAD_DOWN") == "D-pad Down" &&
           ini::shown(setting("sprint_indoors", "SettingsButtons"), "RB+RS") == "RB + R3" &&
           ini::shown(setting("sprint_indoors", "SettingsButtons"), "LB+RT") == "LB+RT",
           "Sprint Indoors' documented prompt or fade choices were lost");
    const auto sprint_rows = ini::rows(builtins.at("sprint_indoors"), "[SprintIndoorsHotelFastTravel]\nSettingsButtons=LB+RT\n");
    const auto sprint_registration = ini::registration(builtins.at("sprint_indoors"), sprint_rows, 1, 1);
    expect(sprint_registration.find("\"LB+RT\"") != std::string::npos &&
           ini::written(setting("sprint_indoors", "SettingsButtons"), "LB+RT", "LB+RT") == "LB+RT",
           "a custom Sprint Indoors button combination was not retained in native choices");
    const auto sprint_batches = ini::batch_ranges(sprint_rows);
    expect(sprint_batches.size() > 1 && sprint_batches.front().first == 0 && sprint_batches.back().second == sprint_rows.size(),
           "large Sprint Indoors key lists were not split into safe registration batches");
    expect(setting("sprint_indoors", "FastTravelKey").binding && setting("sprint_indoors", "SettingsButtons").binding &&
           ini::written(setting("sprint_indoors", "ToggleKey"), "J", "None") == "none",
           "Sprint Indoors key bindings did not support their documented unbound state");
    expect(setting("gta6_custom_radio", "controls_preset").options.size() == 5 &&
           ini::shown(setting("gta6_custom_radio", "mode"), "radio_off") == "When the game radio is off" &&
           ini::shown(setting("gta6_custom_radio", "youtube_preload"), "songs") == "Number of songs" &&
           setting("gta6_custom_radio", "show_custom").restart == false,
           "Custom Radio's documented controls, preload or live setting were lost");
    expect(builtins.at("gta6_custom_radio").pause_entries == std::vector<std::string>({"Custom Radio Settings"}),
           "Custom Radio's root pause entry alias was lost");
    expect(builtins.at("gta6_custom_radio").owns_pause_entry, "Custom Radio's direct native pause ownership was lost");
    expect(builtins.at("gta6_custom_radio").intended_version == "2.1.0" &&
           ini::shown(setting("gta6_custom_radio", "language"), "zh-CN") == "Simplified Chinese" &&
           setting("gta6_custom_radio", "language").restart == true && setting("gta6_custom_radio", "language").if_present,
           "Custom Radio 2.1 interface language compatibility was lost");
    expect(setting("vice_garage", "cars go to").preset == "lots first" &&
           ini::shown(setting("vice_garage", "cars"), "nose in") == "Nose in" &&
           setting("vice_garage_boats", "registering").suffix == "%" &&
           ini::shown(setting("vice_garage_boats", "registering"), "100%") == "100",
           "ViceGarage's documented parking or boat fee values were lost");
    expect(builtins.at("vice_garage").intended_version == "0.6.1" && builtins.at("vice_garage_boats").intended_version == "0.5.0" &&
           ini::shown(setting("vice_garage", "priority"), "5, 4, 3, 2") == "Pegassi Tower first" &&
           ini::shown(setting("vice_garage", "priority"), "4, 2, 5, 3") == "4, 2, 5, 3" &&
           ini::written(setting("vice_garage", "priority"), "4, 2, 5, 3", "4, 2, 5, 3") == "4, 2, 5, 3" &&
           setting("vice_garage", "price home 2").dollar_cap == 10000000 &&
           setting("vice_garage_boats", "price home 2").dollar_cap == 10000000,
           "ViceGarage 0.6.1/Boats 0.5.0 priority or documented price ceilings were lost");
    expect(setting("panda_mart", "drawn_home_whole_floors").kind == ini::Kind::toggle &&
           setting("panda_mart", "pandamed_platinum").preset == "500000" &&
           setting("that_rv_life", "door_side").preset == "right" &&
           setting("that_rv_life", "ball_walk_dribble").preset == "1",
           "PandaMart or That RV Life defaults were lost");
    expect(!builtins.at("panda_mart").discover, "PandaMart's large catalog must not crowd out its explicit settings");
    const auto& panda = builtins.at("panda_mart");
    expect(panda.intended_version == "9.0.2" && panda.live == "watch" && !panda.restart &&
           !setting("panda_mart", "unsold_vehicle").restart.value_or(panda.restart) &&
           setting("panda_mart", "homes").restart == true && setting("panda_mart", "homes").if_present &&
           setting("panda_mart", "arms_dealer").restart == true && setting("panda_mart", "arms_dealer").if_present &&
           setting("panda_mart", "empire").help.find("owned business") != std::string::npos &&
           setting("panda_mart", "furniture").help.find("Requires homes") != std::string::npos,
           "PandaMart 9 feature restart behavior or dependencies were lost");
    size_t panda_features = 0;
    for (const auto& item : panda.switches) if (item.section == "features") {
        ++panda_features;
        expect(item.kind == ini::Kind::toggle && item.restart == true && item.if_present && item.preset == "1",
               "a PandaMart feature was not a restart-only, backward-compatible switch");
    }
    expect(panda_features == 13 && setting("panda_mart", "sleep_hours").min == 1 &&
           setting("panda_mart", "sleep_hours").max == 23 && setting("panda_mart", "meal_minutes").max == 240 &&
           setting("panda_mart", "workout_stamina_gain").max == 20 &&
           setting("panda_mart", "workout_stamina_gain").format.empty() &&
           setting("panda_mart", "drawn_home_light_marble").max == 1000 &&
           setting("panda_mart", "drawn_home_light_marble").format.empty() &&
           setting("panda_mart", "night_safe_wait_days").min_from == "businesses.takings_wait_days" &&
           setting("panda_mart", "cruise_ship").preset == "15000000" &&
           setting("panda_mart", "cruise_ship").format == "dollars",
           "PandaMart 9 home, business or cruise settings lost their types or limits");
    const auto panda_rows = ini::rows(builtins.at("panda_mart"), "[vehicles]\nunsold_vehicle=5400\n");
    expect(!panda_rows.empty() && panda_rows[0].item->key == "unsold_vehicle" &&
           std::none_of(panda_rows.begin(), panda_rows.end(), [](const auto& row) {
               return row.item->section == "features" || row.item->section == "home_life";
           }),
           "PandaMart's explicit settings were hidden when supplemental discovery was disabled");
    const auto panda_nine = ini::rows(panda, "[features]\nhomes=0\nempire=1\nfurniture=0\n"
        "[home_life]\nsleep_hours=12\nmeal_minutes=30\nworkout_stamina_gain=3\n"
        "[homes]\ndrawn_home_light_marble=15\n[ business_upgrades ]\nnight_safe_wait_days=6\n"
        "[businesses]\ntakings_wait_days=5\n");
    const auto panda_row = [&](const std::string& section, const std::string& key) -> const ini::Row* {
        for (const auto& row : panda_nine) if (row.item->section == section && row.item->key == key) return &row;
        return nullptr;
    };
    expect(panda_row("features", "homes") && panda_row("features", "homes")->value == "false" &&
           panda_row("features", "empire") && panda_row("features", "empire")->value == "true" &&
           panda_row("home_life", "sleep_hours") && panda_row("home_life", "sleep_hours")->value == "12" &&
           panda_row("home_life", "workout_stamina_gain") && panda_row("home_life", "workout_stamina_gain")->value == "3" &&
           panda_row("homes", "drawn_home_light_marble") && panda_row("homes", "drawn_home_light_marble")->value == "15" &&
           panda_row("business_upgrades", "night_safe_wait_days") && panda_row("business_upgrades", "night_safe_wait_days")->min == 5,
           "PandaMart 9 staged-style config values or dependent retention were not read");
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
           setting("x3_gps", "find_kind").options.size() == 19 && builtins.at("x3_gps").category_tabs &&
           builtins.at("x3_gps").adapter_order && setting("x3_gps", "best_side").category == "Routes" &&
           setting("x3_gps", "arrows_size").category == "Style" && setting("x3_gps", "minimap_zoom").category == "Minimap",
           "x3GPS's documented defaults, ranges or live watcher were lost");
    const auto x3_config = "[x3gps]\nshortest_distance=0\narrows=0\nturn_signs=0\nturn_signals=1\nstops=0\nvoice=0\n";
    const auto x3_rows = ini::rows(builtins.at("x3_gps"), x3_config);
    const auto x3_registration = ini::registration(builtins.at("x3_gps"), x3_rows, 1, 1);
    expect(x3_registration.find("\"category_tabs\":true") != std::string::npos &&
           x3_registration.find("\"id\":\"x3gps.stops\",\"label\":\"Clicks add stops\",\"type\":\"enum\",\"default\":\"Every click\",\"value\":\"Off\"") != std::string::npos &&
           x3_registration.find("\"id\":\"x3gps.voice\",\"label\":\"Spoken directions\",\"type\":\"enum\",\"default\":\"Calm\",\"value\":\"Off\"") != std::string::npos,
           "x3GPS's deployed values were replaced with its documented defaults");
    expect(x3_rows.front().item->key == "ignore_one_way" && x3_rows.back().item->key == "minimap_north",
           "x3GPS rows did not follow the native menu order");
    expect(builtins.at("faster_startup").intended_version == "1.2.5" &&
           setting("faster_startup", "step_aside").if_present && setting("faster_startup", "skip_intro_film").if_present &&
           setting("faster_startup", "skip_controller_message").if_present && setting("faster_startup", "first_stick_counts").if_present,
           "new Faster Startup settings were not preserved without affecting older configs");
    expect(builtins.at("subtitles_plus").intended_version == "1.3.0" &&
           ini::shown(setting("subtitles_plus", "language"), "fr") == "French" &&
           ini::shown(setting("subtitles_plus", "language"), "pt") == "Portuguese (Brazil)" &&
           ini::shown(setting("subtitles_plus", "foreign_languages"), "original") == "Original only" &&
           setting("subtitles_plus", "other_radios").preset == "1" && setting("subtitles_plus", "radio_distance").preset == "8" &&
           !setting("subtitles_plus", "other_radios").if_present && !setting("subtitles_plus", "radio_distance").if_present &&
           builtins.at("subtitles_plus").live == "watch" && !builtins.at("subtitles_plus").restart &&
           builtins.at("subtitles_plus").menu_pages == std::vector<std::string>({"ext_subtitlesplus", "ext_subtitles-plus"}) &&
           setting("subtitles_plus", "tv_distance").min == 1 && setting("subtitles_plus", "tv_cutoff").max == 200 &&
           setting("subtitles_plus", "delay_ms").min == -5000 && setting("subtitles_plus", "delay_ms").step == 100 &&
           setting("subtitles_plus", "size").if_present && setting("subtitles_plus", "check_for_updates").if_present,
           "Subtitles Plus 1.3 settings, ranges, live watcher or menu aliases were lost");
    expect(builtins.at("fluid_smoke_dynamics").intended_version == "4.1.15" &&
           setting("fluid_smoke_dynamics", "SunAndMoon").if_present &&
           setting("fluid_smoke_dynamics", "SunShaftFade").preset == "0.5" &&
           setting("fluid_smoke_dynamics", "GameLamps").preset == "0" &&
           setting("fluid_smoke_dynamics", "FindWallsAndCeilings").preset == "1" &&
           setting("fluid_smoke_dynamics", "SandDustWeight").preset == "1" &&
           setting("fluid_smoke_dynamics", "SandColor").preset == "3" &&
           setting("fluid_smoke_dynamics", "SnowSprayAmount").preset == "1" &&
           setting("fluid_smoke_dynamics", "SnowSprayThickness").preset == "0.9" &&
           setting("fluid_smoke_dynamics", "SnowSprayLinger").preset == "1" &&
           setting("fluid_smoke_dynamics", "GameLighting").if_present &&
           setting("fluid_smoke_dynamics", "LightBeamsOn").if_present,
           "Fluid Smoke Dynamics 4.1.15 settings or legacy key gating were lost");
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
    expect(universal::page::dollar_amount(5000) == "$5,000" &&
           universal::page::dollar_amount(250000) == "$250,000" &&
           universal::page::dollar_amount(3250000) == "$3,250,000" &&
           universal::page::dollar_amount(-5000) == "-$5,000",
           "full dollar amounts were not formatted for slider help");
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
           setting("vice_garage", "price home 2").dollar_cap == 10000000 &&
           ini::effective_cap(setting("vice_garage", "price home 2"), 2000000, 0) == 10000000,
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
           ini::default_coarse_step(ini::Kind::number, 0, 1, 0.05) == 0.2 &&
           ini::default_coarse_step(ini::Kind::integer, 0, 5, 1) == 2 &&
           ini::default_coarse_step(ini::Kind::integer, 0, 80, 5) == 15 &&
           ini::default_coarse_step(ini::Kind::integer, 1, 65535, 1) == 4000 &&
           ini::default_coarse_step(ini::Kind::integer, 0, 2000, 1) == 100 &&
           ini::default_coarse_step(ini::Kind::number, 0, 5, 0.01) == 0.25 &&
           ini::default_coarse_step(ini::Kind::number, 0, 1, 0.05, 0.01) == 0.05 &&
           ini::default_coarse_step(ini::Kind::number, 0, 1, 0.05, 0.25) == 0.25,
           "manual or automatic coarse slider steps were lost");
    for (const auto& [id, mod] : builtins) for (const auto& row : ini::rows(mod, std::string{})) {
        const auto& item = *row.item;
        if (item.invalid || (item.kind != ini::Kind::integer && item.kind != ini::Kind::number) ||
            item.format == "currency" || row.max <= row.min) continue;
        const auto requested = item.explicit_coarse_step ? item.coarse_step : 0;
        const auto coarse = ini::default_coarse_step(item.kind, row.min, row.max, item.step, requested);
        expect(coarse >= (row.max - row.min) * 0.05 - 1e-6,
               (id + "." + item.key + " has a coarse step below 5% of its effective range").c_str());
    }
    const auto course_alias = ini::parse_manifest("[mod]\nid=course\n[switch]\nkey=x\ntype=number\nmin=0\nmax=1\nstep=0.05\ncourse_step=0.2\n")[0];
    expect(course_alias.switches[0].coarse_step == 0.2 &&
           ini::registration(course_alias, ini::rows(course_alias, "x=0"), 1, 1).find("\"coarse_step\":0.2") != std::string::npos,
           "the course_step adapter alias was not normalized");
    const auto small_coarse = ini::parse_manifest("[mod]\nid=small\n[switch]\nkey=x\ntype=number\nmin=0\nmax=1\nstep=0.01\ncoarse_step=0.02\n")[0];
    expect(ini::registration(small_coarse, ini::rows(small_coarse, "x=0"), 1, 1).find("\"coarse_step\":0.05") != std::string::npos,
           "an explicit coarse step below 5% was not raised for registration");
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
    const auto parsed_dynamic = ini::config_lines(dynamic, "floor=3\namount=4\nconditional=0\n");
    expect(ini::rows(dynamic, parsed_dynamic).size() == dynamic_rows.size() &&
           ini::rows(dynamic, parsed_dynamic)[1].value == "4",
           "reusing parsed config lines changed dynamic settings");
    const auto capped = ini::parse_manifest("[mod]\nid=capped\n[switch]\nkey=cap\ntype=integer\nmin=1\nmax=65535\ndefault=9999\n"
        "[switch]\nkey=amount\ntype=integer\nmin=1\nmax=65535\nmax_from=cap\nstep=1\ndefault=300\n")[0];
    const auto capped_rows = ini::rows(capped, "cap=9999\namount=300\n");
    expect(ini::registration(capped, capped_rows, 1, 1).find("\"coarse_step\":500") != std::string::npos,
           "a dependent slider did not use 5% of its effective range for coarse adjustment");
    expect(ini::versions_match("4.1.7", "4.1.7.0") && ini::versions_match("1.0", "1.0.0") &&
           !ini::versions_match("4.1.7", "4.1.14.0") && ini::versions_match("", "4.1.14"),
           "adapter version matching did not normalize trailing zeros or detect mismatches");
    expect(builtins.at("fair_races").intended_version == "0.4.1" &&
           builtins.at("fluid_smoke_dynamics").intended_version == "4.1.15",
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
    const auto indexed = ini::lines("[First]\nShared=1\n[Second]\nshared=2\nUnique=3\n");
    const ini::LineIndex index(indexed);
    expect(index.find(item("", "SHARED")) == &indexed[1] && index.find(item("SECOND", "shared")) == &indexed[3] &&
           index.find(item("missing", "shared")) == nullptr && index.find(item("", "unique")) == &indexed[4],
           "indexed INI lookup did not preserve first occurrence or case-insensitive section matching");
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
    std::filesystem::create_directories(folder / "plugins" / "ogc-cloth");
    std::filesystem::create_directories(folder / "mods" / "UnderCoverCarry");
    std::filesystem::create_directories(folder / "scripts");
    put(folder / "plugins" / "ogc-cloth.asi", "");
    put(folder / "plugins" / "ogc-cloth" / "ogc-cloth.ini", "enabled = 1 ; keep\nbudget=0.3\n");
    put(folder / "mods" / "UnderCoverCarry.asi", "");
    put(folder / "mods" / "UnderCoverCarry" / "UnderCoverCarry.ini", "[Rules]\nGunLimit = size ; keep\n");
    put(folder / "mods" / "x3Inferno.dll", "");
    put(folder / "mods" / "SideMissionMarkers.asi", "");
    put(folder / "scripts" / "realistic_vests.luau", "local SETTINGS = {\n enabled = true, -- keep\n}\n");
    const auto cloth_path = ini::locate(builtins.at("immersive_clothing"), folder);
    const auto carry_path = ini::locate(builtins.at("under_cover_carry"), folder);
    const auto vests_path = ini::locate(builtins.at("vise-vests"), folder);
    const auto inferno_path = ini::locate(builtins.at("x3_inferno"), folder);
    const auto side_path = ini::locate(builtins.at("side_mission_markers"), folder);
    expect(cloth_path && *cloth_path == folder / "plugins" / "ogc-cloth" / "ogc-cloth.ini" &&
           carry_path && *carry_path == folder / "mods" / "UnderCoverCarry" / "UnderCoverCarry.ini" &&
           vests_path && *vests_path == folder / "scripts" / "realistic_vests.luau" &&
           inferno_path && *inferno_path == folder / "mods" / "x3inferno.ini" && !ini::file_exists(*inferno_path) &&
           side_path && *side_path == folder / "mods" / "SideMissionMarkers.ini" && !ini::file_exists(*side_path),
           "Reddit-list adapters did not locate their documented nested paths");
    expect(ini::write(*cloth_path, setting("immersive_clothing", "budget"), "0.5") &&
           ini::write(*carry_path, setting("under_cover_carry", "GunLimit"), "Any long gun") &&
           ini::write(*vests_path, setting("vise-vests", "enabled"), "false"), "Reddit-list configs were not editable");
    std::string cloth_text, carry_text, vests_text;
    expect(ini::read(*cloth_path, cloth_text) && cloth_text == "enabled = 1 ; keep\nbudget=0.50\n" &&
           ini::read(*carry_path, carry_text) && carry_text == "[Rules]\nGunLimit = none ; keep\n" &&
           ini::read(*vests_path, vests_text) && vests_text.find("enabled = false, -- keep") != std::string::npos,
           "Reddit-list edits changed comments or unrelated settings");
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

    auto bindings = ini::parse_manifest("[mod]\nid=bindings\nname=Bindings\n"
        "[switch]\nsection=Controls\nkey=Hotkey\nlabel=Hotkey\ntype=list\noptions=keys\nbinding_block=blocked\ndefault=J\n"
        "[switch]\nsection=Controls\nkey=Empty\nlabel=Empty\ntype=list\nbinding=1\nbinding_unset=\noption=K|K\ndefault=K\n"
        "[switch]\nsection=Controls\nkey=Versioned\nlabel=Versioned\ntype=list\nbinding=1\nif_present=1\noption=J|J\ndefault=J\n")[0];
    const auto binding_text = "[Controls]\r\nOther = keep ; untouched\r\n";
    const auto binding_rows = ini::rows(bindings, binding_text);
    expect(binding_rows.size() == 2 && binding_rows[0].missing && binding_rows[0].value == ini::missing_binding &&
           binding_rows[0].help.find("Restore Default") != std::string::npos && binding_rows[1].missing,
           "missing bindings were not distinguished from defaults or if_present was ignored");
    const auto binding_registration = ini::registration(bindings, binding_rows, 1, 1);
    expect(binding_registration.find("\"value\":\"Missing (restore default)\"") != std::string::npos &&
           binding_registration.find("\"default\":\"J\"") != std::string::npos &&
           binding_registration.find("\"Blocked\"") != std::string::npos && binding_registration.find("\"Unbound\"") != std::string::npos,
           "missing, default, unset or blocked binding choices were not published");
    expect(!ini::written(bindings.switches[0], "", ini::missing_binding) &&
           ini::written(bindings.switches[0], "", "Blocked") == "blocked" &&
           ini::written(bindings.switches[1], "K", "Unbound") == "",
           "binding sentinels were written or explicit unset/blocked tokens were lost");
    put(folder / "bindings.ini", binding_text);
    expect(ini::write(folder / "bindings.ini", bindings.switches[0], "J") &&
           ini::read(folder / "bindings.ini", typed_text) &&
           typed_text == "[Controls]\r\nOther = keep ; untouched\r\nHotkey = J\r\n",
           "restoring a missing binding changed unrelated config or used the wrong section");
    expect(ini::write(folder / "bindings.ini", bindings.switches[0], "Blocked") &&
           ini::write(folder / "bindings.ini", bindings.switches[1], "Unbound") &&
           ini::read(folder / "bindings.ini", typed_text) &&
           typed_text.find("Hotkey = blocked\r\n") != std::string::npos &&
           typed_text.find("Empty = \r\n") != std::string::npos &&
           typed_text.find("Other = keep ; untouched\r\n") != std::string::npos,
           "unsetting or blocking a binding did not preserve unrelated config");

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
    const auto syntax = ini::lines("[A]\n\"Quoted Key\" = yes\nURL = https://example.test/#frag\nEnabled=true#inline\nCount=4#number\n");
    const auto quoted_key = item("A", "Quoted Key");
    expect(ini::find(syntax, quoted_key) && ini::find(syntax, item("A", "URL"))->value == "https://example.test/#frag" &&
           ini::find(syntax, item("A", "Enabled"))->value == "true" &&
           ini::find(syntax, item("A", "Enabled"))->comment == "inline" &&
           ini::find(syntax, item("A", "Count"))->value == "4",
           "quoted keys or embedded comment markers were parsed incorrectly");
    const auto boolean_comments = ini::lines("[A]\n; 1 = on, 0 = off\nFlag=1\n; 1 enables, 0 disables\nOther=0\n; 0 to 99\nAmount=1\n");
    expect(ini::boolean_hint(boolean_comments[2]) == true && ini::boolean_hint(boolean_comments[4]) == false &&
           !ini::boolean_hint(boolean_comments[6]), "numeric switches were guessed without both documented states");
    const auto inverted = ini::lines("[A]\n; 1 = disabled, 0 = enabled\nFlag=1\n");
    expect(ini::boolean_hint(inverted[2]) == false && ini::boolean_states(inverted[2])->one == false &&
           ini::boolean_states(inverted[2])->zero == true, "an inverted numeric boolean mapping was not recognized");
    auto inverted_mod = ini::parse_manifest("[mod]\nid=inverted\nname=Inverted\nfile={dir}/inverse.ini\n"
        "[switch]\nkey=Known\nlabel=Known\n")[0];
    expect(ini::discover_settings(inverted_mod, "[A]\n; 1 = disabled, 0 = enabled\n; Default: 0\nFlag=1\n") &&
           inverted_mod.switches.size() == 2 && inverted_mod.switches[1].preset == "0" &&
           ini::shown(inverted_mod.switches[1], inverted_mod.switches[1].preset) == "true",
           "an inverted numeric boolean lost its documented default");
    const auto script = ini::script_lines("--!strict\n-- local SETTINGS = { Fake = true }\n"
        "local SETTINGS = { Inline = true, [\"Quoted Key\"] = false, Nested = { text = \"}\" },\n"
        "Mode = \"fast\", -- explanation\nNext = false\n}\n");
    expect(script.size() == 4 && script[0].key == "Inline" && script[1].key == "Quoted Key" &&
           script[2].key == "Mode" && script[2].value == "fast" && script[2].quoted &&
           script[2].comment == "explanation" && script[3].key == "Next" && script[3].value == "false",
           "Luau settings parsing confused comments, strings, nested tables or inline assignments");
    const auto script_metadata = ini::script_lines("local SETTINGS = {\n-- Label: Friendly\n-- Default: false\nEnabled=true,\n}\n");
    expect(script_metadata.size() == 1 && ini::metadata(script_metadata[0]).label == "Friendly" &&
           ini::metadata(script_metadata[0]).preset == "false", "adjacent Luau setting comments were not parsed");
    const auto punctuated = ini::lines("; Default: true.\nEnabled=false\n; Default is 0 (disabled)\nOther=1\n");
    expect(ini::metadata(punctuated[1]).preset == "true" && ini::metadata(punctuated[3]).preset == "0",
           "documented defaults with punctuation or explanations were not normalized");
    const auto long_comment = ini::lines("; " + std::string(250, 'a') + "\nAmount=1\n");
    const auto bounded = ini::metadata(long_comment[1]);
    expect(bounded.help.size() == 250, "long config comments were not kept for registration");
    auto long_mod = ini::parse_manifest("[mod]\nid=long\nname=Long\n"
        "[switch]\nkey=Amount\nlabel=Amount\ntype=integer\nmin=0\nmax=100\nstep=1\ndefault=1\n")[0];
    const auto long_rows = ini::rows(long_mod, "; " + std::string(300, 'a') + "\nAmount=1\n");
    expect(long_rows[0].help.size() == 256 &&
           ini::registration(long_mod, long_rows, 1, 1).find("\"description\":\"" + std::string(256, 'a') + "\"") != std::string::npos,
           "overlong config help was not capped for registry validation");
    const auto script_comment = ini::script_lines("local SETTINGS={\nEnabled=true -- keep this\n}\n");
    expect(script_comment.size() == 1 && script_comment[0].value == "true" && script_comment[0].comment == "keep this",
           "a Luau inline comment was included in a setting value");
    const auto script_list = ini::parse_manifest("[mod]\nid=script_list\nfile=scripts/list.luau\n"
        "[switch]\nsection=SETTINGS\nkey=Mode\nlabel=Mode\ntype=list\noption=fast|Fast\noption=slow|Slow\ndefault=fast\n")[0];
    put(folder / "script_list.luau", "local SETTINGS = { Mode = \"fast\", }\n");
    expect(ini::write(folder / "script_list.luau", script_list.switches[0], "Slow") &&
           ini::read(folder / "script_list.luau", typed_text) && typed_text == "local SETTINGS = { Mode = \"slow\", }\n",
           "a quoted Luau list value lost its quotes or surrounding script");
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
    expect(ini::discover_settings(supplemental_script, "local SETTINGS = {\nKnown = false,\nQuoted = \"true\",\n}\n") &&
           supplemental_script.switches.size() == 1 &&
           !ini::discover_settings(supplemental_script, "local SETTINGS = {\nKnown = false,\nQuoted = \"true\",\n}\n"),
           "a quoted Luau string was guessed to be a switch");
    auto tiers = ini::parse_manifest("[mod]\nid=tiers\nname=Tiers\nfile={dir}/tiers.ini\n"
        "[switch]\nkey=Known\nlabel=Known\n")[0];
    const std::string tier_text = "[General]\nWord=true\n; 1 = on, 0 = off\nFlag=1\nEnabled=1\n"
        "; range 0 to 100; step=5\nAmount=25\nPercent=50%\nPlain=1\n";
    expect(ini::discover_settings(tiers, tier_text, ini::Discovery::safe) && tiers.switches.size() == 2,
           "safe discovery inferred more than boolean words");
    expect(ini::discover_settings(tiers, tier_text, ini::Discovery::standard) && tiers.switches.size() == 3,
           "default discovery did not preserve documented numeric switches");
    expect(ini::discover_settings(tiers, tier_text, ini::Discovery::aggressive) && tiers.switches.size() == 6,
           "aggressive discovery did not infer boolean keys and documented numeric ranges");
    const auto tier_rows = ini::rows(tiers, tier_text);
    const auto tier = [&](const char* key) -> const ini::Switch& {
        for (const auto& row : tier_rows) if (row.item->key == key) return *row.item;
        expect(false, "an inferred tier setting was missing");
        return tiers.switches.front();
    };
    expect(tier("Amount").kind == ini::Kind::integer && tier("Amount").min == 0 && tier("Amount").max == 100 &&
           tier("Amount").step == 5 && tier("Percent").min == 0 && tier("Percent").max == 100 &&
           tier("Percent").suffix == "%" && tier("Enabled").kind == ini::Kind::toggle,
           "aggressive config ranges, steps or boolean naming were misinterpreted");
    expect(ini::discover_settings(tiers, tier_text, ini::Discovery::safe) && tiers.switches.size() == 2,
           "switching back to safe discovery retained aggressive settings");
    const auto ranges = ini::lines("; min=-10 max=10\nA=0\n; 0..100\nB=50\n; 0-100\nC=25\n");
    expect(ini::numeric_range(ranges[1]) == std::pair{-10.0, 10.0} &&
           ini::numeric_range(ranges[3]) == std::pair{0.0, 100.0} &&
           ini::numeric_range(ranges[5]) == std::pair{0.0, 100.0},
           "documented numeric range forms were not recognized");

    auto mods = ini::parse_manifest("[mod]\nid=demo\nname=Demo\nfile={dir}/demo.ini\nrequires={dir}/demo.asi\n[switch]\nsection=A\nkey=Enabled\nlabel=On\n");
    expect(mods.size() == 1 && mods[0].switches[0].id == "A.Enabled", "manifest parsing failed");
    expect(!ini::locate(mods[0], folder), "a mod without its plugin was accepted");
    put(folder / "mods" / "demo.asi", "");
    expect(ini::locate(mods[0], folder) == folder / "mods/demo.ini", "an installed mod was not found");
    put(folder / "plugins" / "demo.ini", "wrong=true\n");
    put(folder / "mods" / "demo.ini", "correct=true\n");
    expect(ini::locate(mods[0], folder) == folder / "mods/demo.ini",
           "a stale config in plugins overrode the config beside the installed mod");
    auto subtitles = builtins.at("subtitles_plus");
    put(folder / "plugins" / "SubtitlesPlus.asi", "");
    put(folder / "plugins" / "SubtitlesPlus.ini", "language=pt\n");
    std::filesystem::create_directories(folder / "plugins" / "SubtitlesPlus");
    put(folder / "plugins" / "SubtitlesPlus" / "SubtitlesPlus.ini", "language=fr\n");
    expect(ini::locate(subtitles, folder) == folder / "plugins/SubtitlesPlus.ini",
           "Subtitles Plus did not prefer its documented config beside the plugin");
    std::filesystem::remove(folder / "plugins" / "SubtitlesPlus.ini");
    expect(ini::locate(subtitles, folder) == folder / "plugins/SubtitlesPlus/SubtitlesPlus.ini",
           "Subtitles Plus did not fall back to its original subfolder config");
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
    put(folder / "plugins" / "unknown.ini", "[general]\nsetting=true\n; 1 = on, 0 = off\nFlag=1\n; from 0 to 99\nAmount=1\n");
    put(folder / "plugins" / "inverse.asi", "");
    put(folder / "plugins" / "inverse.ini", "[general]\n; 1 = disabled, 0 = enabled\nFlag=1\n");
    std::filesystem::create_directories(folder / "scripts");
    put(folder / "scripts" / "scripted.luau", "local x = true\n");
    put(folder / "scripts" / "scripted.ini", "[general]\nsetting=true\n");
    std::filesystem::create_directories(folder / "packages" / "demo" / "plugins");
    std::filesystem::create_directories(folder / "packages" / "demo" / "scripts");
    put(folder / "packages" / "demo" / "plugins" / "PackageMod.asi", "");
    put(folder / "packages" / "demo" / "plugins" / "PackageMod.ini", "[general]\nsetting=true\n");
    put(folder / "packages" / "demo" / "scripts" / "package_script.luau", "local x = true\n");
    put(folder / "packages" / "demo" / "scripts" / "package_script.ini", "[general]\nsetting=false\n");
    std::filesystem::create_directories(folder / "packages" / "duplicate" / "plugins");
    put(folder / "packages" / "duplicate" / "plugins" / "PackageMod.asi", "");
    put(folder / "packages" / "duplicate" / "plugins" / "PackageMod.ini", "[general]\nsetting=false\n");
    const auto unknown = ini::discover(folder, {});
    expect(!unknown.empty() && unknown[0].live == "unknown" && !unknown[0].restart,
           "an unknown config watcher was incorrectly promised to require restart");
    for (const auto& mod : unknown) if (mod.id == "config_unknown") {
        expect(std::any_of(mod.switches.begin(), mod.switches.end(), [](const auto& item) { return item.key == "Flag"; }) &&
               std::none_of(mod.switches.begin(), mod.switches.end(), [](const auto& item) { return item.key == "Amount"; }),
               "documented numeric switches were not discovered conservatively");
    }
    for (const auto& mod : ini::discover(folder, {}, ini::Discovery::aggressive)) if (mod.id == "config_unknown") {
        const auto amount = std::find_if(mod.switches.begin(), mod.switches.end(), [](const auto& item) { return item.key == "Amount"; });
        expect(amount != mod.switches.end() && amount->kind == ini::Kind::integer && amount->min == 0 && amount->max == 99,
               "aggressive generic discovery did not infer a documented numeric range");
    }
    for (const auto& mod : unknown) if (mod.id == "config_inverse") {
        expect(mod.switches.size() == 1 && mod.switches[0].on == "0" && mod.switches[0].off == "1" &&
               ini::shown(mod.switches[0], "1") == "false" && ini::written(mod.switches[0], "1", "true") == "0",
               "an inverted numeric boolean was written with the wrong spelling");
    }
    bool scripted = false;
    for (const auto& mod : unknown) if (mod.id == "config_scripted") scripted = mod.reload_scripts;
    expect(scripted, "a config beside its own Luau script did not opt in to reload");
    bool package_plugin = false, package_script = false;
    size_t package_duplicates = 0;
    for (const auto& mod : unknown) {
        if (mod.id == "config_PackageMod") {
            ++package_duplicates;
            package_plugin = (mod.file == "packages/demo/plugins/PackageMod.ini" || mod.file == "packages/duplicate/plugins/PackageMod.ini") &&
                (mod.required_file == "packages/demo/plugins/PackageMod.asi" || mod.required_file == "packages/duplicate/plugins/PackageMod.asi");
        }
        if (mod.id == "config_package_script") package_script = mod.file == "packages/demo/scripts/package_script.ini" && mod.reload_scripts;
    }
    expect(package_plugin && package_duplicates == 1 && package_script, "package-local configs were not discovered or deduplicated");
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
    mock.existing.insert("Exact");
    register_page("exact", "Exact");
    refresh_entries();
    expect(mock.entries.size() == 2 && entries.contains("universal_settings") && entries.contains("sample") &&
           !entries.contains("already") && !entries.contains("exact") && !entry_failures.contains("universal_settings") &&
           mock.entries.at(entries.at("universal_settings").handle.id).first == "Universal Settings" &&
           mock.entries.at(entries.at("sample").handle.id).first == "Sample [US]",
           "the backup page was registered or individual entries were not preserved");
    expect(entry_label("sample", "Sample") == "Sample [US]" && entry_label("sample", "Sample [US]") == "Sample [US]" &&
           entry_label("universal_settings", "Universal Settings") == "Universal Settings" &&
           entry_label("sample", std::string(255, 'x')).size() == 255 &&
           entry_label("sample", std::string(255, 'x')).ends_with(" [US]") &&
           entry_label("sample", std::string(249, 'x') + "\xC3\xA9").size() == 254 &&
           entry_label("sample", std::string(249, 'x') + "\xC3\xA9").ends_with(" [US]"),
           "entry markers were duplicated, truncated, or split a UTF-8 name");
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
    expect(entries.contains("gta6_custom_radio") &&
           mock.entries.at(entries.at("gta6_custom_radio").handle.id).first == "GTA6 Custom Radio [US]",
           "a missing alias did not fall back to the marked Universal Settings entry");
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
