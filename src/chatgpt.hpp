#pragma once
// ChatGPT 구독 공급자(Issue #77). #66 확인 도구(tools/chatgpt-probe)의 로그인·응답 읽기를 제품(C++)에 옮겼다. 새 의존성 없이 Windows 기본 라이브러리만 쓴다.
// - 로그인: 동적 등록(dynamic_agent_client), PKCE(S256), state, nonce, 127.0.0.1 콜백, ID 토큰 서명(RS256/ES256, BCrypt)·iss·aud·exp·nonce·sub, 권한 범위 확인.
// - 저장: 갱신 토큰과 등록 정보(설치 식별자, 발급 client ID)만 DPAPI(현재 Windows 계정)로 암호화해 파일 하나에 둔다. 접근 토큰·ID 토큰·인증 코드는 메모리에만 있다.
// - 응답: Responses API, instructions=시스템 글, store:false, stream:true. response.completed 를 받아야 성공이다. 재시도·다른 공급자로의 전환은 없다.
// 토큰·코드·계정 식별자·서버 오류 설명 글은 화면·로그·/debug 에 내지 않는다. 서버 값은 식별자 모양(safeCode)일 때만 보인다. 설명: docs/operations/chatgpt-connect.md
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "chat.hpp"
#include "deepsearch.hpp"
#include "json.hpp"
#include "winhttp.hpp"
#pragma comment(lib, "bcrypt")
#pragma comment(lib, "crypt32")
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "winhttp")

namespace chatgpt {

namespace fs = std::filesystem;

// 공식 문서(developers.openai.com/siwc)의 주소. 제품은 이 값만 쓴다. 다른 값은 자동 검사의 가짜 서버(127.0.0.1)용이다.
struct Endpoints { std::string issuer, authorize, token, jwks, models, responses; };
inline Endpoints official() {
    return {"https://auth.openai.com", "https://auth.openai.com/api/accounts/authorize", "https://auth.openai.com/api/accounts/oauth/token",
            "https://auth.openai.com/.well-known/jwks.json", "https://api.openai.com/v1/models", "https://api.openai.com/v1/responses"};
}
constexpr const char* kResource = "https://api.openai.com/v1";
constexpr const char* kScope = "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct";
constexpr const char* kPlanScope = "chatgpt.tokens.use.direct";
constexpr const char* kAppName = "Suzune";
constexpr const char* kDynamicClient = "dynamic_agent_client";
constexpr unsigned kLoginTimeoutMs = 300000;  // 브라우저에서 허용할 때까지 기다리는 시간
constexpr unsigned kRequestTimeoutMs = 60000;  // 요청 하나의 전체 시간 상한(제품의 다른 호출과 같다)

// ---- 작은 도구 ----
// 서버가 준 글은 식별자 모양일 때만 보인다(자유 글에는 개인 정보가 있을 수 있다).
inline bool safeCode(const std::string& v) {
    if (v.empty() || v.size() > 80) return false;
    for (unsigned char c : v) if (!(isalnum(c) || c == '_' || c == '.' || c == ':' || c == '/' || c == '-')) return false;
    return true;
}
inline std::string safe(const std::string& v) { return safeCode(v) ? v : std::string(); }
inline bool validClientId(const std::string& v) {
    if (v.empty() || v.size() > 200 || v == kDynamicClient) return false;
    for (unsigned char c : v) if (!(isalnum(c) || c == '_' || c == '-')) return false;
    return true;
}
// 헤더·폼에 넣을 토큰: 보이는 ASCII 만, 16 KiB 이하
inline bool validToken(const std::string& v) {
    if (v.empty() || v.size() > 16384) return false;
    for (unsigned char c : v) if (c <= 0x20 || c >= 0x7F) return false;
    return true;
}

inline std::string b64url(const std::string& raw) {
    static const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string o; size_t i = 0;
    for (; i + 2 < raw.size(); i += 3) {
        const unsigned v = (static_cast<unsigned char>(raw[i]) << 16) | (static_cast<unsigned char>(raw[i + 1]) << 8) | static_cast<unsigned char>(raw[i + 2]);
        o += a[v >> 18]; o += a[(v >> 12) & 63]; o += a[(v >> 6) & 63]; o += a[v & 63];
    }
    if (i + 1 == raw.size()) { const unsigned v = static_cast<unsigned char>(raw[i]) << 16; o += a[v >> 18]; o += a[(v >> 12) & 63]; }
    else if (i + 2 == raw.size()) { const unsigned v = (static_cast<unsigned char>(raw[i]) << 16) | (static_cast<unsigned char>(raw[i + 1]) << 8); o += a[v >> 18]; o += a[(v >> 12) & 63]; o += a[(v >> 6) & 63]; }
    return o;
}
inline bool unb64url(const std::string& s, std::string& out) {
    out.clear(); unsigned v = 0; int bits = 0;
    for (char c : s) {
        int d;
        if (c >= 'A' && c <= 'Z') d = c - 'A'; else if (c >= 'a' && c <= 'z') d = c - 'a' + 26; else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '-' || c == '+') d = 62; else if (c == '_' || c == '/') d = 63; else if (c == '=') break; else return false;
        v = (v << 6) | static_cast<unsigned>(d); bits += 6;
        if (bits >= 8) { bits -= 8; out += static_cast<char>((v >> bits) & 0xFF); }
    }
    return true;
}
inline std::string randomBytes(size_t n) {
    std::string r(n, '\0');
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(r.data()), static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return {};
    return r;
}
inline std::string sha256(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr; std::string out(32, '\0');
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) return {};
    const bool ok = BCRYPT_SUCCESS(BCryptHash(alg, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), static_cast<ULONG>(data.size()), reinterpret_cast<PUCHAR>(out.data()), 32));
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok ? out : std::string();
}
inline std::string urlEncode(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += static_cast<char>(c);
        else { char b[4]; std::snprintf(b, sizeof b, "%%%02X", c); o += b; }
    }
    return o;
}
inline std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') o += ' ';
        else if (s[i] == '%' && i + 2 < s.size() && isxdigit(static_cast<unsigned char>(s[i + 1])) && isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            o += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)); i += 2;
        } else o += s[i];
    }
    return o;
}
using Params = std::vector<std::pair<std::string, std::string>>;
inline std::string form(const Params& p) {
    std::string o;
    for (const auto& kv : p) o += (o.empty() ? "" : "&") + urlEncode(kv.first) + "=" + urlEncode(kv.second);
    return o;
}
// 같은 이름이 여러 번이면 첫 값. has 는 이름이 있었는지(빈 값과 구분)
struct Query {
    Params items;
    const std::string* find(const char* k) const { for (const auto& kv : items) if (kv.first == k) return &kv.second; return nullptr; }
    std::string get(const char* k) const { const std::string* v = find(k); return v ? *v : std::string(); }
};
inline Query parseQuery(const std::string& q) {
    Query out;
    for (size_t pos = 0; pos <= q.size() && !q.empty();) {
        size_t end = q.find('&', pos); if (end == std::string::npos) end = q.size();
        const std::string part = q.substr(pos, end - pos);
        if (!part.empty()) { const size_t eq = part.find('='); out.items.emplace_back(urlDecode(part.substr(0, eq)), eq == std::string::npos ? std::string() : urlDecode(part.substr(eq + 1))); }
        pos = end + 1;
    }
    return out;
}
inline std::string uuid4() {
    std::string r = randomBytes(16); if (r.size() != 16) return {};
    r[6] = static_cast<char>((r[6] & 0x0F) | 0x40); r[8] = static_cast<char>((r[8] & 0x3F) | 0x80);
    std::string o; char b[3];
    for (int i = 0; i < 16; ++i) { if (i == 4 || i == 6 || i == 8 || i == 10) o += '-'; std::snprintf(b, sizeof b, "%02x", static_cast<unsigned char>(r[i])); o += b; }
    return "urn:uuid:" + o;
}

// ---- HTTP: 주소를 받아 보내는 계층. 자동 검사는 가짜 계층을, 제품은 WinHttpWeb 을 쓴다 ----
struct Web {
    virtual ~Web() = default;
    // headers 는 "이름: 값" 줄들(\r\n 구분). 리디렉션은 따라가지 않는다. 구현은 헤더·본문을 기록·출력하지 않는다.
    virtual HttpResponse send(const std::string& method, const std::string& url, const std::string& headers, const std::string& body) = 0;
    // 오는 대로 받는 요청(Issue #158). 이것을 따로 만들지 않은 구현(가짜)은 다 받은 뒤 한 번에 넘긴다.
    virtual HttpResponse stream(const std::string& method, const std::string& url, const std::string& headers, const std::string& body, Flow& flow) { return flow.whole(send(method, url, headers, body)); }
};

struct WinHttpWeb : Web {
    unsigned timeoutMs = kRequestTimeoutMs;
    HttpResponse send(const std::string& method, const std::string& url, const std::string& headers, const std::string& body) override { return exchange(method, url, headers, body, nullptr); }
    HttpResponse stream(const std::string& method, const std::string& url, const std::string& headers, const std::string& body, Flow& flow) override { return exchange(method, url, headers, body, &flow); }
private:
    HttpResponse exchange(const std::string& method, const std::string& url, const std::string& headers, const std::string& body, Flow* flow) {
        WinHttpTransport::Target t; t.timeoutMs = timeoutMs;
        std::string rest;
        if (url.rfind("https://", 0) == 0) { t.secure = true; t.port = INTERNET_DEFAULT_HTTPS_PORT; rest = url.substr(8); }
        else if (url.rfind("http://", 0) == 0) { t.secure = false; t.port = INTERNET_DEFAULT_HTTP_PORT; rest = url.substr(7); }
        else { HttpResponse r; r.err = HttpResponse::Err::Connect; return r; }
        const size_t slash = rest.find('/');
        std::string host = rest.substr(0, slash), path = slash == std::string::npos ? "/" : rest.substr(slash);
        const size_t colon = host.find(':');
        if (colon != std::string::npos) { t.port = static_cast<INTERNET_PORT>(std::stoi(host.substr(colon + 1))); host.resize(colon); }
        t.host.assign(host.begin(), host.end()); t.path.assign(path.begin(), path.end());  // 주소는 ASCII 다(공식 주소·127.0.0.1)
        const std::wstring m(method.begin(), method.end());
        return WinHttpTransport(t).request(m.c_str(), headers, body, flow);
    }
};

// ---- 실패 ----
// reason 은 앱이 정한 이름, code 는 서버의 오류 코드(식별자 모양일 때만), status 는 HTTP 상태
struct Fail { std::string reason, code; int status = 0; };

inline std::string reasonText(const std::string& reason) {
    static const std::pair<const char*, const char*> t[] = {
        {"not_connected", "연결 안 됨: 연결 화면에서 ChatGPT 로그인을 해."},
        {"store_broken", "저장한 연결 정보를 읽지 못했어. 연결 화면에서 연결을 해제하고 다시 로그인해."},
        {"store_write", "연결 정보를 저장하지 못했어."},
        {"login_busy", "이미 로그인 중이야. 브라우저 창을 확인해."},
        {"listen_failed", "로그인 응답을 받을 로컬 주소를 열지 못했어."},
        {"access_denied", "거절: 브라우저에서 허용하지 않았어."},
        {"authorization_error", "로그인·허용 화면이 오류를 돌려줬어."},
        {"state_mismatch", "확인 실패(state): 이번 로그인이 보낸 요청의 응답이 아니야."},
        {"login_timeout", "시간 초과: 정해진 시간 안에 브라우저에서 응답이 없었어."},
        {"login_cancelled", "로그인을 멈췄어: 연결 해제가 눌렸어. 저장한 것은 없어."},
        {"registration_incomplete", "등록 미완료: 발급 client ID 가 오지 않았어."},
        {"client_id_mismatch", "확인 실패: 저장한 client ID 와 다른 값이 왔어."},
        {"code_missing", "인증 코드가 오지 않았어."},
        {"token_error", "토큰 교환이 거절됐어."},
        {"token_unexpected", "토큰 응답 형식이 문서와 달라."},
        {"jwks_error", "ID 토큰 확인용 공개 키를 받지 못했어."},
        {"id_token_invalid", "ID 토큰 확인 실패."},
        {"scope_missing", "권한 범위 없음: ChatGPT 요금제 사용 권한(chatgpt.tokens.use.direct)을 받지 못했어."},
        {"refresh_failed", "인증 만료: 연결을 갱신하지 못했어. 연결 화면에서 다시 로그인해."},
        {"auth_expired", "인증 만료: 다시 보내 봐. 계속되면 연결 화면에서 다시 로그인해."},
        {"http_error", "요청이 거절됐어."},
        {"models_unexpected", "모델 목록 형식이 문서와 달라."},
        {"models_empty", "목록에 보이는 모델이 없어."},
        {"model_missing", "모델 미선택: 연결 화면에서 모델을 골라."},
        {"response_failed", "응답 생성 실패."},
        {"response_incomplete", "응답이 끝까지 생성되지 않았어."},
        {"stream_incomplete", "완료 신호(response.completed) 없이 응답이 끝났어."},
        {"response_empty", "응답 글이 비어 있어."},
        {"timeout", "시간 초과: 응답이 너무 늦어."},
        {"network", "연결 실패: 서버에 닿지 못했어."},
    };
    for (const auto& p : t) if (reason == p.first) return p.second;
    return "ChatGPT 연결 처리 중 오류가 났어.";
}

// 사용자에게 보일 사유. 공식 문서의 오류 코드 > 상태 코드 > 앱 사유 순으로 고른다. 서버의 설명 글은 넣지 않는다.
inline std::string failText(const Fail& f) {
    static const std::pair<const char*, const char*> codes[] = {
        {"subscription_sharing_user_not_eligible", "거절(대상 아님): 이 계정·작업 공간·정책에서는 ChatGPT 요금제 사용을 할 수 없어."},
        {"subscription_sharing_usage_limit_exceeded", "한도: ChatGPT 설정의 연결된 앱 한도나 요금제 한도에 닿았어."},
        {"subscription_sharing_usage_unavailable", "사용량을 지금 확인할 수 없대(일시적일 수 있어)."},
        {"subscription_sharing_unsupported_capability", "지원하지 않는 요청 항목 또는 모델이야."},
        {"subscription_sharing_route_not_supported", "이 호출 경로는 지원하지 않는대."},
        {"subscription_sharing_invalid_user", "사용자 확인 실패."},
        {"subscription_sharing_user_unavailable", "사용자 정보를 지금 확인할 수 없대."},
        {"chatpass_v2_scope_not_authorized", "받은 권한이 이 작업을 허용하지 않아."},
        {"chatpass_v2_invalid_authorization_context", "받은 권한이 이 작업을 허용하지 않아."},
    };
    std::string text;
    for (const auto& c : codes) if (f.code == c.first) text = c.second;
    if (text.empty() && (f.reason == "http_error" || f.reason == "auth_expired")) {
        if (f.status == 401) text = reasonText("auth_expired");
        else if (f.status == 403) text = "거절(대상 아님 또는 정책 거절).";
        else if (f.status == 429) text = "한도 초과: 사용 한도에 닿았어.";
        else if (f.status == 503) text = "이 경로를 지금 쓸 수 없대(일시적일 수 있어).";
    }
    if (text.empty()) text = reasonText(f.reason);
    std::string detail;
    if (f.status) detail += "HTTP " + std::to_string(f.status);
    if (!f.code.empty()) detail += (detail.empty() ? "" : ", ") + std::string("코드 ") + f.code;
    return "ChatGPT " + text + (detail.empty() ? "" : " (" + detail + ")");
}

inline Fail transportFail(const HttpResponse& r) { return {r.err == HttpResponse::Err::Timeout ? "timeout" : "network", "", 0}; }
// 서버 오류 응답의 코드만 읽는다(error 가 문자열이거나 error.code/error.type)
inline Fail httpFail(const char* reason, const HttpResponse& r) {
    Fail f{reason, "", r.status};
    json::Value v;
    if (json::parse(r.body, v)) {
        if (const json::Value* e = v.get("error")) {
            if (e->type == json::Value::Type::String) f.code = safe(e->s);
            else { f.code = safe(e->str("code")); if (f.code.empty()) f.code = safe(e->str("type")); }
        }
    }
    return f;
}

// ---- ID 토큰 확인 ----
inline bool verifySignature(const json::Value& jwk, const std::string& alg, const std::string& signed_, const std::string& sig) {
    const std::string digest = sha256(signed_);
    if (digest.size() != 32) return false;
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_KEY_HANDLE key = nullptr; bool ok = false;
    std::string blob;
    if (alg == "RS256") {
        std::string n, e;
        if (!unb64url(jwk.str("n"), n) || !unb64url(jwk.str("e"), e) || n.empty() || e.empty()) return false;
        while (n.size() > 1 && n[0] == '\0') n.erase(0, 1);
        BCRYPT_RSAKEY_BLOB h{}; h.Magic = BCRYPT_RSAPUBLIC_MAGIC; h.BitLength = static_cast<ULONG>(n.size() * 8); h.cbPublicExp = static_cast<ULONG>(e.size()); h.cbModulus = static_cast<ULONG>(n.size());
        blob.assign(reinterpret_cast<const char*>(&h), sizeof h); blob += e; blob += n;
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&a, BCRYPT_RSA_ALGORITHM, nullptr, 0))) return false;
        if (BCRYPT_SUCCESS(BCryptImportKeyPair(a, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key, reinterpret_cast<PUCHAR>(blob.data()), static_cast<ULONG>(blob.size()), 0))) {
            BCRYPT_PKCS1_PADDING_INFO pad{BCRYPT_SHA256_ALGORITHM};
            ok = BCRYPT_SUCCESS(BCryptVerifySignature(key, &pad, reinterpret_cast<PUCHAR>(const_cast<char*>(digest.data())), 32,
                                                      reinterpret_cast<PUCHAR>(const_cast<char*>(sig.data())), static_cast<ULONG>(sig.size()), BCRYPT_PAD_PKCS1));
        }
    } else if (alg == "ES256") {
        std::string x, y;
        if (jwk.str("crv") != "P-256" || !unb64url(jwk.str("x"), x) || !unb64url(jwk.str("y"), y) || x.size() != 32 || y.size() != 32 || sig.size() != 64) return false;
        BCRYPT_ECCKEY_BLOB h{}; h.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC; h.cbKey = 32;
        blob.assign(reinterpret_cast<const char*>(&h), sizeof h); blob += x; blob += y;
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&a, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0))) return false;
        if (BCRYPT_SUCCESS(BCryptImportKeyPair(a, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, reinterpret_cast<PUCHAR>(blob.data()), static_cast<ULONG>(blob.size()), 0)))
            ok = BCRYPT_SUCCESS(BCryptVerifySignature(key, nullptr, reinterpret_cast<PUCHAR>(const_cast<char*>(digest.data())), 32,
                                                      reinterpret_cast<PUCHAR>(const_cast<char*>(sig.data())), 64, 0));
    }
    if (key) BCryptDestroyKey(key);
    if (a) BCryptCloseAlgorithmProvider(a, 0);
    return ok;
}

// 통과하면 빈 문자열, 아니면 실패한 항목 이름(alg, kid, signature, iss, aud, exp, nonce, sub, format). 토큰 내용은 밖으로 내보내지 않는다.
inline std::string checkIdToken(const std::string& token, const json::Value& keys, const std::string& issuer, const std::string& clientId, const std::string& nonce, long long nowSec) {
    const size_t d1 = token.find('.'), d2 = d1 == std::string::npos ? d1 : token.find('.', d1 + 1);
    if (d2 == std::string::npos || token.find('.', d2 + 1) != std::string::npos) return "format";
    std::string h, c, sig; json::Value header, claims;
    if (!unb64url(token.substr(0, d1), h) || !unb64url(token.substr(d1 + 1, d2 - d1 - 1), c) || !unb64url(token.substr(d2 + 1), sig)) return "format";
    if (!json::parse(h, header) || !json::parse(c, claims) || header.type != json::Value::Type::Object || claims.type != json::Value::Type::Object) return "format";
    const std::string alg = header.str("alg");
    if (alg != "RS256" && alg != "ES256") return "alg";
    const json::Value* jwk = nullptr;
    if (keys.type == json::Value::Type::Array)
        for (const auto& k : keys.items) if (k.str("kid") == header.str("kid") && k.str("kty") == (alg == "RS256" ? "RSA" : "EC")) { jwk = &k; break; }
    if (!jwk) return "kid";
    if (!verifySignature(*jwk, alg, token.substr(0, d2), sig)) return "signature";
    if (claims.str("iss") != issuer) return "iss";
    bool aud = claims.str("aud") == clientId;
    if (const json::Value* a = claims.get("aud"); a && a->type == json::Value::Type::Array)
        for (const auto& x : a->items) aud = aud || (x.type == json::Value::Type::String && x.s == clientId);
    if (!aud) return "aud";
    const json::Value* exp = claims.get("exp");
    if (!exp || exp->type != json::Value::Type::Number || !(exp->n > static_cast<double>(nowSec - 60))) return "exp";
    if (claims.str("nonce") != nonce) return "nonce";
    if (claims.str("sub").empty()) return "sub";
    return {};
}

// ---- 저장 파일(DPAPI) ----
// 내용: "suzune-chatgpt 1\nhost <설치 식별자>\nclient <client ID>\nrefresh <갱신 토큰>\n" 전체를 현재 Windows 계정으로 암호화한다.
struct Saved { std::string host, client, refresh; };
enum class Stored { None, Ok, Broken };

inline Stored loadSaved(const fs::path& file, Saved& out) {
    out = Saved();
    std::error_code ec;
    if (file.empty() || (!fs::exists(file, ec) && !ec)) return Stored::None;
    std::ifstream f(file, std::ios::binary);
    std::string sealed((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!f.good() && !f.eof()) return Stored::Broken;
    if (sealed.empty() || sealed.size() > 65536) return Stored::Broken;
    DATA_BLOB in{static_cast<DWORD>(sealed.size()), reinterpret_cast<BYTE*>(sealed.data())}, plain{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain)) return Stored::Broken;
    std::string text(reinterpret_cast<char*>(plain.pbData), plain.cbData); SecureZeroMemory(plain.pbData, plain.cbData); LocalFree(plain.pbData);
    Stored result = text.rfind("suzune-chatgpt 1\n", 0) == 0 ? Stored::Ok : Stored::Broken;
    for (size_t pos = text.find('\n') + 1; result == Stored::Ok && pos < text.size();) {
        size_t end = text.find('\n', pos); if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(pos, end - pos); pos = end + 1;
        const size_t sp = line.find(' ');
        const std::string k = line.substr(0, sp), v = sp == std::string::npos ? std::string() : line.substr(sp + 1);
        if (k == "host" && v.rfind("urn:uuid:", 0) == 0 && v.size() == 45) out.host = v;
        else if (k == "client" && validClientId(v)) out.client = v;
        else if (k == "refresh" && validToken(v)) out.refresh = v;
        else result = Stored::Broken;
    }
    SecureZeroMemory(text.data(), text.size());
    if (result == Stored::Ok && out.host.empty()) result = Stored::Broken;
    if (result != Stored::Ok) out = Saved();
    return result;
}

inline bool writeSaved(const fs::path& file, const Saved& s) {
    std::string plain = "suzune-chatgpt 1\nhost " + s.host + "\n" + (s.client.empty() ? "" : "client " + s.client + "\n") + (s.refresh.empty() ? "" : "refresh " + s.refresh + "\n");
    DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(plain.data())}, enc{};
    const BOOL sealed = CryptProtectData(&in, L"suzune-chatgpt", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &enc);
    SecureZeroMemory(plain.data(), plain.size());
    if (!sealed) return false;
    const std::string out(reinterpret_cast<char*>(enc.pbData), enc.cbData); LocalFree(enc.pbData);
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    fs::path temp = file; temp += L".tmp";
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f.write(out.data(), static_cast<std::streamsize>(out.size())); f.close();
        if (!f) { DeleteFileW(temp.c_str()); return false; }
    }
    if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}

// ---- 127.0.0.1 콜백(로그인 한 번) ----
// 브라우저에는 로컬 시작 주소(/start/<난수>)를 열어 인증 주소로 넘긴다(식별자가 든 긴 주소를 명령줄에 두지 않기 위해서다, #66 과 같다).
class Loopback {
public:
    ~Loopback() { if (s_ != INVALID_SOCKET) closesocket(s_); }
    bool open() {
        s_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s_ == INVALID_SOCKET) return false;
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
        BOOL excl = TRUE; setsockopt(s_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&excl), sizeof excl);
        int len = sizeof a;
        if (bind(s_, reinterpret_cast<sockaddr*>(&a), sizeof a) == SOCKET_ERROR || listen(s_, 4) == SOCKET_ERROR || getsockname(s_, reinterpret_cast<sockaddr*>(&a), &len) == SOCKET_ERROR) return false;
        port_ = ntohs(a.sin_port); return true;
    }
    unsigned port() const { return port_; }
    // 콜백이 오면 그 쿼리 문자열을 돌려주고 true. 마감까지 안 오면 false. cancel 이 참이 되면 멈춘다.
    bool wait(const std::string& startPath, const std::string& authorizeUrl, unsigned timeoutMs, std::string& query, const std::atomic<bool>* cancel = nullptr) {
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        while (GetTickCount64() < deadline && !(cancel && *cancel)) {
            fd_set rd; FD_ZERO(&rd); FD_SET(s_, &rd); timeval tv{0, 200000};
            if (select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET c = accept(s_, nullptr, nullptr);
            if (c == INVALID_SOCKET) continue;
            DWORD rt = 3000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&rt), sizeof rt);
            std::string buf; char tmp[2048];
            while (buf.find("\r\n\r\n") == std::string::npos && buf.size() < 16384) { const int n = recv(c, tmp, sizeof tmp, 0); if (n <= 0) break; buf.append(tmp, static_cast<size_t>(n)); }
            const size_t sp1 = buf.find(' '), sp2 = sp1 == std::string::npos ? sp1 : buf.find(' ', sp1 + 1);
            const std::string method = buf.substr(0, sp1), target = sp2 == std::string::npos ? std::string() : buf.substr(sp1 + 1, sp2 - sp1 - 1);
            const size_t q = target.find('?');
            const std::string route = target.substr(0, q);
            bool done = false;
            if (method == "GET" && route == startPath) reply(c, "302 Found", "Location: " + authorizeUrl + "\r\n", "");
            else if (method == "GET" && route == "/auth/callback") {
                reply(c, "200 OK", "Content-Type: text/html; charset=utf-8\r\n", "<!doctype html><meta charset=\"utf-8\"><title>Suzune</title><p>Suzune 앱이 로그인 응답을 받았어. 이 창을 닫고 앱으로 돌아가.</p>");
                query = q == std::string::npos ? std::string() : target.substr(q + 1); done = true;
            } else reply(c, "404 Not Found", "", "");
            closesocket(c);
            if (done) return true;
        }
        return false;
    }
private:
    static void reply(SOCKET c, const char* status, const std::string& headers, const std::string& body) {
        const std::string all = std::string("HTTP/1.1 ") + status + "\r\n" + headers + "Cache-Control: no-store\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        send(c, all.data(), static_cast<int>(all.size()), 0);
    }
    SOCKET s_ = INVALID_SOCKET;
    unsigned port_ = 0;
};

// ---- 인증 상태 ----
// 접근 토큰은 메모리에만 있고, 갱신 토큰으로 필요할 때 다시 받는다. 로그인·갱신·해제는 이 객체 하나가 맡는다.
class Auth {
public:
    enum class State { None, Stored, Connected, Broken };
    Auth(Web& web, fs::path file, Endpoints ep = official()) : web_(web), file_(std::move(file)), ep_(std::move(ep)) {}
    std::function<void(const std::string&)> openBrowser = [](const std::string& url) {
        const std::wstring w(url.begin(), url.end());  // 로컬 시작 주소(ASCII)
        ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    unsigned loginTimeoutMs = kLoginTimeoutMs;
    std::function<long long()> now = [] { return static_cast<long long>(std::time(nullptr)); };
    std::atomic<bool> cancelLogin{false};

    State state() {
        std::lock_guard<std::mutex> lk(mu_);
        if (!access_.empty()) return State::Connected;
        Saved s; const Stored st = loadSaved(file_, s);
        if (st == Stored::Broken) return State::Broken;
        return st == Stored::Ok && !s.refresh.empty() ? State::Stored : State::None;
    }
    bool busy() const { return busy_; }

    // 브라우저 로그인(막힌다, 최대 loginTimeoutMs). 성공이면 접근 토큰을 메모리에, 갱신 토큰을 파일에 둔다.
    bool login(Fail& fail) {
        if (busy_.exchange(true)) { fail = {"login_busy"}; return false; }
        struct Done { std::atomic<bool>& b; ~Done() { b = false; } } done{busy_};
        cancelLogin = false;
        Saved saved; const Stored st = loadSaved(file_, saved);
        if (st == Stored::Broken) { fail = {"store_broken"}; return false; }
        if (saved.host.empty()) { saved.host = uuid4(); if (saved.host.empty() || !writeSaved(file_, saved)) { fail = {"store_write"}; return false; } }  // 첫 로그인 전에 저장한다(#66 과 같다)
        const std::string state = b64url(randomBytes(32)), nonce = b64url(randomBytes(32)), verifier = b64url(randomBytes(32)), start = "/start/" + b64url(randomBytes(32));
        if (state.size() < 40 || nonce.size() < 40 || verifier.size() < 40 || start.size() < 40) { fail = {"listen_failed"}; return false; }
        Loopback lb;
        if (!lb.open()) { fail = {"listen_failed"}; return false; }
        const std::string redirect = "http://127.0.0.1:" + std::to_string(lb.port()) + "/auth/callback";
        Params p = {{"client_id", saved.client.empty() ? kDynamicClient : saved.client}};
        if (saved.client.empty()) p.emplace_back("agent_name_hint", kAppName);
        p.insert(p.end(), {{"ext_agent_host_id", saved.host}, {"response_type", "code"}, {"redirect_uri", redirect}, {"scope", kScope}, {"resource", kResource},
                           {"state", state}, {"nonce", nonce}, {"code_challenge_method", "S256"}, {"code_challenge", b64url(sha256(verifier))}});
        const std::string authorizeUrl = ep_.authorize + "?" + form(p);
        openBrowser("http://127.0.0.1:" + std::to_string(lb.port()) + start);
        std::string raw;
        if (!lb.wait(start, authorizeUrl, loginTimeoutMs, raw, &cancelLogin)) { fail = {cancelLogin ? "login_cancelled" : "login_timeout"}; return false; }
        if (cancelLogin) { fail = {"login_cancelled"}; return false; }
        const Query q = parseQuery(raw);
        if (q.get("state") != state) { fail = {"state_mismatch"}; return false; }
        if (const std::string* e = q.find("error")) { fail = {*e == "access_denied" ? "access_denied" : "authorization_error", safe(*e)}; return false; }
        const std::string* issued = q.find("client_id");
        if (!saved.client.empty()) { if (issued && *issued != saved.client) { fail = {"client_id_mismatch"}; return false; } }
        else if (!issued || !validClientId(*issued)) { fail = {"registration_incomplete"}; return false; }
        const std::string clientId = saved.client.empty() ? *issued : saved.client;
        const std::string code = q.get("code");
        if (code.empty() || code.size() > 4096) { fail = {"code_missing"}; return false; }
        if (saved.client.empty()) { saved.client = clientId; std::lock_guard<std::mutex> lk(mu_); if (!storeUnlessCancelled(saved, fail)) return false; }

        Tokens t;
        if (!exchange({{"grant_type", "authorization_code"}, {"client_id", clientId}, {"code", code}, {"code_verifier", verifier}, {"redirect_uri", redirect}, {"resource", kResource}}, true, t, fail)) return false;
        const HttpResponse kr = web_.send("GET", ep_.jwks, "Accept: application/json", "");
        if (kr.err != HttpResponse::Err::None) { fail = transportFail(kr); return false; }
        if (kr.status != 200) { fail = httpFail("jwks_error", kr); return false; }
        json::Value jwks; const json::Value* keys = json::parse(kr.body, jwks) ? jwks.get("keys") : nullptr;
        const std::string problem = checkIdToken(t.id, keys ? *keys : json::Value(), ep_.issuer, clientId, nonce, now());
        if (!problem.empty()) { fail = {"id_token_invalid", problem}; return false; }
        if (!hasPlanScope(t.scope)) { fail = {"scope_missing"}; return false; }
        std::lock_guard<std::mutex> lk(mu_);
        if (t.refresh.empty() && cancelLogin) { fail = {"login_cancelled"}; return false; }
        if (!t.refresh.empty()) { saved.refresh = t.refresh; if (!storeUnlessCancelled(saved, fail)) return false; }
        access_ = t.access; accessUntil_ = now() + (t.expiresIn > 120 ? t.expiresIn - 60 : 60);
        return true;
    }

    // 유효한 접근 토큰. 없거나 만료가 가까우면 저장한 갱신 토큰으로 한 번 받는다(재시도 없음).
    bool accessToken(std::string& out, Fail& fail) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!access_.empty() && now() < accessUntil_) { out = access_; return true; }
        access_.clear();
        Saved saved; const Stored st = loadSaved(file_, saved);
        if (st == Stored::Broken) { fail = {"store_broken"}; return false; }
        if (st == Stored::None || saved.refresh.empty() || saved.client.empty()) { fail = {"not_connected"}; return false; }
        Tokens t;
        if (!exchange({{"grant_type", "refresh_token"}, {"client_id", saved.client}, {"refresh_token", saved.refresh}, {"resource", kResource}}, false, t, fail)) {
            if (fail.reason == "token_error") fail.reason = "refresh_failed";
            return false;
        }
        if (!t.scope.empty() && !hasPlanScope(t.scope)) { fail = {"scope_missing"}; return false; }
        if (!t.refresh.empty() && t.refresh != saved.refresh) { saved.refresh = t.refresh; if (!writeSaved(file_, saved)) { fail = {"store_write"}; return false; } }  // 회전하면 새 값으로 바꾼다
        access_ = t.access; accessUntil_ = now() + (t.expiresIn > 120 ? t.expiresIn - 60 : 60);
        out = access_; return true;
    }

    void invalidate() { std::lock_guard<std::mutex> lk(mu_); SecureZeroMemory(access_.data(), access_.size()); access_.clear(); }

    // 메모리의 토큰과 저장 파일을 지운다. 파일이 남으면 false.
    bool disconnect() {
        cancelLogin = true;
        std::lock_guard<std::mutex> lk(mu_);
        SecureZeroMemory(access_.data(), access_.size()); access_.clear();
        std::error_code ec; fs::path temp = file_; temp += L".tmp";
        fs::remove(temp, ec); fs::remove(file_, ec);
        return !fs::exists(file_, ec);
    }

    const Endpoints& endpoints() const { return ep_; }
    const fs::path& file() const { return file_; }

private:
    struct Tokens { std::string access, id, refresh, scope; long long expiresIn = 0; };
    // mu_ 를 잡은 채 부른다. disconnect 는 cancelLogin 을 세운 뒤 mu_ 를 잡으므로, 여기서 취소가 아니면 해제의 파일 삭제가 항상 이 쓰기 뒤에 온다.
    bool storeUnlessCancelled(const Saved& s, Fail& fail) {
        if (cancelLogin) { fail = {"login_cancelled"}; return false; }
        if (!writeSaved(file_, s)) { fail = {"store_write"}; return false; }
        return true;
    }
    static bool hasPlanScope(const std::string& scope) {
        for (size_t pos = 0; pos <= scope.size();) {
            size_t end = scope.find(' ', pos); if (end == std::string::npos) end = scope.size();
            if (scope.compare(pos, end - pos, kPlanScope) == 0 && end - pos == std::char_traits<char>::length(kPlanScope)) return true;
            pos = end + 1;
        }
        return false;
    }
    bool exchange(const Params& body, bool needId, Tokens& t, Fail& fail) {
        const HttpResponse r = web_.send("POST", ep_.token, "Accept: application/json\r\nContent-Type: application/x-www-form-urlencoded", form(body));
        if (r.err != HttpResponse::Err::None) { fail = transportFail(r); return false; }
        if (r.status != 200) { fail = httpFail("token_error", r); return false; }
        json::Value v;
        if (!json::parse(r.body, v) || !v.isString("access_token") || !validToken(v.str("access_token")) || (needId && !v.isString("id_token"))) { fail = {"token_unexpected"}; return false; }
        t.access = v.str("access_token"); t.id = v.str("id_token"); t.scope = v.str("scope");
        t.refresh = validToken(v.str("refresh_token")) ? v.str("refresh_token") : std::string();
        if (const json::Value* e = v.get("expires_in"); e && e->type == json::Value::Type::Number && e->n > 0 && e->n < 1e9) t.expiresIn = static_cast<long long>(e->n);
        return true;
    }
    Web& web_;
    fs::path file_;
    Endpoints ep_;
    std::mutex mu_;
    std::string access_;
    long long accessUntil_ = 0;
    std::atomic<bool> busy_{false};
};

// ---- 응답 흐름(SSE) ----
// response.completed 까지 읽어 글을 모은다. 완료 신호가 없거나 실패 이벤트면 false. usage 가 있으면 토큰 수를 meta 에 넣는다.
inline bool readStream(const std::string& body, int status, std::string& text, ResponseMeta& meta, Fail& fail) {
    text.clear();
    size_t pos = 0;
    while (pos < body.size()) {
        size_t end = body.find("\n\n", pos); size_t sep = 2;
        const size_t crlf = body.find("\r\n\r\n", pos);
        if (crlf != std::string::npos && (end == std::string::npos || crlf < end)) { end = crlf; sep = 4; }
        const std::string block = body.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        pos = end == std::string::npos ? body.size() : end + sep;
        std::string data;
        for (size_t lp = 0; lp < block.size();) {
            size_t le = block.find('\n', lp); if (le == std::string::npos) le = block.size();
            std::string line = block.substr(lp, le - lp); lp = le + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("data:", 0) == 0) data += (data.empty() ? "" : "\n") + line.substr(line.size() > 5 && line[5] == ' ' ? 6 : 5);
        }
        json::Value ev;
        if (data.empty() || !json::parse(data, ev)) continue;
        const std::string type = ev.str("type");
        if (type == "response.output_text.delta" && ev.isString("delta")) text += ev.str("delta");
        else if (type == "response.refusal.delta" || type == "response.refusal.done") meta.refused = true;
        else if (type == "response.completed") {
            if (const json::Value* r = ev.get("response")) if (const json::Value* u = r->get("usage")) {
                if (const json::Value* in = u->get("input_tokens"); in && in->type == json::Value::Type::Number) meta.promptEvalCount = static_cast<long long>(in->n);
                if (const json::Value* out = u->get("output_tokens"); out && out->type == json::Value::Type::Number) meta.evalCount = static_cast<long long>(out->n);
            }
            meta.doneReason = "completed";
            return true;
        } else if (type == "response.failed") {
            const json::Value* r = ev.get("response"); const json::Value* e = r ? r->get("error") : nullptr;
            fail = {"response_failed", e ? safe(e->str("code")) : std::string(), status}; return false;
        } else if (type == "response.incomplete") {
            const json::Value* r = ev.get("response"); const json::Value* d = r ? r->get("incomplete_details") : nullptr;
            fail = {"response_incomplete", d ? safe(d->str("reason")) : std::string(), status}; meta.refused = fail.code == "content_filter"; return false;
        } else if (type == "error") {
            std::string code = safe(ev.str("code"));
            if (code.empty()) if (const json::Value* e = ev.get("error")) code = safe(e->str("code"));
            fail = {"response_failed", code, status}; return false;
        }
    }
    fail = {"stream_incomplete", "", status};
    return false;
}

// 개발용 덤프(Issue #119 R1-2): 응답 원문에서 모델이 쓴 웹 검색어를 순서대로, 중복 없이 뽑는다. 제품 경로는 부르지 않는다
inline std::vector<std::string> searchQueries(const std::string& body) {
    std::vector<std::string> out;
    auto add = [&](const json::Value* v) {
        if (v && v->type == json::Value::Type::String && !v->s.empty() && std::find(out.begin(), out.end(), v->s) == out.end()) out.push_back(v->s);
    };
    for (size_t lp = 0; lp < body.size();) {
        size_t le = body.find('\n', lp); if (le == std::string::npos) le = body.size();
        std::string line = body.substr(lp, le - lp); lp = le + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("data:", 0) != 0) continue;
        json::Value ev;
        if (!json::parse(line.substr(line.size() > 5 && line[5] == ' ' ? 6 : 5), ev) || ev.str("type") != "response.output_item.done") continue;
        const json::Value* item = ev.get("item");
        const json::Value* act = item && item->str("type") == "web_search_call" ? item->get("action") : nullptr;
        if (!act) continue;
        add(act->get("query"));
        if (const json::Value* qs = act->get("queries"); qs && qs->type == json::Value::Type::Array) for (const auto& q : qs->items) add(&q);
    }
    return out;
}

// 출처 주소로 보일 수 있는가: http(s) 이고, 공백·제어 문자·따옴표가 없고, 2048바이트 이하
inline bool webAddress(const std::string& u) {
    if (u.size() > 2048 || (u.rfind("https://", 0) != 0 && u.rfind("http://", 0) != 0) || u.size() <= 8) return false;
    for (unsigned char c : u) if (c <= 0x20 || c == 0x7F || c == '"' || c == '<' || c == '>' || c == '\\') return false;
    return true;
}

// 웹 검색(Issue #121 ④): 응답 원문에서 출처 주소를 나온 순서대로, 중복 없이 뽑는다.
// 답 글의 인용(url_citation)과 검색 도구가 연 페이지·출처 목록을 본다. 형식이 맞지 않는 주소는 버린다.
inline std::vector<std::string> searchSources(const std::string& body) {
    std::vector<std::string> out;
    auto add = [&](const json::Value* v) {
        if (v && v->type == json::Value::Type::String && webAddress(v->s) && std::find(out.begin(), out.end(), v->s) == out.end()) out.push_back(v->s);
    };
    auto cites = [&](const json::Value* list) {
        if (list && list->type == json::Value::Type::Array) for (const auto& a : list->items) if (a.str("type") == "url_citation") add(a.get("url"));
    };
    for (size_t lp = 0; lp < body.size();) {
        size_t le = body.find('\n', lp); if (le == std::string::npos) le = body.size();
        std::string line = body.substr(lp, le - lp); lp = le + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("data:", 0) != 0) continue;
        json::Value ev;
        if (!json::parse(line.substr(line.size() > 5 && line[5] == ' ' ? 6 : 5), ev)) continue;
        const std::string type = ev.str("type");
        if (type == "response.output_text.annotation.added") { if (const json::Value* a = ev.get("annotation"); a && a->str("type") == "url_citation") add(a->get("url")); continue; }
        if (type != "response.output_item.done") continue;
        const json::Value* item = ev.get("item");
        if (!item) continue;
        if (item->str("type") == "message") {
            if (const json::Value* c = item->get("content"); c && c->type == json::Value::Type::Array) for (const auto& part : c->items) cites(part.get("annotations"));
        } else if (item->str("type") == "web_search_call") {
            if (const json::Value* act = item->get("action")) {
                add(act->get("url"));
                if (const json::Value* s = act->get("sources"); s && s->type == json::Value::Type::Array) for (const auto& x : s->items) add(x.get("url"));
            }
        }
    }
    return out;
}

// 딥 서치의 출처(Issue #177 §3-5): 검색이 돌려준 주소 목록(action.sources)과, 모델이 연 적만 있는 것이 아닌 인용 주소. searchSources 는 모델이 스스로 연 주소도 함께 모아서 쓰지 않는다
inline std::vector<std::string> foundSources(const std::string& body, std::vector<std::string>* pages = nullptr) {  // pages: 모델이 연 주소
    std::vector<std::string> listed, cited, opened;
    const auto add = [](std::vector<std::string>& to, const json::Value* v) { if (v && v->type == json::Value::Type::String && webAddress(v->s) && std::find(to.begin(), to.end(), v->s) == to.end()) to.push_back(v->s); };
    const auto each = [](const json::Value* v, const std::function<void(const json::Value&)>& fn) { if (v && v->type == json::Value::Type::Array) for (const auto& x : v->items) fn(x); };
    const auto cite = [&](const json::Value& a) { if (a.str("type") == "url_citation") add(cited, a.get("url")); };
    std::istringstream in(body);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        json::Value ev; if (line.rfind("data:", 0) != 0 || !json::parse(line.substr(line.size() > 5 && line[5] == ' ' ? 6 : 5), ev)) continue;
        if (ev.str("type") == "response.output_text.annotation.added") { if (const json::Value* a = ev.get("annotation")) cite(*a); continue; }
        const json::Value* item = ev.str("type") == "response.output_item.done" ? ev.get("item") : nullptr; if (!item) continue;
        if (item->str("type") == "message") each(item->get("content"), [&](const json::Value& p) { each(p.get("annotations"), cite); });
        if (const json::Value* act = item->str("type") == "web_search_call" ? item->get("action") : nullptr) { add(opened, act->get("url")); each(act->get("sources"), [&](const json::Value& x) { add(listed, x.get("url")); }); }
    }
    const auto among = [](const std::vector<std::string>& v, const std::string& u) { return std::any_of(v.begin(), v.end(), [&](const std::string& x) { return deep::sameUrl(x) == deep::sameUrl(u); }); };  // 추적 표시나 끝의 빗금이 붙어도 같은 주소다
    for (const std::string& u : cited) if (!among(opened, u) && !among(listed, u)) listed.push_back(u);
    if (pages) *pages = opened;
    return listed;
}

// 화면에 낼 수 없는 제어 문자를 뺀다(줄바꿈·탭은 둔다)
inline std::string printable(const std::string& s) {
    std::string o;
    for (unsigned char c : s) if (c >= 0x20 || c == '\n' || c == '\t') o += static_cast<char>(c);
    return o;
}

// ---- 공급자 ----
// 앱이 켜진 뒤 ChatGPT 에 보낸 API 요청의 누적 수(Issue #87). 생성·보정·대화·번역·모델 목록을 모두 센다. 숫자 하나뿐이고 내용은 저장하지 않으며 앱을 끄면 0으로 돌아간다.
inline std::atomic<unsigned>& requestCounter() { static std::atomic<unsigned> n{0}; return n; }
// 대화 요청: instructions 는 Ollama 와 같은 시스템 글(assembleSystem: 인격, 지문 지시, 기억, 공통 경계), 입력은 최근 맥락과 새 입력.
// 입력 검사가 벗기기를 감지하면 그 요청에만 kPersonaGuardNote 를 developer 메시지로 새 입력 앞에 붙인다(Ollama 의 마지막 시스템 메시지와 같은 자리).
class Provider : public ChatProvider {
public:
    Provider(Auth& auth, Web& web, PersonaState persona, std::function<std::string()> model)
        : auth_(auth), web_(web), persona_(std::move(persona)), model_(std::move(model)) {}
    std::function<std::string()> memoryPrompt;
    std::function<std::string()> language;  // 답변 언어 설정값. Ollama 공급자와 같다(chat.hpp)
    std::string cannotNote;
    std::function<bool()> dubbing;  // 지금 답을 일본어로 읽는가(Issue #158). Ollama 공급자와 같다
    std::function<std::string()> pcState, nameNote;  // 못 하는 일을 말하는 법, 지금 PC 상태, 자기 이름 읽는 법(Issue #162). Ollama 공급자와 같다

    ChatResult reply(const std::string& input) override { return answer(input, nullptr); }
    ChatResult replyLive(const std::string& input, const LiveSink& sink) override { return answer(input, &sink); }
    ChatResult answer(const std::string& input, const LiveSink* sink) {
        const std::vector<std::string> hits = detectPersonaStrip(input);
        ChatResult r = send(input, hits, std::string(), false, false, sink);
        std::string names; for (size_t i = 0; i < hits.size(); ++i) names += (i ? "," : "") + hits[i];
        if (!names.empty()) r.meta.guard = names + (r.meta.guard.empty() ? "" : "," + r.meta.guard);
        return r;
    }
    // 화면 자료가 든 대화 호출(Issue #121 ③). 대화 요청처럼 도구를 붙이지 않는다(웹 검색 꺼짐). 기억 후보는 버린다.
    ChatResult replyScreen(const std::string& input, const std::string& screen) override {
        ChatResult r = send(input, detectPersonaStrip(input), screen);
        r.mem.clear(); r.memNo = 0;
        return r;
    }
    // 웹 검색(Issue #121 ④): 공급자 내장 웹 검색 도구를 붙인 요청 한 번. 인격·기억·대화 맥락·화면 자료는 넣지 않고, 짧은 지시와 사용자의 이번 요청 글만 보낸다.
    // 답의 작업·기억 줄은 떼지 않는다(이 글은 대화 호출의 웹 자료로만 쓰인다). 재시도하지 않는다.
    ChatResult search(const std::string& request) override {
        std::string raw;
        ChatResult r = call(kSearchInstruction, "{\"role\":\"user\",\"content\":\"" + jsonEscape(request) + "\"}", "\"tools\":[{\"type\":\"web_search\"}],", &raw);
        if (!r.ok) return r;
        r.sources = searchSources(raw); r.queries = searchQueries(raw);
        if (r.sources.size() > kMaxSources) r.sources.resize(kMaxSources);
        SecureZeroMemory(raw.data(), raw.size());
        return r;
    }
    // 화면 주소 찾기(Issue #144 §3-1): 웹 검색 도구를 붙인 요청 한 번. 인격·기억·맥락은 넣지 않는다. 검색 결과의 주소 목록을 함께 받고(include) 자르지 않는다. 답의 주소가 그 안에 있는지 앱이 견준다
    ChatResult find(const std::string& note, const std::string& input) override {
        std::string raw;
        ChatResult r = call(note, "{\"role\":\"user\",\"content\":\"" + jsonEscape(input) + "\"}", "\"tools\":[{\"type\":\"web_search\"}],\"include\":[\"web_search_call.action.sources\"],", &raw);
        if (!r.ok) return r;
        r.sources = searchSources(raw); r.queries = searchQueries(raw);
        SecureZeroMemory(raw.data(), raw.size());
        return r;
    }
    // 딥 서치(Issue #177 §3): 기억, 맥락, PC 상태, 작업 형식은 넣지 않는다. 답하기(Persona)에만 인격과 그 예시를 더하고, 더빙 중이면 일본어도 함께 받는다(번역 호출이 늘지 않게)
    Web* deepWeb = nullptr;  // 시간 상한이 긴 연결(120초). 비어 있으면 web_
    std::string noDeep() override { return {}; }
    ChatResult deep(DeepStep step, const std::string& note, const std::string& input) override {
        const std::string ask = "{\"role\":\"user\",\"content\":\"" + jsonEscape(input) + "\"}";
        if (step == DeepStep::Plain) return call(note, ask, {}, nullptr, nullptr, nullptr, deepWeb);
        if (step == DeepStep::Web) {
            std::string raw;
            ChatResult r = call(note, ask, "\"tools\":[{\"type\":\"web_search\"}],\"include\":[\"web_search_call.action.sources\"],", &raw, nullptr, nullptr, deepWeb);
            if (r.ok) { r.sources = foundSources(raw); r.queries = searchQueries(raw); }
            return r;
        }
        PersonaState now = persona();
        if (!now.ok()) return {false, personaErrorText(now.err)};
        now.narration.clear();  // 지문은 이 답에 쓰지 않는다
        const std::string lang = answerLanguage(language ? language() : std::string());
        std::string items = exampleItems(now, "developer") + "{\"role\":\"developer\",\"content\":\"" + jsonEscape(note) + "\"},";
        if (dubbing && dubbing() && lang == "ko") items += "{\"role\":\"developer\",\"content\":\"" + jsonEscape(onecall::instruction(now, nameNote ? nameNote() : std::string()) + "\n\n이번 답의 대사는 `결론:` 뒤의 글뿐이다. `사실:`, `다름:`, `모름:` 줄은 옮기지 않는다.") + "\"},";
        return call(assembleSystem(now, std::string(), lang), items + ask, {}, nullptr, nullptr, nullptr, deepWeb);
    }
    ChatResult shop(const std::string& note, const std::string& input, const std::vector<std::string>& sites) override {
        std::string raw, only; for (const std::string& s : sites) only += (only.empty() ? "" : ",") + std::string("\"") + jsonEscape(s) + "\"";
        ChatResult r = call(note, "{\"role\":\"user\",\"content\":\"" + jsonEscape(input) + "\"}", "\"tools\":[{\"type\":\"web_search\"" + (only.empty() ? std::string() : ",\"filters\":{\"allowed_domains\":[" + only + "]}") + "}],\"include\":[\"web_search_call.action.sources\"],", &raw, nullptr, nullptr, deepWeb);
        if (r.ok) { r.sources = foundSources(raw, &r.opened); r.queries = searchQueries(raw); }
        return r;
    }
    // 먼저 말 걸기(Issue #126 범위 3): 사용자 말 자리 없이 note 를 개발자 지시로 넣는다. 맥락에는 (지시, 답) 쌍으로 남아 사용자가 답하면 이어진다
    ChatResult talk(const std::string& note) override {
        ChatResult r = send(note, {}, std::string(), false, true);
        r.mem.clear(); r.memNo = 0;
        return r;
    }
    ChatResult replyWeb(const std::string& input, const std::string& web) override {
        ChatResult r = send(input, detectPersonaStrip(input), web, true);
        r.mem.clear(); r.memNo = 0;
        return r;
    }
    void clearContext() override { std::lock_guard<std::mutex> lk(mu_); history_.clear(); }
    void setPersona(PersonaState p) { std::lock_guard<std::mutex> lk(mu_); persona_ = std::move(p); }  // 다음 요청부터(Issue #91). 대화 맥락은 그대로 둔다
    // 개발용 측정(Issue #91): 같은 대화 흐름에서 질문마다 다시 시작하려고 맥락을 떠 두고 되돌린다.
    std::vector<std::pair<std::string, std::string>> history() { std::lock_guard<std::mutex> lk(mu_); return history_; }
    void setHistory(std::vector<std::pair<std::string, std::string>> h) { std::lock_guard<std::mutex> lk(mu_); history_ = std::move(h); }
    ChatResult translate(const std::string& korean) override {
        const PersonaState now = persona();
        if (!now.ok()) return {false, personaErrorText(now.err)};
        const std::string system = translateSystem(now, nameNote);
        return call(system, "{\"role\":\"user\",\"content\":\"" + jsonEscape(korean) + "\"}");
    }
    // `.` 명령 결정(#131 §1-4): 인격 없이 동작 표 지시와 명령 글만 보낸다. 도구·맥락 없음.
    ChatResult decide(const std::string& note, const std::string& input) override {
        return call(note, "{\"role\":\"user\",\"content\":\"" + jsonEscape(input) + "\"}");
    }
    void addContext(const std::string& user, const std::string& reply) override {
        std::lock_guard<std::mutex> lk(mu_);
        history_.emplace_back("user", user); history_.emplace_back("assistant", reply);
        while (history_.size() > kMaxHistoryMessages) history_.erase(history_.begin(), history_.begin() + 2);
    }
    void noteContext(const std::string& note) override {
        std::lock_guard<std::mutex> lk(mu_);
        if (history_.size() >= 2) history_[history_.size() - 2].second += appNote(note);
    }
    void dropContext(const std::string& user) override {
        std::lock_guard<std::mutex> lk(mu_);
        for (size_t i = history_.size(); i >= 2; i -= 2) {
            const std::string& said = history_[i - 2].second; if (said != user && said.rfind(user + "\n(앱 기록: ", 0) != 0) continue;
            if (i >= 4) history_[i - 4].second += said.substr(user.size());
            history_.erase(history_.begin() + static_cast<std::ptrdiff_t>(i - 2), history_.begin() + static_cast<std::ptrdiff_t>(i)); return;
        }
    }

    // 모델 목록(API 요청 1회). visibility 가 list 이고 식별자 모양인 slug 만 돌려준다.
    bool listModels(std::vector<std::string>& out, Fail& fail) {
        out.clear();
        std::string token;
        if (!auth_.accessToken(token, fail)) return false;
        ++requestCounter();
        const HttpResponse r = web_.send("GET", auth_.endpoints().models, "Accept: application/json\r\nAuthorization: Bearer " + token, "");
        if (r.err != HttpResponse::Err::None) { fail = transportFail(r); return false; }
        if (r.status == 401) auth_.invalidate();
        if (r.status != 200) { fail = httpFail("http_error", r); return false; }
        json::Value v; const json::Value* list = json::parse(r.body, v) ? v.get("models") : nullptr;
        if (!list || list->type != json::Value::Type::Array) { fail = {"models_unexpected", "", 200}; return false; }
        for (const auto& m : list->items) if (m.str("visibility") == "list" && safeCode(m.str("slug"))) out.push_back(m.str("slug"));
        if (out.empty()) { fail = {"models_empty", "", 200}; return false; }
        return true;
    }

    // 개발용 확인(Issue #77 Q3): 응답 요청에 공급자 내장 웹 검색 도구를 붙였을 때 받아들여지는지 한 번(API 요청 1회) 본다. 제품 기능은 아니다.
    // 결과는 허용 여부와 상태·오류 코드만이다. 답 글은 버린다.
    bool checkWebSearch(Fail& fail) {
        std::string token;
        if (!auth_.accessToken(token, fail)) return false;
        const std::string model = model_ ? model_() : std::string();
        if (model.empty()) { fail = {"model_missing"}; return false; }
        const std::string body = "{\"model\":\"" + jsonEscape(model) + "\",\"tools\":[{\"type\":\"web_search\"}],\"input\":[{\"role\":\"user\",\"content\":\"Reply with one word: ok\"}],\"store\":false,\"stream\":true}";
        ++requestCounter();
        const HttpResponse r = web_.send("POST", auth_.endpoints().responses, "Accept: text/event-stream\r\nContent-Type: application/json\r\nAuthorization: Bearer " + token, body);
        if (r.err != HttpResponse::Err::None) { fail = transportFail(r); return false; }
        if (r.status != 200) { fail = httpFail("http_error", r); return false; }
        std::string text; ResponseMeta meta;
        const bool ok = readStream(r.body, r.status, text, meta, fail);
        SecureZeroMemory(text.data(), text.size());
        return ok;
    }

    std::function<void(const std::string& body)> onResponse;  // 개발용 측정(Issue #115): 응답 원문에서 검색어를 본다. 제품은 비워 둔다
    // 기초 인격 생성(Issue #79): 공급자 내장 웹 검색 도구를 붙인 응답 요청 한 번. 인격·기억·대화 맥락은 넣지 않는다. 재시도하지 않는다.
    ChatResult research(const std::string& instructions, const std::string& userText) {
        std::string raw;  // 특징의 출처를 견주려고 검색이 돌려준 주소도 받는다(Issue #184)
        ChatResult r = call(instructions, "{\"role\":\"user\",\"content\":\"" + jsonEscape(userText) + "\"}", "\"tools\":[{\"type\":\"web_search\"}],\"include\":[\"web_search_call.action.sources\"],", &raw);
        if (r.ok) r.sources = foundSources(raw);
        return r;
    }
    // 보정 대화(Issue #81)의 상황 만들기·다시 쓰기: 도구 없는 응답 요청 한 번. 인격·기억·대화 맥락은 넣지 않는다. 재시도하지 않는다.
    ChatResult complete(const std::string& instructions, const std::string& userText) {
        return call(instructions, "{\"role\":\"user\",\"content\":\"" + jsonEscape(userText) + "\"}");
    }

private:
    PersonaState persona() { std::lock_guard<std::mutex> lk(mu_); return persona_; }  // 요청 하나는 한 시점의 인격만 쓴다
    ChatResult failed(const Fail& f) { return {false, failText(f)}; }
    // 응답 요청 한 번(대화·번역·생성 공통). input 은 input 배열의 내용, tools 는 비었거나 "tools":[...], 이다.
    ChatResult call(const std::string& instructions, const std::string& input, const std::string& tools = std::string(), std::string* raw = nullptr, std::shared_ptr<onecall::Voice>* voice = nullptr, LiveCall* live = nullptr, Web* by = nullptr) {
        const std::string model = model_ ? model_() : std::string();
        if (model.empty()) return failed({"model_missing"});
        Fail f; std::string token;
        if (!auth_.accessToken(token, f)) return failed(f);
        const std::string body = "{\"model\":\"" + jsonEscape(model) + "\"," + tools + "\"instructions\":\"" + jsonEscape(instructions) + "\",\"input\":[" + input + "],\"store\":false,\"stream\":true}";
        const std::string headers = "Accept: text/event-stream\r\nContent-Type: application/json\r\nAuthorization: Bearer " + token;
        ++requestCounter();
        if (voice) {  // 오는 대로 받는다: 한국어 쪽이 끝나면 돌아오고, 일본어는 voice 에 남아 이어서 온다
            *voice = std::make_shared<onecall::Voice>([&web = web_, url = auth_.endpoints().responses, headers, body](Flow& flow) { return web.stream("POST", url, headers, body, flow); }, events(), live ? live->reader : nullptr);
            const onecall::Voice::Answer a = live ? live->pump(*voice) : (*voice)->answer();
            if (a.ok) { ChatResult ok{true, a.text}; ok.meta = a.meta; return ok; }
            if (!a.error.empty()) { ChatResult no{false, a.error}; no.meta.refused = a.meta.refused; return no; }
            if (a.res.err != HttpResponse::Err::None) return failed(transportFail(a.res));
            if (a.res.status == 401) auth_.invalidate();
            return failed(a.res.status == 200 ? Fail{"stream_incomplete", "", 200} : httpFail(a.res.status == 401 ? "auth_expired" : "http_error", a.res));
        }
        const HttpResponse r = (by ? *by : web_).send("POST", auth_.endpoints().responses, headers, body);
        if (r.err != HttpResponse::Err::None) return failed(transportFail(r));
        if (r.status == 401) { auth_.invalidate(); f = httpFail("auth_expired", r); return failed(f); }  // 다음 요청에서 갱신한다. 이 요청은 다시 보내지 않는다
        if (r.status != 200) return failed(httpFail("http_error", r));
        if (onResponse) onResponse(r.body);
        if (raw) *raw = r.body;
        std::string text; ResponseMeta meta;
        if (!readStream(r.body, r.status, text, meta, f)) { ChatResult no = failed(f); no.meta.refused = meta.refused; return no; }
        text = printable(text); meta.contentLen = text.size();
        ChatResult ok{true, text}; ok.meta = meta; return ok;
    }
    static onecall::Wire events() {
        return {"\n\n", [](const std::string& block, std::string& delta, ResponseMeta& meta, std::string& error) {
            Fail f; const bool done = readStream(block, 200, delta, meta, f);
            delta = printable(delta);
            if (done) return onecall::Got::Done;
            if (f.reason == "stream_incomplete") return onecall::Got::More;  // 완료 신호가 아직 오지 않았다
            error = failText(f); return onecall::Got::Failed;
        }};
    }
    ChatResult send(const std::string& input, const std::vector<std::string>& hits, const std::string& screen = std::string(), bool web = false, bool talk = false, const LiveSink* sink = nullptr) {
        const PersonaState now = persona();
        if (!now.ok()) return {false, personaErrorText(now.err)};
        const std::string lang = answerLanguage(language ? language() : std::string());
        const std::string system = assembleSystem(now, memoryPrompt ? memoryPrompt() : std::string(), lang);
        std::vector<std::string> recent{input};  // 위기 표현을 보는 범위: 이 입력과 최근 사용자 말
        std::vector<std::string> said;           // 맥락에 든 최근 답(5개까지)
        std::string items = exampleItems(now, "developer");  // 예시 턴은 최근 맥락 앞(Issue #87)
        {
            std::lock_guard<std::mutex> lk(mu_);
            size_t bytes = input.size(), first = 0;
            for (const auto& m : history_) bytes += m.second.size();
            while (first < history_.size() && (history_.size() - first > kMaxHistoryMessages || bytes > kMaxContextBytes)) {
                bytes -= history_[first].second.size() + history_[first + 1].second.size(); first += 2;
            }
            for (size_t i = first; i < history_.size(); ++i) {
                items += std::string("{\"role\":\"") + history_[i].first + "\",\"content\":\"" + jsonEscape(history_[i].second) + "\"},";
                (history_[i].first == "user" ? recent : said).push_back(history_[i].second);
            }
        }
        const answercheck::Context context = checkContext(hits, now.nonhuman, recent, lang == "ko");
        if (!now.tailNote.empty()) items += "{\"role\":\"developer\",\"content\":\"" + jsonEscape(now.tailNote) + "\"},";  // Issue #97: 측정 전용, 비어 있으면 없다
        const size_t slot = items.size();  // 일본어 지시가 들어갈 자리
        const bool voiced = dubbing && dubbing() && lang == "ko";  // 답변 언어가 한국어가 아니면 재지 않은 길이라 지금까지처럼 따로 번역한다
        if (wantsGuardNote(hits, context)) items += "{\"role\":\"developer\",\"content\":\"" + jsonEscape(kPersonaGuardNote) + "\"},";
        if (!screen.empty()) items += "{\"role\":\"developer\",\"content\":\"" + jsonEscape(materialNote(screen, web) + screen) + "\"},";  // 이 요청에만. 맥락에는 넣지 않는다
        const std::string pcNote = !talk && pcState ? pcState() : std::string();
        items += requestNotes("developer", talk, context.crisis, cannotNote, pcNote);
        if (!talk && screen.empty() && !context.crisis) items += traitNote(now, "developer", input, said);
        const std::string tail = std::string("{\"role\":\"") + (talk ? "developer" : "user") + "\",\"content\":\"" + jsonEscape(input) + "\"}";
        std::shared_ptr<onecall::Voice> voice;
        const auto request = [&](const char* note, std::shared_ptr<onecall::Voice>* v, LiveCall* live) {
            std::string all = items + (note ? "{\"role\":\"developer\",\"content\":\"" + jsonEscape(note) + "\"}," : std::string()) + tail;
            const std::string name = nameNote ? nameNote() : std::string();
            if (v && voiced) all.insert(slot, "{\"role\":\"developer\",\"content\":\"" + jsonEscape(live ? sentences::instruction(now, name) : onecall::instruction(now, name)) + "\"},");
            return call(system, all, std::string(), nullptr, v, live);
        };
        const bool plain = screen.empty() && !talk, scened = !now.narration.empty();
        ChatResult res = sink && !holds(context) ? liveAnswer(*sink, {context, askedNow(recent), scened, voiced}, voice, request) : checkedAnswer([&](const char* note) {
            const ChatResult one = askWithVoice(voiced, scened, plain, askedNow(recent), voice, [&](std::shared_ptr<onecall::Voice>* v) { return request(note, v, nullptr); });
            return one.ok && nothing(one, plain) ? failed({"response_empty"}) : one;  // 작업·기억·알림 줄만 온 답은 정상(PR #123 R1-1, Issue #168)
        }, context);
        if (res.ok && nothing(res, plain)) return failed({"response_empty"});
        if (!res.ok) return res;
        std::string& text = res.text;
        if (text.size() > kMaxReplyBytes) {
            size_t n = kMaxReplyBytes;
            while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
            text.resize(n);
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            history_.emplace_back(talk ? "developer" : "user", screen.empty() ? input : input + materialMark(screen, web));
            history_.emplace_back("assistant", historyReply(res, !screen.empty()));  // chat.hpp 와 같다
            while (history_.size() > kMaxHistoryMessages) history_.erase(history_.begin(), history_.begin() + 2);
        }
        res.scened = scened; res.voice = std::move(voice);
        noteSaid(res, pcNote, recent);
        return res;
    }
    Auth& auth_;
    Web& web_;
    PersonaState persona_;
    std::function<std::string()> model_;
    std::mutex mu_;
    std::vector<std::pair<std::string, std::string>> history_;
};

}  // namespace chatgpt
