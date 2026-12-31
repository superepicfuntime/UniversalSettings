#pragma once

#include <vise.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace universal::menu_pipe {

inline constexpr const char* scan_event = "universal_settings:vise_menu_scan";
inline constexpr const char* page_event = "universal_settings:vise_menu_page";
inline constexpr const char* set_event = "universal_settings:vise_menu_set";
inline constexpr const char* invoke_event = "universal_settings:vise_menu_invoke";

struct MenuExtension {
    uint32_t size;
    uint16_t major, minor;
    void* reserved[19];
    vise_status_t (VISE_CALL *run_row)(const char*);
    vise_status_t (VISE_CALL *get_toggle)(const char*, int32_t*);
};

static_assert(offsetof(MenuExtension, run_row) == 160 && offsetof(MenuExtension, get_toggle) == 168);

inline bool enable_pipe_ext(const MenuExtension* ext) {
    if (!ext || ext->major != 1 || ext->minor < 3 || ext->size < sizeof(MenuExtension) ||
        !ext->get_toggle || !ext->run_row) return false;
    int32_t enabled = 0;
    constexpr const char* row = "settings_key_bindings/local_control_pipe_stream_deck";
    if (ext->get_toggle(row, &enabled) != VISE_OK) return false;
    return enabled != 0 || ext->run_row(row) == VISE_OK;
}

inline bool enable_pipe() {
    const auto module = GetModuleHandleW(L"vise-menu.asi");
    if (!module) return false;
    using GetExtension = const MenuExtension* (VISE_CALL*)();
    const auto get = reinterpret_cast<GetExtension>(GetProcAddress(module, "vise_menu_get_ext_v1"));
    if (!get) return false;
    return enable_pipe_ext(get());
}

inline std::string field(const std::string& json, const char* key) {
    const std::string marker = std::string("\"") + key + "\":";
    auto at = json.find(marker);
    if (at == std::string::npos) return {};
    at += marker.size();
    while (at < json.size() && (json[at] == ' ' || json[at] == '\t')) ++at;
    if (at >= json.size()) return {};
    if (json[at] == '"') {
        std::string value;
        for (++at; at < json.size() && json[at] != '"'; ++at) {
            if (json[at] == '\\' && at + 1 < json.size()) ++at;
            value += json[at];
        }
        return value;
    }
    const auto end = json.find_first_of(",}", at);
    return json.substr(at, end == std::string::npos ? end : end - at);
}

inline std::string without_pages(const std::string& json) {
    const auto start = json.find(",\"pages\":[");
    if (start == std::string::npos) return json;
    auto at = start + 9u;
    unsigned depth = 0;
    bool quoted = false;
    for (; at < json.size(); ++at) {
        const auto c = json[at];
        if (quoted && c == '\\') { ++at; continue; }
        if (c == '"') quoted = !quoted;
        if (quoted) continue;
        if (c == '[') ++depth;
        if (c == ']' && --depth == 0) {
            return json.substr(0, start) + json.substr(at + 1);
        }
    }
    return {};
}

// Set while the plugin shuts down, so its worker never holds up the runner.
inline std::atomic<bool> stopping{false};

inline bool send(const std::string& request, std::string& response) {
    if (!WaitNamedPipeW(L"\\\\.\\pipe\\VISE-Menu-Control", 250)) return false;
    HANDLE pipe = CreateFileW(L"\\\\.\\pipe\\VISE-Menu-Control", GENERIC_READ | GENERIC_WRITE, 0,
                              nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const auto line = request + "\n";
    const bool sent = WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) &&
                      written == line.size();
    bool complete = false;
    if (sent) {
        // VISE Menu itself allows up to ten seconds for a listing across pages.
        const ULONGLONG deadline = GetTickCount64() + 11000;
        while (!stopping.load() && GetTickCount64() < deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) break;
            if (available == 0) { Sleep(20); continue; }
            char buffer[4096];
            DWORD read = 0;
            if (!ReadFile(pipe, buffer, available < sizeof(buffer) ? available : static_cast<DWORD>(sizeof(buffer)), &read, nullptr) || read == 0)
                break;
            response.append(buffer, read);
            if (response.find('\n') != std::string::npos) { complete = true; break; }
            if (response.size() > 262144) break;
        }
    }
    CloseHandle(pipe);
    if (complete && !response.empty() && response.back() == '\n') response.pop_back();
    return complete;
}

inline void emit(const vise_host_api_v1* host, const char* event, const std::string& body) {
    if (host && host->emit_event) {
        host->emit_event(host->ctx, {event, std::char_traits<char>::length(event)}, {body.data(), body.size()},
                         VISE_EVENT_EMIT_DEFERRED);
    }
}

inline int next_offset(unsigned offset, const std::string& body) {
    if (field(body, "ok") != "true" || field(body, "truncated") != "true") return -1;
    const auto countText = field(body, "count");
    const unsigned count = countText.empty() ? 0 : static_cast<unsigned>(std::strtoul(countText.c_str(), nullptr, 10));
    return count == 0 ? -1 : static_cast<int>(offset + count);
}

inline void scan(const vise_host_api_v1* host, const std::function<bool()>& interrupted = {}) {
    for (unsigned offset = 0;;) {
        if (interrupted && interrupted()) return;
        std::string response;
        const auto request = "{\"cmd\":\"list_rows\",\"bindable_only\":true,\"limit\":20,\"offset\":" +
                             std::to_string(offset) + "}";
        if (!send(request, response)) {
            if (offset == 0) emit(host, page_event, "{\"ok\":false,\"error\":\"disabled\"}");
            return;
        }
        const auto body = without_pages(response);
        if (body.empty()) return;
        emit(host, page_event, body);
        if (interrupted && interrupted()) return;
        const int next = next_offset(offset, body);
        if (next < 0) return;
        offset = static_cast<unsigned>(next);
    }
}

inline void set(const vise_host_api_v1* host, const std::string& id, bool value) {
    if (id.empty() || id.size() > 128) return;
    for (unsigned char c : id) {
        if (c > 0x20 && c < 0x7f && c != '"' && c != '\\') continue;
        return;
    }
    std::string response;
    const auto request = "{\"cmd\":\"toggle\",\"row_id\":\"" + id + "\",\"value\":" + (value ? "true" : "false") + "}";
    const bool sent = send(request, response);
    if (!sent) {
        emit(host, page_event, "{\"ok\":false,\"cmd\":\"toggle\",\"error\":\"disabled\"}");
        if (host && host->log) {
            const auto message = "universal_settings: VISE Menu did not answer for " + id + "; enable its Local Control Pipe";
            host->log(host->ctx, VISE_LOG_WARN, {message.data(), message.size()});
        }
    } else if (field(response, "ok") != "true") {
        if (host && host->log) {
            const auto message = "universal_settings: VISE Menu did not apply " + id + ": " + field(response, "error");
            host->log(host->ctx, VISE_LOG_WARN, {message.data(), message.size()});
        }
    } else if (field(response, "value") != (value ? "true" : "false")) {
        if (host && host->log) {
            const auto message = "universal_settings: VISE Menu did not confirm " + id;
            host->log(host->ctx, VISE_LOG_WARN, {message.data(), message.size()});
        }
    }
    if (sent) emit(host, page_event, response);
}

inline void invoke(const vise_host_api_v1* host, const std::string& id) {
    if (id.empty() || id.size() > 128) return;
    for (unsigned char c : id) {
        if (c > 0x20 && c < 0x7f && c != '"' && c != '\\') continue;
        return;
    }
    std::string response;
    if (!send("{\"cmd\":\"invoke\",\"row_id\":\"" + id + "\"}", response)) return;
    emit(host, page_event, response);
}

} // namespace universal::menu_pipe
