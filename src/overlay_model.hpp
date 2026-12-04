#pragma once
// 상태 오버레이의 순수 로직(Windows 헤더 없음): 잔액 응답 해석, 조회 상태와 주기, 화면 행 구성, 단축키 해석. 창과 스레드는 overlay_window.hpp.
// 잔액 응답 형식은 공개 문서(https://docs.ollama.com/api/balance.md, 2026-11-25 확인)의 것이다. 2026-11-26 사용자 계정에서 표시값 일치를 확인했다(응답 원문과 플랜 형식은 기록하지 않았다).
// 키와 서버 본문은 어떤 문구에도 넣지 않는다.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "chat.hpp"

namespace overlay {

// ---- 색 구분과 지표 계산 ----
enum class Level { Normal, Warm, Hot, Dim };
inline Level loadLevel(int percent) { return percent >= 90 ? Level::Hot : percent >= 70 ? Level::Warm : Level::Normal; }
inline Level tempLevel(int celsius) { return celsius >= 85 ? Level::Hot : celsius >= 75 ? Level::Warm : Level::Normal; }
inline Level diskLevel(double freeGb) { return freeGb < 20 ? Level::Warm : Level::Normal; }

// GetSystemTimes 의 두 표본 차이로 CPU 사용률(0~100). kernel 시간에는 idle 이 포함된다. 시간이 흐르지 않았으면 -1.
inline int cpuPercent(uint64_t idle, uint64_t kernel, uint64_t user) {
    const uint64_t total = kernel + user;
    if (total == 0) return -1;
    const uint64_t busy = idle >= total ? 0 : total - idle;
    return static_cast<int>((busy * 100 + total / 2) / total);
}

struct PcSnapshot {
    enum class Gpu { NoSensor, ReadFail, Ok };
    bool ready = false;                  // 첫 측정 전에는 false
    int cpu = -1, ramPercent = -1;       // -1 이면 읽기 실패
    double ramUsedGb = 0, ramTotalGb = 0, diskFreeGb = -1;
    char drive = 'C';
    Gpu gpu = Gpu::NoSensor;
    int gpuTemp = 0;
    std::string at;                      // 마지막으로 성공한 PC 측정의 시각(HH:MM:SS). 성공한 적이 없으면 비어 있다
};

// 측정 시각: 이번 측정에서 하나라도 읽었으면 now, 전부 실패했으면 이전 시각을 남긴다(시각이 멈춰 값이 새것이 아님이 보인다). 일부만 실패하면 그 행이 "읽기 실패"다.
inline PcSnapshot stampMeasurement(PcSnapshot fresh, const PcSnapshot& previous, const std::string& now) {
    const bool any = fresh.cpu >= 0 || fresh.ramPercent >= 0 || fresh.diskFreeGb >= 0 || fresh.gpu == PcSnapshot::Gpu::Ok;
    fresh.at = any ? now : previous.at;
    return fresh;
}

inline std::string formatCount(long long v) {
    std::string s = std::to_string(v);
    for (int i = static_cast<int>(s.size()) - 3; i > (v < 0 ? 1 : 0); i -= 3) s.insert(static_cast<size_t>(i), ",");
    return s;
}

inline std::string formatUsd(double v) {
    if (v > 0 && v < 0.01) return "<$0.01";  // 0 과 구분한다
    char b[64]; std::snprintf(b, sizeof b, "%s$%.2f", v < 0 ? "-" : "", std::fabs(v));
    return b;
}

// ---- 잔액 응답 해석 ----
struct Amount { bool has = false; double value = 0; };  // 응답에 없는 값은 만들지 않는다
struct BalanceData {
    Amount purchased, included, allowance;  // USD
    bool legacy = false;                    // 구 플랜(session·weekly)
    Amount session, weekly;                 // 남은 비율(%)
};

namespace json {
struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    double number = 0;
    std::vector<std::pair<std::string, Value>> members;
    const Value* get(const char* key) const {
        if (type == Type::Object) for (const auto& m : members) if (m.first == key) return &m.second;
        return nullptr;
    }
};

// 필요한 만큼만 읽는 JSON 해석기: 객체의 키, 숫자, 구조 검사. 문자열 값은 건너뛴다. 중첩은 32 단계까지.
struct Parser {
    const std::string& s; size_t i = 0;
    explicit Parser(const std::string& text) : s(text) {}
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool digit() const { return i < s.size() && s[i] >= '0' && s[i] <= '9'; }
    bool str(std::string* out) {
        if (!eat('"')) return false;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c == '\\') { if (i >= s.size()) return false; c = s[i++]; }  // 키 비교에는 이스케이프 해석이 필요 없다
            if (out) *out += c;
        }
        return false;
    }
    bool number(double& v) {
        const size_t start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (!digit()) return false;
        if (s[i] == '0') ++i; else while (digit()) ++i;
        if (i < s.size() && s[i] == '.') { ++i; if (!digit()) return false; while (digit()) ++i; }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) { ++i; if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i; if (!digit()) return false; while (digit()) ++i; }
        v = std::strtod(s.substr(start, i - start).c_str(), nullptr);
        return true;
    }
    bool value(Value& v, int depth) {
        if (depth > 32) return false;
        ws(); if (i >= s.size()) return false;
        const char c = s[i];
        if (c == '{') {
            ++i; v.type = Value::Type::Object;
            if (eat('}')) return true;
            for (;;) {
                std::pair<std::string, Value> m;
                if (!str(&m.first) || !eat(':') || !value(m.second, depth + 1)) return false;
                v.members.push_back(std::move(m));
                if (eat(',')) continue;
                return eat('}');
            }
        }
        if (c == '[') {
            ++i; v.type = Value::Type::Array;
            if (eat(']')) return true;
            for (;;) { Value item; if (!value(item, depth + 1)) return false; if (eat(',')) continue; return eat(']'); }
        }
        if (c == '"') { v.type = Value::Type::String; return str(nullptr); }
        for (const char* lit : {"true", "false", "null"}) {
            const std::string l = lit;
            if (s.compare(i, l.size(), l) == 0) { i += l.size(); v.type = l == "null" ? Value::Type::Null : Value::Type::Bool; return true; }
        }
        v.type = Value::Type::Number; return number(v.number);
    }
};
}  // namespace json

// 문서의 두 형식을 읽는다. 읽을 수 있는 잔액 값이 하나도 없거나 JSON 이 아니면 false.
inline bool parseBalance(const std::string& body, BalanceData& out) {
    json::Parser p(body); json::Value root;
    if (!p.value(root, 0)) return false;
    p.ws(); if (p.i != body.size() || root.type != json::Value::Type::Object) return false;
    auto num = [](const json::Value* obj, const char* key, Amount& a) {
        const json::Value* v = obj ? obj->get(key) : nullptr;
        if (v && v->type == json::Value::Type::Number && std::isfinite(v->number)) { a.has = true; a.value = v->number; }
    };
    BalanceData d;
    num(root.get("purchased"), "balance_usd", d.purchased);
    const json::Value* inc = root.get("included");
    num(inc, "balance_usd", d.included);
    num(inc, "allowance_usd", d.allowance);
    for (auto& w : {std::make_pair("session", &d.session), std::make_pair("weekly", &d.weekly)}) {
        const json::Value* o = inc ? inc->get(w.first) : nullptr;
        if (!o || o->type != json::Value::Type::Object) continue;  // null 등은 구 플랜 표시가 아니다
        d.legacy = true;
        num(o, "remaining_percent", *w.second);
        if (w.second->value < 0 || w.second->value > 100) *w.second = Amount{};
    }
    if (!d.purchased.has && !d.included.has && !d.session.has && !d.weekly.has) return false;
    out = d;
    return true;
}

enum class BalanceError { None, NoKey, BadKey, Auth, Suspended, RateLimited, Server, Network, Format, NotOllama };

inline std::string balanceErrorText(BalanceError e) {
    switch (e) {
        case BalanceError::NotOllama: return "정보 없음(Ollama 를 쓰지 않음)";  // ChatGPT 사용량은 표시하지 않는다(Issue #77)
        case BalanceError::NoKey: return "키 없음";
        case BalanceError::BadKey: return "키 형식 오류";
        case BalanceError::Auth: return "인증 실패";
        case BalanceError::Suspended: return "계정 정지";
        case BalanceError::RateLimited: return "요청 제한";
        case BalanceError::Server: return "서버 일시 불가";
        case BalanceError::Network: return "연결 실패·시간 초과";
        case BalanceError::Format: return "응답 형식 오류";
        default: return {};
    }
}

struct BalanceResult { BalanceError err = BalanceError::None; BalanceData data; long retryAfterSec = -1; };

// 문서의 오류: 400·401·403·429·503. 그 밖의 5xx 는 서버 일시 불가, 나머지(리디렉션 포함)는 응답 형식 오류로 본다. 본문은 200 에서만 읽고 버린다.
inline BalanceResult interpretBalance(const HttpResponse& r) {
    BalanceResult o;
    if (r.err != HttpResponse::Err::None) o.err = BalanceError::Network;
    else if (r.status == 200) { if (!parseBalance(r.body, o.data)) o.err = BalanceError::Format; }
    else if (r.status == 401) o.err = BalanceError::Auth;
    else if (r.status == 403) o.err = BalanceError::Suspended;
    else if (r.status == 429) { o.err = BalanceError::RateLimited; o.retryAfterSec = r.retryAfterSec; }
    else if (r.status >= 500) { o.err = BalanceError::Server; o.retryAfterSec = r.retryAfterSec; }
    else o.err = BalanceError::Format;
    return o;
}

// 한 번의 조회. keyFn 은 호출마다 키를 돌려준다. 키가 없거나 형식이 틀리면 HTTP 를 부르지 않는다. get 은 Authorization 값을 받아 GET 한다.
inline BalanceResult queryBalance(const std::function<std::string()>& keyFn, const std::function<HttpResponse(const std::string&)>& get) {
    BalanceResult o;
    try {
        const std::string key = keyFn();
        if (key.empty()) { o.err = BalanceError::NoKey; return o; }
        if (!validApiKey(key)) { o.err = BalanceError::BadKey; return o; }
        return interpretBalance(get("Bearer " + key));
    } catch (const std::exception&) { o.err = BalanceError::Network; return o; }
}

inline BalanceResult mockBalance(bool fail) {  // --mock·--mock-fail: 조회하지 않고 화면 확인용 값만 만든다
    BalanceResult o;
    if (fail) o.err = BalanceError::Server;
    else { o.data.purchased = {true, 25.0}; o.data.included = {true, 72.5}; o.data.allowance = {true, 100.0}; }
    return o;
}

// 조회 주기와 마지막 값. 보이는 동안에만, 시작 시각 기준 1분에 한 번 이하. 429 등의 Retry-After 가 더 길면 그만큼 쉰다.
// 상태는 이 실행의 메모리에만 있다(앱을 다시 실행하면 처음부터다).
struct BalanceTracker {
    static constexpr long long kIntervalMs = 60000;
    static constexpr long kMaxRetrySec = 86400;
    bool inFlight = false, started = false, hasData = false;
    long long nextMs = 0, successMs = 0, shownMs = 0;
    BalanceData data;
    std::string successTime;
    BalanceError error = BalanceError::None;
    bool due(long long nowMs, bool visible) const { return visible && !inFlight && (!started || nowMs >= nextMs); }
    void begin(long long nowMs) { inFlight = true; started = true; nextMs = nowMs + kIntervalMs; }
    void finish(const BalanceResult& r, long long nowMs, const std::string& wallTime) {
        inFlight = false;
        error = r.err;
        if (r.err == BalanceError::None) { data = r.data; hasData = true; successTime = wallTime; successMs = nowMs; }
        if (r.retryAfterSec > 0) {
            const long long until = nowMs + static_cast<long long>(r.retryAfterSec < kMaxRetrySec ? r.retryAfterSec : kMaxRetrySec) * 1000;
            if (until > nextMs) nextMs = until;
        }
    }
    void shown(long long nowMs) { shownMs = nowMs; }  // 창을 열 때마다 부른다
    // 창을 열었을 때 이미 1분 이상 지난 값이고 새 결과가 아직 없으면 오래된 값이다. 실패한 경우는 "갱신 실패"로 따로 구분한다.
    bool stale() const { return hasData && error == BalanceError::None && successMs < shownMs && shownMs - successMs >= kIntervalMs; }
};

// ---- 화면 행 ----
struct Row { std::string label, value; Level level = Level::Normal; };  // label 이 비면 앞 항목의 이어지는 줄

inline std::vector<Row> overlayRows(const PcSnapshot& pc, const BalanceTracker& bal, const TokenTally& tokens, bool mock) {
    std::vector<Row> rows;
    const std::string failed = "읽기 실패";
    auto fixed1 = [](double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return std::string(b); };
    if (!pc.ready) rows.push_back({"", "측정 중…", Level::Dim});
    else {
        rows.push_back(pc.cpu < 0 ? Row{"CPU", failed, Level::Dim} : Row{"CPU", std::to_string(pc.cpu) + "%", loadLevel(pc.cpu)});
        rows.push_back(pc.ramPercent < 0 ? Row{"RAM", failed, Level::Dim}
                       : Row{"RAM", std::to_string(pc.ramPercent) + "%   " + fixed1(pc.ramUsedGb) + " / " + fixed1(pc.ramTotalGb) + " GB", loadLevel(pc.ramPercent)});
        if (pc.gpu == PcSnapshot::Gpu::Ok) rows.push_back({"GPU", std::to_string(pc.gpuTemp) + "°C", tempLevel(pc.gpuTemp)});
        else rows.push_back({"GPU", pc.gpu == PcSnapshot::Gpu::ReadFail ? "센서 없음(읽기 실패)" : "센서 없음", Level::Dim});
        rows.push_back(pc.diskFreeGb < 0 ? Row{"DISK", failed, Level::Dim}
                       : Row{"DISK", std::string(1, pc.drive) + ": " + std::to_string(static_cast<long long>(pc.diskFreeGb)) + " GB 남음", diskLevel(pc.diskFreeGb)});
        if (!pc.at.empty()) rows.push_back({"측정", pc.at, Level::Dim});
    }

    const std::string tag = mock ? "[모의] " : "";
    if (!bal.hasData) {
        if (bal.error == BalanceError::None) rows.push_back({"크레딧", tag + "조회 중…", Level::Dim});
        else {
            rows.push_back({"크레딧", tag + "조회 불가", Level::Warm});
            rows.push_back({"", balanceErrorText(bal.error), Level::Warm});
        }
    } else {
        const BalanceData& d = bal.data;
        rows.push_back({"크레딧", tag + (d.purchased.has ? "구매 " + formatUsd(d.purchased.value) : std::string("구매: 응답에 없음")), d.purchased.has ? Level::Normal : Level::Dim});
        if (d.legacy) {  // 값은 남은 비율이다. 둘 다 있으면 "남음"을 한 번, 하나만 있으면 그 값에 붙인다
            const bool both = d.session.has && d.weekly.has;
            auto pct = [both](const Amount& a) { return a.has ? std::to_string(static_cast<int>(a.value + 0.5)) + "%" + (both ? "" : " 남음") : std::string("응답에 없음"); };
            rows.push_back({"", "세션 " + pct(d.session) + " · 주간 " + pct(d.weekly) + (both ? " 남음" : ""), Level::Normal});
        }
        if (d.included.has) rows.push_back({"", "포함 " + formatUsd(d.included.value) + (d.allowance.has ? " / " + formatUsd(d.allowance.value) : std::string()), Level::Normal});
        else if (!d.legacy) rows.push_back({"", "포함: 응답에 없음", Level::Dim});
        rows.push_back({"", "마지막 확인 " + bal.successTime, Level::Dim});
        if (bal.stale()) rows.push_back({"", "오래된 값(새로 확인 중)", Level::Warm});
        if (bal.error != BalanceError::None) {
            rows.push_back({"", "갱신 실패(이전 값)", Level::Warm});
            rows.push_back({"", balanceErrorText(bal.error), Level::Warm});
        }
    }

    rows.push_back({"토큰", "이번 실행 토큰(추정)", Level::Dim});
    rows.push_back({"", "입력 " + formatCount(tokens.in) + " · 출력 " + formatCount(tokens.out), Level::Normal});
    if (tokens.missing) rows.push_back({"", "값 없는 응답 " + std::to_string(tokens.missing) + "건(합산 제외)", Level::Dim});
    return rows;
}

// ---- 단축키 ----
constexpr const char* kDefaultHotkey = "Ctrl+Alt+O";
constexpr unsigned kModAlt = 1, kModControl = 2, kModShift = 4, kModWin = 8;  // Win32 MOD_* 와 같은 값

struct Hotkey { unsigned mods = 0, vk = 0; std::string name; };

// "Ctrl+Alt+O" 꼴. 보조 키(Ctrl, Alt, Shift, Win) 중 Ctrl·Alt·Win 이 하나는 있어야 하고, 키는 A~Z, 0~9, F1~F24 하나다. 대소문자·공백은 무시한다.
inline bool parseHotkey(const std::string& text, Hotkey& out, std::string& why) {
    Hotkey k; std::string key;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('+', pos); if (end == std::string::npos) end = text.size();
        std::string t;
        for (size_t i = pos; i < end; ++i) { const char c = text[i]; if (c != ' ' && c != '\t') t += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); }
        pos = end + 1;
        const unsigned mod = t == "ctrl" || t == "control" ? kModControl : t == "alt" ? kModAlt : t == "shift" ? kModShift : t == "win" ? kModWin : 0;
        if (t.empty()) { why = "단축키 형식이 비었어. 예: Ctrl+Alt+O"; return false; }
        if (mod) {
            if (k.mods & mod) { why = "같은 보조 키가 두 번 있어."; return false; }
            k.mods |= mod; continue;
        }
        if (k.vk) { why = "키는 하나만 쓸 수 있어."; return false; }
        if (t.size() == 1 && ((t[0] >= 'a' && t[0] <= 'z') || (t[0] >= '0' && t[0] <= '9'))) {
            key = std::string(1, static_cast<char>(t[0] >= 'a' ? t[0] - 'a' + 'A' : t[0])); k.vk = static_cast<unsigned char>(key[0]); continue;
        }
        if (t.size() >= 2 && t.size() <= 3 && t[0] == 'f' && t.find_first_not_of("0123456789", 1) == std::string::npos && t[1] != '0') {
            const int n = std::atoi(t.c_str() + 1);
            if (n >= 1 && n <= 24) { key = "F" + std::to_string(n); k.vk = 0x70u + static_cast<unsigned>(n - 1); continue; }
        }
        if (t == "enter") { key = "Enter"; k.vk = 0x0D; continue; }  // VK_RETURN(숫자판 Enter 포함)
        why = "알 수 없는 키가 있어. Ctrl, Alt, Shift, Win 과 A~Z, 0~9, F1~F24, Enter 만 써.";
        return false;
    }
    if (!k.vk) { why = "보조 키만 있고 키가 없어. 예: Ctrl+Alt+O"; return false; }
    if (!(k.mods & (kModControl | kModAlt | kModWin))) { why = "Ctrl, Alt, Win 중 하나는 있어야 해(입력을 가로채지 않게)."; return false; }
    if (k.mods & kModControl) k.name += "Ctrl+";
    if (k.mods & kModAlt) k.name += "Alt+";
    if (k.mods & kModShift) k.name += "Shift+";
    if (k.mods & kModWin) k.name += "Win+";
    k.name += key;
    out = k;
    return true;
}

// RegisterHotKey 실패 안내. 1409 = ERROR_HOTKEY_ALREADY_REGISTERED
inline std::string hotkeyFailureMessage(const std::string& name, unsigned long error) {
    const std::string tail = " --overlay-hotkey=<조합> 으로 바꿀 수 있어. 채팅은 그대로 동작해.";
    if (error == 1409) return "오버레이 단축키 " + name + " 는 다른 프로그램이 이미 쓰고 있어 등록하지 못했어." + tail;
    return "오버레이 단축키 " + name + " 를 등록하지 못했어(오류 " + std::to_string(error) + ")." + tail;
}

}  // namespace overlay
