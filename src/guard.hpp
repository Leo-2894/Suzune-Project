#pragma once
// 로컬 서버 요청 검사. 참고: CPP_A web_server.hpp 의 webOriginAllowed/webTokenEqual (개념만 가져와 새로 작성).
#include <map>
#include <string>

struct Request {
    std::string method, path, body;
    std::map<std::string, std::string> headers;  // 키는 소문자
};

inline std::string header(const Request& r, const std::string& k) {
    auto it = r.headers.find(k);
    return it == r.headers.end() ? std::string() : it->second;
}

// 상수 시간 비교(길이는 공개되어도 무방).
inline bool tokenEqual(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char d = 0;
    for (size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
    return d == 0;
}

// Host 는 항상 authority(127.0.0.1:포트)와 같아야 한다(DNS rebinding 방어). Origin 이 있으면 같은 출처여야 한다.
inline bool originAllowed(const Request& r, const std::string& authority) {
    if (header(r, "host") != authority) return false;
    auto it = r.headers.find("origin");
    if (it != r.headers.end() && it->second != "http://" + authority) return false;
    auto site = header(r, "sec-fetch-site");
    return site.empty() || site == "same-origin" || site == "none";
}

// API 는 출처 + 토큰 + 같은 출처의 Origin 헤더가 모두 있어야 한다.
inline bool apiAllowed(const Request& r, const std::string& authority, const std::string& token) {
    return originAllowed(r, authority) && r.headers.count("origin") &&
           tokenEqual(header(r, "authorization"), "Bearer " + token);
}
