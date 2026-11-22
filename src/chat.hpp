#pragma once
// 대화 처리 경계: 입력 텍스트 -> 성공 응답 또는 실패. 공급자는 주입한다(모의 공급자 또는 Ollama Cloud 공급자).
#include <cstdio>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "persona.hpp"

// 응답 메타정보(/debug 용). 메모리에만 있다. 응답에 없는 필드는 -1 또는 빈 문자열이고 /debug 에서 "없음"으로 적힌다.
struct ResponseMeta {
    std::string doneReason;
    long long evalCount = -1, promptEvalCount = -1;
    size_t contentLen = 0;  // 응답 content 의 바이트 길이(화면 상한으로 자르기 전)
    std::string time;       // 응답 시각. 명령 처리 계층이 채운다
};

// ok=false 이면 text 는 사용자에게 보일 실패 사유. system=true 이면 앱이 직접 만든 "시스템 안내"(모델 응답이 아님).
struct ChatResult { bool ok; std::string text; bool system = false; ResponseMeta meta; };

struct ChatProvider {
    virtual ~ChatProvider() = default;
    virtual ChatResult reply(const std::string& input) = 0;
    virtual void clearContext() {}  // 메모리의 최근 맥락을 지운다(/reset). 맥락이 없는 공급자는 할 일이 없다
};

// 모의 공급자. fail=true 이면 항상 실패한다(--mock-fail).
struct MockProvider : ChatProvider {
    explicit MockProvider(bool fail) : fail_(fail) {}
    ChatResult reply(const std::string& input) override {
        if (fail_) return {false, "모의 실패: 응답을 만들지 못했어."};
        return {true, "(모의 응답) \"" + input + "\"을 받았어."};
    }
private:
    bool fail_;
};

inline std::string jsonEscape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += static_cast<char>(c);  // UTF-8 바이트는 그대로 둔다
    }
    return o;
}

// ---- Ollama Cloud 공급자 ----
// HTTP 계층은 주입한다. 자동 검사는 가짜 계층을, 실제 실행은 winhttp.hpp 의 WinHttpTransport 를 쓴다.
struct HttpResponse {
    enum class Err { None, Connect, Timeout } err = Err::None;  // None 이 아니면 status/body 는 무의미
    int status = 0;
    std::string body;
};

struct HttpTransport {
    virtual ~HttpTransport() = default;
    // authorization 은 Authorization 헤더 값 전체("Bearer ..."). 구현은 이 값을 기록·출력하지 않는다.
    virtual HttpResponse post(const std::string& authorization, const std::string& jsonBody) = 0;
};

constexpr const char* kOllamaModel = "gpt-oss:120b";  // 직접 API(ollama.com/api/tags 목록)의 식별자
constexpr size_t kMaxKeyBytes = 256;                  // 이보다 긴 키는 형식 오류로 본다
constexpr size_t kMaxReplyBytes = 8000;               // 화면에 보낼 응답 길이 상한

// 응답 JSON 의 최상위 done_reason, eval_count, prompt_eval_count 만 읽는다(메타정보). 없으면 그대로 둔다. 파싱 실패는 무시한다.
inline void extractMeta(const std::string& j, ResponseMeta& m) {
    size_t i = 0; int depth = 0;
    auto ws = [&](size_t k) { while (k < j.size() && (j[k] == ' ' || j[k] == '\n' || j[k] == '\r' || j[k] == '\t')) ++k; return k; };
    while (i < j.size()) {
        char c = j[i];
        if (c == '"') {
            std::string str; ++i;
            while (i < j.size() && j[i] != '"') { if (j[i] == '\\' && i + 1 < j.size()) { str += j[i + 1]; i += 2; } else str += j[i++]; }
            ++i;  // 닫는 따옴표
            if (depth != 1) continue;
            size_t k = ws(i);
            if (k >= j.size() || j[k] != ':') continue;  // 키가 아니라 값인 문자열
            k = ws(k + 1);
            if (str == "done_reason" && k < j.size() && j[k] == '"') {
                size_t e = j.find('"', k + 1); if (e != std::string::npos) m.doneReason = j.substr(k + 1, e - k - 1);
            } else if ((str == "eval_count" || str == "prompt_eval_count") && k < j.size() && j[k] >= '0' && j[k] <= '9') {
                long long v = 0; for (; k < j.size() && j[k] >= '0' && j[k] <= '9' && v < 1000000000000LL; ++k) v = v * 10 + (j[k] - '0');
                (str == "eval_count" ? m.evalCount : m.promptEvalCount) = v;
            }
            continue;
        }
        if (c == '{' || c == '[') ++depth; else if (c == '}' || c == ']') --depth;
        ++i;
    }
}

// 응답 JSON 에서 message.content(문자열)를 꺼낸다. thinking 등 다른 필드는 값만 건너뛰고 읽지 않는다. 실패하면 false.
inline bool extractContent(const std::string& j, std::string& out) {
    size_t i = 0;
    auto ws = [&] { while (i < j.size() && (j[i] == ' ' || j[i] == '\n' || j[i] == '\r' || j[i] == '\t')) ++i; };
    auto hex4 = [&](unsigned& v) {
        if (i + 4 > j.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = j[i++]; v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    };
    auto putUtf8 = [](std::string& o, unsigned cp) {
        if (cp < 0x80) o += static_cast<char>(cp);
        else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    };
    auto str = [&](std::string& o) {  // i 는 여는 따옴표 위치
        if (i >= j.size() || j[i] != '"') return false;
        ++i; o.clear();
        while (i < j.size()) {
            char c = j[i++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (i >= j.size()) return false;
            char e = j[i++];
            switch (e) {
                case '"': case '\\': case '/': o += e; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    unsigned cp; if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00) {  // 서로게이트 쌍
                        unsigned lo;
                        if (i + 1 >= j.size() || j[i] != '\\' || j[i + 1] != 'u') return false;
                        i += 2; if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) return false;
                    putUtf8(o, cp); break;
                }
                default: return false;
            }
        }
        return false;
    };
    std::function<bool(int)> skip = [&](int depth) {  // 값 하나를 건너뛴다
        if (depth > 32) return false;
        ws(); if (i >= j.size()) return false;
        char c = j[i];
        if (c == '"') { std::string t; return str(t); }
        if (c == '{' || c == '[') {
            char close = c == '{' ? '}' : ']'; ++i; ws();
            if (i < j.size() && j[i] == close) { ++i; return true; }
            for (;;) {
                if (c == '{') { std::string k; ws(); if (!str(k)) return false; ws(); if (i >= j.size() || j[i++] != ':') return false; }
                if (!skip(depth + 1)) return false;
                ws(); if (i >= j.size()) return false;
                if (j[i] == ',') { ++i; continue; }
                if (j[i] == close) { ++i; return true; }
                return false;
            }
        }
        size_t st = i;  // 숫자, true, false, null
        while (i < j.size() && j[i] != ',' && j[i] != '}' && j[i] != ']' && j[i] != ' ' && j[i] != '\n' && j[i] != '\r' && j[i] != '\t') ++i;
        return i > st;
    };
    // 객체를 돌며 want 키의 값 위치에서 fn 을 호출한다. 다른 키는 건너뛴다.
    auto member = [&](const char* want, const std::function<bool()>& fn) {
        ws(); if (i >= j.size() || j[i] != '{') return false;
        ++i; ws(); if (i < j.size() && j[i] == '}') return false;
        for (;;) {
            std::string k; ws(); if (!str(k)) return false; ws();
            if (i >= j.size() || j[i++] != ':') return false;
            ws();
            if (k == want) return fn();
            if (!skip(0)) return false;
            ws(); if (i >= j.size() || j[i] != ',') return false;
            ++i;
        }
    };
    return member("message", [&] { return member("content", [&] { return str(out); }); });
}

constexpr size_t kMaxHistoryMessages = 10;  // 최근 맥락: 사용자·응답 합계. 새 입력은 따로 더해진다
constexpr size_t kMaxContextBytes = 24000;  // 맥락 + 새 입력의 합 상한(시스템 메시지 제외). 넘으면 오래된 쌍부터 뺀다

// 실제 공급자. keyFn 은 호출마다 API 키를 돌려준다(환경 변수 OLLAMA_API_KEY). 키는 요청 헤더 외에는 어디에도 쓰지 않는다.
// persona 는 시작할 때 읽은 인격 상태다. 실패 상태면 호출하지 않고 구분된 실패를 돌려준다. system 이 비어 있으면 시스템 메시지를 보내지 않는다.
// 맥락은 메모리에만 둔다. 성공한 주고받기(사용자 입력, 응답)만 쌓는다.
struct OllamaProvider : ChatProvider {
    OllamaProvider(HttpTransport& http, std::function<std::string()> keyFn, PersonaState persona = {})
        : http_(http), keyFn_(std::move(keyFn)), persona_(std::move(persona)) {}
    ChatResult reply(const std::string& input) override {
        if (!persona_.ok()) return {false, personaErrorText(persona_.err)};
        std::string key = keyFn_();
        if (key.empty()) return {false, "키 없음: 환경 변수 OLLAMA_API_KEY 또는 %APPDATA%\\Suzune\\key.env 파일에 키를 넣어."};
        if (key.size() > kMaxKeyBytes) return {false, "인증 실패: API 키 형식이 올바르지 않아."};
        for (unsigned char c : key) if (c <= 0x20 || c >= 0x7F) return {false, "인증 실패: API 키 형식이 올바르지 않아."};
        std::string msgs;  // messages 배열의 내용: 시스템, 최근 맥락, 새 입력
        if (!persona_.system.empty()) msgs += "{\"role\":\"system\",\"content\":\"" + jsonEscape(persona_.system) + "\"},";
        {
            std::lock_guard<std::mutex> lk(mu_);
            size_t bytes = input.size(), first = 0;
            for (const auto& m : history_) bytes += m.second.size();
            while (first < history_.size() && (history_.size() - first > kMaxHistoryMessages || bytes > kMaxContextBytes)) {
                bytes -= history_[first].second.size() + history_[first + 1].second.size(); first += 2;  // 쌍 단위로 뺀다
            }
            for (size_t i = first; i < history_.size(); ++i)
                msgs += std::string("{\"role\":\"") + history_[i].first + "\",\"content\":\"" + jsonEscape(history_[i].second) + "\"},";
        }
        msgs += "{\"role\":\"user\",\"content\":\"" + jsonEscape(input) + "\"}";
        std::string body = std::string("{\"model\":\"") + kOllamaModel + "\",\"stream\":false,\"messages\":[" + msgs + "]}";
        HttpResponse r = http_.post("Bearer " + key, body);  // 재시도하지 않는다. 대체 모델도 없다.
        using E = HttpResponse::Err;
        if (r.err == E::Timeout) return {false, "시간 초과: 응답이 너무 늦어."};
        if (r.err == E::Connect) return {false, "연결 실패: 서버에 닿지 못했어."};
        if (r.status == 401 || r.status == 403) return {false, "인증 실패: API 키를 확인해."};
        if (r.status == 402) return {false, "잔액 부족: Ollama 크레딧을 확인해."};  // 서버 본문·키는 내보내지 않는다
        if (r.status == 429) return {false, "한도 초과: 사용 한도에 도달했어."};
        if (r.status != 200) return {false, "서버 오류: 응답 코드 " + std::to_string(r.status) + "."};
        std::string text;
        if (!extractContent(r.body, text) || text.empty()) return {false, "응답 형식 오류: 응답을 읽지 못했어."};
        ResponseMeta meta; extractMeta(r.body, meta); meta.contentLen = text.size();
        if (text.size() > kMaxReplyBytes) {  // UTF-8 문자 중간에서 자르지 않는다
            size_t n = kMaxReplyBytes;
            while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
            text.resize(n);
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            history_.emplace_back("user", input); history_.emplace_back("assistant", text);
            while (history_.size() > kMaxHistoryMessages) history_.erase(history_.begin(), history_.begin() + 2);
        }
        ChatResult ok{true, text}; ok.meta = meta; return ok;
    }
    void clearContext() override { std::lock_guard<std::mutex> lk(mu_); history_.clear(); }
private:
    HttpTransport& http_;
    std::function<std::string()> keyFn_;
    PersonaState persona_;
    std::mutex mu_;
    std::vector<std::pair<std::string, std::string>> history_;  // (role, content). 항상 user, assistant 쌍이라 짝수 개
};

constexpr size_t kMaxInputBytes = 4000;

inline ChatResult handleChat(ChatProvider& provider, const std::string& input) {
    if (input.empty()) return {false, "빈 메시지는 보낼 수 없어."};
    if (input.size() > kMaxInputBytes) return {false, "메시지가 너무 길어."};
    try { return provider.reply(input); }
    catch (const std::exception&) { return {false, "응답 처리 중 오류가 났어."}; }
}
