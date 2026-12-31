#pragma once

#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A small reader for the JSON that VISE's event bus delivers.
namespace universal::json {

struct Value {
    enum class Type { null, boolean, number, string, array, object } type = Type::null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<std::pair<std::string, Value>> items; // keys are empty in arrays

    const Value* get(std::string_view key) const {
        for (const auto& [name, value] : items) if (type == Type::object && name == key) return &value;
        return nullptr;
    }
    Value* get(std::string_view key) {
        for (auto& [name, value] : items) if (type == Type::object && name == key) return &value;
        return nullptr;
    }
    std::string text(std::string_view key) const {
        const auto* value = get(key);
        return value && value->type == Type::string ? value->string : std::string{};
    }
    double num(std::string_view key, double fallback = 0) const {
        const auto* value = get(key);
        return value && value->type == Type::number ? value->number : fallback;
    }
    bool yes(std::string_view key) const {
        const auto* value = get(key);
        return value && value->type == Type::boolean && value->boolean;
    }
};

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}
    bool read(Value& out) { return value(out, 0) && (space(), at_ == text_.size()); }

private:
    void space() { while (at_ < text_.size() && std::string_view(" \t\r\n").find(text_[at_]) != std::string_view::npos) ++at_; }
    bool take(char c) { space(); if (at_ >= text_.size() || text_[at_] != c) return false; ++at_; return true; }
    bool word(std::string_view expected) {
        if (text_.substr(at_, expected.size()) != expected) return false;
        at_ += expected.size();
        return true;
    }
    static void append(std::string& out, unsigned code) {
        if (code < 0x80) out += static_cast<char>(code);
        else if (code < 0x800) { out += static_cast<char>(0xC0 | (code >> 6)); out += static_cast<char>(0x80 | (code & 63)); }
        else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12)); out += static_cast<char>(0x80 | ((code >> 6) & 63)); out += static_cast<char>(0x80 | (code & 63));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18)); out += static_cast<char>(0x80 | ((code >> 12) & 63));
            out += static_cast<char>(0x80 | ((code >> 6) & 63)); out += static_cast<char>(0x80 | (code & 63));
        }
    }
    bool hex(unsigned& code) {
        if (at_ + 4 > text_.size()) return false;
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[at_++];
            code <<= 4;
            if (c >= '0' && c <= '9') code |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') code |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') code |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool string(std::string& out) {
        if (!take('"')) return false;
        while (at_ < text_.size()) {
            const char c = text_[at_++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (at_ >= text_.size()) return false;
            const char escaped = text_[at_++];
            if (escaped == 'u') {
                unsigned code = 0, low = 0;
                if (!hex(code)) return false;
                if (code >= 0xD800 && code < 0xDC00) {
                    if (!word("\\u") || !hex(low) || low < 0xDC00 || low > 0xDFFF) return false;
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                }
                append(out, code);
            } else {
                constexpr std::string_view from = "\"\\/bfnrt", to = "\"\\/\b\f\n\r\t";
                const auto index = from.find(escaped);
                if (index == std::string_view::npos) return false;
                out += to[index];
            }
        }
        return false;
    }
    bool value(Value& out, int depth) {
        space();
        if (depth > 16 || at_ >= text_.size()) return false;
        const char c = text_[at_];
        if (c == '{' || c == '[') {
            const char close = c == '{' ? '}' : ']';
            out.type = c == '{' ? Value::Type::object : Value::Type::array;
            ++at_;
            if (take(close)) return true;
            do {
                std::string key;
                if (c == '{' && (!string(key) || !take(':'))) return false;
                Value item;
                if (!value(item, depth + 1)) return false;
                out.items.emplace_back(std::move(key), std::move(item));
            } while (take(','));
            return take(close);
        }
        if (c == '"') { out.type = Value::Type::string; return string(out.string); }
        if (word("null")) return true;
        if (word("true")) { out.type = Value::Type::boolean; out.boolean = true; return true; }
        if (word("false")) { out.type = Value::Type::boolean; return true; }
        const auto end = text_.find_first_not_of("+-0123456789.eE", at_);
        const std::string digits(text_.substr(at_, end == std::string_view::npos ? end : end - at_));
        char* stop = nullptr;
        out.type = Value::Type::number;
        out.number = std::strtod(digits.c_str(), &stop);
        at_ += digits.size();
        return !digits.empty() && *stop == '\0';
    }

    std::string_view text_;
    size_t at_ = 0;
};

} // namespace universal::json