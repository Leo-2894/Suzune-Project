#pragma once
// 작은 JSON 읽기(Issue #77). 인증 서버·모델 목록·응답 흐름의 이벤트처럼 형식이 정해진 응답만 읽는다. 쓰기는 jsonEscape(chat.hpp)를 쓴다.
// 깊이 32, 입력 1 MiB 를 넘거나 형식이 틀리면 실패한다. 숫자는 double 로만 읽는다.
#include <string>
#include <utility>
#include <vector>

namespace json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> items;                          // Array
    std::vector<std::pair<std::string, Value>> fields; // Object
    const Value* get(const char* key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& f : fields) if (f.first == key) return &f.second;
        return nullptr;
    }
    // 키의 값이 문자열이면 그 값, 아니면 빈 문자열
    std::string str(const char* key) const { const Value* v = get(key); return v && v->type == Type::String ? v->s : std::string(); }
    bool isString(const char* key) const { const Value* v = get(key); return v && v->type == Type::String; }
};

namespace detail {
struct Reader {
    const std::string& t; size_t i = 0;
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i; }
    bool hex4(unsigned& v) {
        if (i + 4 > t.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = t[i++]; v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    static void put(std::string& o, unsigned cp) {
        if (cp < 0x80) o += static_cast<char>(cp);
        else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    }
    bool string(std::string& o) {
        if (i >= t.size() || t[i] != '"') return false;
        ++i; o.clear();
        while (i < t.size()) {
            const char c = t[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') { o += c; continue; }
            if (i >= t.size()) return false;
            switch (t[i++]) {
                case '"': o += '"'; break; case '\\': o += '\\'; break; case '/': o += '/'; break;
                case 'b': o += '\b'; break; case 'f': o += '\f'; break; case 'n': o += '\n'; break; case 'r': o += '\r'; break; case 't': o += '\t'; break;
                case 'u': {
                    unsigned cp; if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00) {
                        unsigned lo; if (i + 1 >= t.size() || t[i] != '\\' || t[i + 1] != 'u') return false;
                        i += 2; if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) return false;
                    put(o, cp); break;
                }
                default: return false;
            }
        }
        return false;
    }
    bool literal(const char* w) { const std::string s(w); if (t.compare(i, s.size(), s) != 0) return false; i += s.size(); return true; }
    bool value(Value& v, int depth) {
        if (depth > 32) return false;
        ws(); if (i >= t.size()) return false;
        const char c = t[i];
        if (c == '"') { v.type = Value::Type::String; return string(v.s); }
        if (c == '{' || c == '[') {
            const bool obj = c == '{'; const char close = obj ? '}' : ']';
            v.type = obj ? Value::Type::Object : Value::Type::Array; ++i; ws();
            if (i < t.size() && t[i] == close) { ++i; return true; }
            for (;;) {
                ws();
                if (obj) {
                    std::string k; if (!string(k)) return false;
                    ws(); if (i >= t.size() || t[i++] != ':') return false;
                    v.fields.emplace_back(std::move(k), Value());
                    if (!value(v.fields.back().second, depth + 1)) return false;
                } else {
                    v.items.emplace_back();
                    if (!value(v.items.back(), depth + 1)) return false;
                }
                ws(); if (i >= t.size()) return false;
                if (t[i] == ',') { ++i; continue; }
                if (t[i] == close) { ++i; return true; }
                return false;
            }
        }
        if (literal("true")) { v.type = Value::Type::Bool; v.b = true; return true; }
        if (literal("false")) { v.type = Value::Type::Bool; return true; }
        if (literal("null")) return true;
        const size_t st = i;
        while (i < t.size() && (t[i] == '-' || t[i] == '+' || t[i] == '.' || t[i] == 'e' || t[i] == 'E' || (t[i] >= '0' && t[i] <= '9'))) ++i;
        if (i == st || i - st > 40) return false;
        try { v.n = std::stod(t.substr(st, i - st)); } catch (...) { return false; }
        v.type = Value::Type::Number; return true;
    }
};
}  // namespace detail

// 문서 전체가 값 하나여야 한다(뒤에 공백만 허용).
inline bool parse(const std::string& text, Value& out) {
    if (text.size() > (1u << 20)) return false;
    detail::Reader r{text};
    out = Value();
    if (!r.value(out, 0)) return false;
    r.ws(); return r.i == text.size();
}

}  // namespace json
