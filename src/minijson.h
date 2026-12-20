// A small JSON reader: objects, arrays, strings, numbers, booleans and null, nested at most 64 deep. \u escapes come
// out as '?'. Used for vicerpf's catalog files (src/catalog.cpp).
#pragma once

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace minijson {

struct Json {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json& operator[](const char* k) const {
        static const Json none;
        for (auto& [n, v] : obj)
            if (n == k) return v;
        return none;
    }
    const Json& operator[](int i) const {
        static const Json none;
        return i >= 0 && static_cast<size_t>(i) < arr.size() ? arr[i] : none;
    }
    double n(double d = 0) const { return kind == Num ? num : d; }
    int i(int d = -1) const { return kind == Num ? static_cast<int>(num) : d; }
};

class Parser {
    const char *p, *e;
    int depth = 0;
    void ws() {
        while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    }
    bool str(std::string& out) {
        if (p >= e || *p != '"') return false;
        for (p++; p < e && *p != '"'; p++) {
            if (*p != '\\') {
                out += *p;
                continue;
            }
            if (++p >= e) return false;
            switch (*p) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':  // kept as '?': vicerpf writes UTF-8 as it is, so only control characters come escaped
                    if (e - p < 5) return false;
                    p += 4, out += '?';
                    break;
                default: out += *p;
            }
        }
        if (p >= e) return false;
        p++;
        return true;
    }

public:
    Parser(const char* b, size_t n) : p(b), e(b + n) {}
    bool value(Json& v) {
        if (++depth > 64) return false;
        ws();
        if (p >= e) return false;
        bool ok = true;
        if (*p == '{') {
            v.kind = Json::Obj, p++;
            ws();
            if (p < e && *p == '}') p++;
            else
                for (;;) {
                    std::string k;
                    ws();
                    if (!str(k)) return false;
                    ws();
                    if (p >= e || *p++ != ':') return false;
                    v.obj.emplace_back(std::move(k), Json{});
                    if (!value(v.obj.back().second)) return false;
                    ws();
                    if (p < e && *p == ',') { p++; continue; }
                    if (p < e && *p == '}') { p++; break; }
                    return false;
                }
        } else if (*p == '[') {
            v.kind = Json::Arr, p++;
            ws();
            if (p < e && *p == ']') p++;
            else
                for (;;) {
                    v.arr.emplace_back();
                    if (!value(v.arr.back())) return false;
                    ws();
                    if (p < e && *p == ',') { p++; continue; }
                    if (p < e && *p == ']') { p++; break; }
                    return false;
                }
        } else if (*p == '"') {
            v.kind = Json::Str, ok = str(v.str);
        } else if (e - p >= 4 && !memcmp(p, "true", 4)) {
            v.kind = Json::Bool, v.num = 1, p += 4;
        } else if (e - p >= 5 && !memcmp(p, "false", 5)) {
            v.kind = Json::Bool, p += 5;
        } else if (e - p >= 4 && !memcmp(p, "null", 4)) {
            p += 4;
        } else {
            char* end = nullptr;
            std::string s(p, std::min<size_t>(e - p, 64));
            v.num = strtod(s.c_str(), &end);
            if (end == s.c_str()) return false;
            v.kind = Json::Num, p += end - s.c_str();
        }
        depth--;
        return ok;
    }
};

}  // namespace minijson
