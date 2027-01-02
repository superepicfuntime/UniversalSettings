#pragma once

#include <windows.h>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

namespace universal::files {

class Watcher {
public:
    Watcher() = default;
    ~Watcher() { clear(); }
    Watcher(const Watcher&) = delete;
    Watcher& operator=(const Watcher&) = delete;

    void file(const std::filesystem::path& path) {
        if (path.empty() || !path.has_parent_path()) return;
        const auto parent = key(std::filesystem::absolute(path.parent_path()).lexically_normal());
        std::lock_guard<std::mutex> lock(mutex_);
        if (file_dirs_.insert(parent).second) sync();
    }

    void directory(const std::filesystem::path& path, bool recursive = false) {
        if (path.empty()) return;
        const auto target = key(std::filesystem::absolute(path).lexically_normal());
        std::lock_guard<std::mutex> lock(mutex_);
        auto& requested = directories_[target];
        requested = requested || recursive;
        sync();
    }

    void files(const std::vector<std::filesystem::path>& paths) {
        std::set<std::filesystem::path> next;
        for (const auto& path : paths) if (!path.empty() && path.has_parent_path())
            next.insert(key(std::filesystem::absolute(path.parent_path()).lexically_normal()));
        std::lock_guard<std::mutex> lock(mutex_);
        if (file_dirs_ == next) return;
        file_dirs_ = std::move(next);
        sync();
    }

    bool changed() {
        std::lock_guard<std::mutex> lock(mutex_);
        bool changed = false;
        for (auto it = watches_.begin(); it != watches_.end();) {
            const auto status = WaitForSingleObject(it->second.handle, 0);
            if (status == WAIT_FAILED) {
                failure_ = GetLastError();
                if (!failure_) failure_ = ERROR_INVALID_HANDLE;
                FindCloseChangeNotification(it->second.handle);
                it = watches_.erase(it);
                continue;
            }
            if (status != WAIT_OBJECT_0) { ++it; continue; }
            changed = true;
            if (FindNextChangeNotification(it->second.handle)) { ++it; continue; }
            failure_ = GetLastError();
            if (!failure_) failure_ = ERROR_INVALID_HANDLE;
            FindCloseChangeNotification(it->second.handle);
            it = watches_.erase(it);
        }
        return changed;
    }

    void retry() {
        std::lock_guard<std::mutex> lock(mutex_);
        sync();
    }

    std::optional<DWORD> failure() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!failure_ || failure_ == reported_) return {};
        reported_ = failure_;
        return failure_;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [path, watch] : watches_) FindCloseChangeNotification(watch.handle);
        watches_.clear();
        directories_.clear();
        file_dirs_.clear();
        failure_ = reported_ = 0;
    }

private:
    struct Watch { HANDLE handle; bool recursive; };

    static std::filesystem::path key(std::filesystem::path path) {
        auto name = path.wstring();
        for (auto& c : name) if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
        return name;
    }

    static bool exists(const std::filesystem::path& path) {
        const auto attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
    }

    void ensure(const std::filesystem::path& path, bool recursive, std::map<std::filesystem::path, bool>& wanted) {
        auto target = path;
        size_t distance = 0;
        if (!exists(target)) {
            while (target.has_parent_path() && !exists(target)) {
                const auto parent = target.parent_path();
                if (parent == target) break;
                target = parent;
                ++distance;
            }
            if (!exists(target)) return;
            recursive = distance > 1;
        }
        auto& mode = wanted[target];
        mode = mode || recursive;
    }

    void sync() {
        std::map<std::filesystem::path, bool> wanted;
        for (const auto& [path, recursive] : directories_) ensure(path, recursive, wanted);
        for (const auto& path : file_dirs_) ensure(path, false, wanted);
        for (auto it = watches_.begin(); it != watches_.end();) {
            const auto found = wanted.find(it->first);
            if (found == wanted.end() || found->second != it->second.recursive) {
                FindCloseChangeNotification(it->second.handle);
                it = watches_.erase(it);
            } else ++it;
        }
        for (const auto& [target, recursive] : wanted) {
            if (watches_.find(target) != watches_.end()) continue;
            const auto handle = FindFirstChangeNotificationW(target.c_str(), recursive,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
            if (handle != INVALID_HANDLE_VALUE) {
                watches_.emplace(target, Watch{handle, recursive});
                failure_ = reported_ = 0;
            } else {
                failure_ = GetLastError();
                if (!failure_) failure_ = ERROR_INVALID_HANDLE;
            }
        }
    }

    std::mutex mutex_;
    std::map<std::filesystem::path, bool> directories_;
    std::set<std::filesystem::path> file_dirs_;
    std::map<std::filesystem::path, Watch> watches_;
    DWORD failure_ = 0, reported_ = 0;
};

} // namespace universal::files
