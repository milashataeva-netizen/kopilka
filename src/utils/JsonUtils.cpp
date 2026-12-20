#include "JsonUtils.h"
#include <cctype>
#include <cstdlib>
#include <cstdio>
std::string JsonUtils::jsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                else o += (char)c;
        }
    }
    return o;
}
void appendUtf8(std::string& o, unsigned cp) {
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
}

// Минимальный разбор плоского JSON-объекта: значения — строки или скаляры.
bool JsonUtils::parseFlatJson(const std::string& s, std::map<std::string, std::string>& out) {
    out.clear();
    size_t i = 0, n = s.size();
    auto ws = [&] { while (i < n && isspace((unsigned char)s[i])) ++i; };
    auto str = [&](std::string& r) -> bool {
        if (i >= n || s[i] != '"') return false;
        ++i; r.clear();
        while (i < n && s[i] != '"') {
            if (s[i] == '\\') {
                if (++i >= n) return false;
                switch (s[i]) {
                    case 'n': r += '\n'; break; case 't': r += '\t'; break; case 'r': r += '\r'; break;
                    case 'b': r += '\b'; break; case 'f': r += '\f'; break;
                    case '/': r += '/'; break; case '\\': r += '\\'; break; case '"': r += '"'; break;
                    case 'u': {
                        if (i + 4 >= n) return false;
                        unsigned cp = (unsigned)strtoul(s.substr(i + 1, 4).c_str(), nullptr, 16);
                        i += 4;
                        if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < n && s[i + 1] == '\\' && s[i + 2] == 'u') {
                            unsigned lo = (unsigned)strtoul(s.substr(i + 3, 4).c_str(), nullptr, 16);
                            if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                        }
                        appendUtf8(r, cp);
                        break;
                    }
                    default: return false;
                }
                ++i;
            } else r += s[i++];
        }
        if (i >= n) return false;
        ++i;
        return true;
    };
    ws();
    if (i >= n || s[i] != '{') return false;
    ++i; ws();
    if (i < n && s[i] == '}') { ++i; ws(); return i == n; }
    while (i < n) {
        ws();
        std::string k, v;
        if (!str(k)) return false;
        ws();
        if (i >= n || s[i] != ':') return false;
        ++i; ws();
        bool stringValue = i < n && s[i] == '"';
        if (stringValue) { if (!str(v)) return false; }
        else {
            size_t st = i;
            while (i < n && s[i] != ',' && s[i] != '}') {
                if (s[i] == '{' || s[i] == '[') return false;
                ++i;
            }
            v = s.substr(st, i - st);
            while (!v.empty() && isspace((unsigned char)v.back())) v.pop_back();
        }
        if (out.find(k) != out.end()) return false;
        if (!stringValue && v.empty()) return false;
        if (!stringValue && v != "true" && v != "false" && v != "null") {
            // Проверка числового значения: допускаются целые и дробные числа.
            size_t pos = (v.front() == '-' ? 1 : 0);
            if (pos == v.size()) return false;
            bool digit = false;
            for (; pos < v.size(); ++pos) {
                if (isdigit((unsigned char)v[pos])) digit = true;
                else if (v[pos] != '.' && v[pos] != 'e' && v[pos] != 'E' && v[pos] != '+' && v[pos] != '-') return false;
            }
            if (!digit) return false;
        }
        out[k] = v;
        ws();
        if (i < n && s[i] == ',') {
            ++i; ws();
            if (i >= n || s[i] == '}') return false;
            continue;
        }
        if (i < n && s[i] == '}') { ++i; ws(); return i == n; }
        return false;
    }
    return false;
}



