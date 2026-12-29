#pragma once
// JSON, only as much as the replay services need: ballchasing's replay list, Epic's answers and Rocket League's match history.

#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ascend {

struct Json {
    std::variant<std::monostate, bool, double, std::string, std::vector<Json>, std::map<std::string, Json>> value;
    const Json& operator[](const char* key) const
    {
        static const Json none;
        if (const auto* object = std::get_if<std::map<std::string, Json>>(&value))
            if (const auto found = object->find(key); found != object->end()) return found->second;
        return none;
    }
    std::string text() const { const auto* v = std::get_if<std::string>(&value); return v ? *v : std::string{}; }
    int number() const { const auto* v = std::get_if<double>(&value); return v ? static_cast<int>(*v) : 0; }
    double real(double otherwise = 0.) const { const auto* v = std::get_if<double>(&value); return v ? *v : otherwise; }
    bool truth(bool otherwise = false) const { const auto* v = std::get_if<bool>(&value); return v ? *v : otherwise; }
    template <class T> bool is() const { return std::holds_alternative<T>(value); }
    bool object() const { return is<std::map<std::string, Json>>(); }
    const std::vector<Json>& items() const
    {
        static const std::vector<Json> none;
        const auto* v = std::get_if<std::vector<Json>>(&value);
        return v ? *v : none;
    }
};

struct JsonReader {
    std::string_view in;
    std::size_t at = 0;
    bool ok = true;

    char peek()
    {
        while (at < in.size() && static_cast<unsigned char>(in[at]) <= ' ') ++at;
        return at < in.size() ? in[at] : '\0';
    }
    std::string string()
    {
        std::string out;
        ++at;
        while (at < in.size() && in[at] != '"') {
            if (in[at] != '\\') { out += in[at++]; continue; }
            if (++at >= in.size()) break;
            const char c = in[at++];
            if (c == 'n' || c == 't' || c == 'r') out += ' ';
            else if (c == 'u' && at + 4 <= in.size()) {
                unsigned code = std::strtoul(std::string{in.substr(at, 4)}.c_str(), nullptr, 16);
                at += 4;
                if (code >= 0xD800 && code < 0xE000) code = '?';
                if (code < 0x80) out += static_cast<char>(code);
                else if (code < 0x800) {
                    out += static_cast<char>(0xC0 | code >> 6);
                    out += static_cast<char>(0x80 | (code & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | code >> 12);
                    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (code & 0x3F));
                }
            } else out += c;
        }
        if (at >= in.size()) ok = false;
        ++at;
        return out;
    }
    Json value(int depth = 0)
    {
        Json out;
        const char c = peek();
        if (depth > 16 || !c) { ok = false; return out; }
        if (c == '"') out.value = string();
        else if (c == '{' || c == '[') {
            const bool object = c == '{';
            std::map<std::string, Json> fields;
            std::vector<Json> items;
            ++at;
            while (ok) {
                const char next = peek();
                if (next == (object ? '}' : ']')) { ++at; break; }
                if (next == ',') { ++at; continue; }
                if (object) {
                    if (next != '"') { ok = false; break; }
                    auto key = string();
                    if (peek() != ':') { ok = false; break; }
                    ++at;
                    fields.emplace(std::move(key), value(depth + 1));
                } else items.push_back(value(depth + 1));
            }
            if (object) out.value = std::move(fields);
            else out.value = std::move(items);
        } else {
            const auto start = at;
            while (at < in.size() && std::string_view{",}] \r\n\t"}.find(in[at]) == std::string_view::npos) ++at;
            const std::string word{in.substr(start, at - start)};
            if (word == "true" || word == "false") out.value = word == "true";
            else if (word != "null") out.value = std::strtod(word.c_str(), nullptr);
        }
        return out;
    }
};

// The whole text as one value, or nothing when it isn't readable.
inline std::optional<Json> readJson(std::string_view text)
{
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    JsonReader reader{text};
    auto value = reader.value();
    if (!reader.ok || reader.peek()) return std::nullopt;
    return value;
}

// A string with its quotes.
inline std::string jsonText(std::string_view text)
{
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < ' ') {
            constexpr char hex[] = "0123456789abcdef";
            out += "\\u00";
            out += hex[c >> 4 & 15];
            out += hex[c & 15];
        } else out += c;
    }
    return out + '"';
}

} // namespace ascend
