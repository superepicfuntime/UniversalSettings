#pragma once

#include <vise/game_input_pad.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace universal::controller {

struct Triggers { bool connected = false; float left = 0, right = 0; const char* backend = nullptr; };
inline constexpr float press_threshold = 0.2f, release_threshold = 0.1f;
inline constexpr uint64_t poll_interval = 20;

inline float trigger(float value) {
    return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
}

inline Triggers sdl_triggers(int16_t left, int16_t right) {
    return {true, trigger(std::max<int16_t>(0, left) / 32767.0f), trigger(std::max<int16_t>(0, right) / 32767.0f), "SDL3"};
}

inline Triggers xinput_triggers(uint8_t left, uint8_t right) {
    return {true, left / 255.0f, right / 255.0f, "XInput"};
}

inline void choose(Triggers& out, const Triggers& next) {
    if (!next.connected) return;
    if (!out.connected || std::max(next.left, next.right) > std::max(out.left, out.right)) out = next;
}

struct Repeater {
    int held = 0;
    uint32_t focus = 0;
    uint64_t next = 0;
    bool blocked = false;

    void reset() { held = 0; focus = 0; next = 0; blocked = false; }

    int step(float left, float right, uint64_t now, uint32_t row) {
        left = trigger(left); right = trigger(right);
        if (left < release_threshold && right < release_threshold) { reset(); return 0; }
        if (blocked) return 0;
        if (left >= press_threshold && right >= press_threshold) { blocked = true; return 0; }
        const int pressed = right >= press_threshold ? 1 : left >= press_threshold ? -1 : 0;
        const int direction = pressed ? pressed : held == 1 && right >= release_threshold ? 1 :
            held == -1 && left >= release_threshold ? -1 : 0;
        if (!direction) return 0;
        if (!row) { blocked = true; return 0; }
        if (held && (focus != row || held != direction)) { blocked = true; return 0; }
        if (!held) {
            held = direction; focus = row; next = now + 250;
            return direction;
        }
        if (now < next) return 0;
        next = now + 80;
        return direction;
    }
};

inline Triggers sdl() {
    Triggers out;
    const auto module = GetModuleHandleW(L"SDL3.dll");
    if (!module) return out;
    using List = uint32_t* (*)(int*);
    using Lookup = void* (*)(uint32_t);
    using Axis = int16_t (*)(void*, int);
    using Free = void (*)(void*);
    using Lock = void (*)();
    static HMODULE cached_module = nullptr;
    static List list = nullptr;
    static Lookup lookup = nullptr;
    static Axis axis = nullptr;
    static Free free = nullptr;
    static Lock lock = nullptr, unlock = nullptr;
    static std::vector<uint32_t> ids;
    static ULONGLONG next_scan = 0;
    if (cached_module != module) {
        cached_module = module;
        ids.clear(); next_scan = 0;
        list = reinterpret_cast<List>(GetProcAddress(module, "SDL_GetGamepads"));
        lookup = reinterpret_cast<Lookup>(GetProcAddress(module, "SDL_GetGamepadFromID"));
        axis = reinterpret_cast<Axis>(GetProcAddress(module, "SDL_GetGamepadAxis"));
        free = reinterpret_cast<Free>(GetProcAddress(module, "SDL_free"));
        lock = reinterpret_cast<Lock>(GetProcAddress(module, "SDL_LockJoysticks"));
        unlock = reinterpret_cast<Lock>(GetProcAddress(module, "SDL_UnlockJoysticks"));
    }
    if (!list || !lookup || !axis || !free) return out;
    if (lock && unlock) lock();
    const auto now = GetTickCount64();
    if (ids.empty() || !next_scan || now >= next_scan) {
        int count = 0;
        auto* listed = list(&count);
        ids.clear();
        if (listed) {
            for (int i = 0; i < count; ++i) ids.push_back(listed[i]);
            free(listed);
        }
        next_scan = now + 1000;
    }
    for (const auto id : ids) {
        const auto pad = lookup(id);
        if (!pad) continue;
        const auto next = sdl_triggers(axis(pad, 4), axis(pad, 5));
        choose(out, next);
    }
    if (lock && unlock) unlock();
    return out;
}

inline Triggers xinput() {
    Triggers out;
    struct Gamepad { uint16_t buttons; uint8_t left, right; int16_t lx, ly, rx, ry; };
    struct State { uint32_t packet; Gamepad pad; };
    using Get = DWORD (WINAPI*)(DWORD, State*);
    static Get get = nullptr;
    static HMODULE cached_module = nullptr;
    static DWORD active = 4;
    static ULONGLONG next_scan = 0;
    for (const wchar_t* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        const auto module = GetModuleHandleW(name);
        if (module && module != cached_module) {
            cached_module = module;
            get = reinterpret_cast<Get>(GetProcAddress(module, "XInputGetState"));
            active = 4; next_scan = 0;
        }
        if (!module || !get) continue;
        if (active < 4) {
            State state{};
            if (get(active, &state) == ERROR_SUCCESS) return xinput_triggers(state.pad.left, state.pad.right);
            active = 4;
        }
        const auto now = GetTickCount64();
        if (next_scan && now < next_scan) return out;
        next_scan = now + 1000;
        for (DWORD i = 0; i < 4; ++i) {
            State state{};
            if (get(i, &state) != ERROR_SUCCESS) continue;
            active = i; next_scan = 0;
            choose(out, xinput_triggers(state.pad.left, state.pad.right));
        }
        if (out.connected) break;
    }
    return out;
}

inline Triggers poll() {
    Triggers out;
    choose(out, sdl());
    if (!out.connected) choose(out, xinput());
    if (!out.connected) {
        vise::core::GameInputPadState pad{};
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (vise::core::read_game_input_pad(base, pad) && pad.connected)
            out = {true, trigger(pad.left_trigger), trigger(pad.right_trigger), "GameInput"};
    }
    return out;
}

inline void shutdown() { vise::core::release_game_input_runtime(); }

} // namespace universal::controller
