#pragma once
// 전송 계층의 모양과 응답 메타정보. chat.hpp(공급자)와 onecall.hpp(답과 일본어를 한 호출로 받기)가 같이 쓴다.
#include <atomic>
#include <functional>
#include <string>

// 응답 메타정보(/debug 용). 메모리에만 있다. 응답에 없는 필드는 -1 또는 빈 문자열이고 /debug 에서 "없음"으로 적힌다.
struct ResponseMeta {
    std::string doneReason;
    long long evalCount = -1, promptEvalCount = -1;
    size_t contentLen = 0;  // 응답 content 의 바이트 길이(화면 상한으로 자르기 전)
    std::string guard;      // 입력 검사가 감지한 패턴 이름(쉼표 구분). 이름뿐이고 입력 원문은 담지 않는다. 없으면 빈 문자열
    std::string time;       // 응답 시각. 명령 처리 계층이 채운다
    unsigned extraCalls = 0;  // 답 점검의 다시 받기로 더 부른 수(0 또는 1, Issue #93)
    bool refused = false;     // 모델이나 서버가 내용 때문에 답을 거절했다(거절 이벤트, content_filter)
};

// HTTP 계층은 주입한다. 자동 검사는 가짜 계층을, 실제 실행은 winhttp.hpp 의 WinHttpTransport 를 쓴다.
struct HttpResponse {
    enum class Err { None, Connect, Timeout } err = Err::None;  // None 이 아니면 status/body 는 무의미
    int status = 0;
    std::string body;
    long retryAfterSec = -1;  // Retry-After 헤더(초). 없거나 숫자가 아니면 -1
    std::string location;     // 3xx 의 Location 헤더(ASCII). 리디렉션은 따라가지 않는다
};

// 오는 대로 받는 요청 하나(Issue #158). 보내는 쪽과 받는 쪽이 같이 본다. 글이 오기 전에는 firstMs 까지, 오기 시작하면(begun) idleMs 동안 조용하거나 모두 totalMs 가 지날 때 끊는다.
struct Flow {
    std::function<void(int status, const std::string& bytes)> onData;
    std::atomic<bool> stop{false}, begun{false};  // stop: 바로 끊는다. begun: 받는 쪽이 첫 글자에서 켠다
    unsigned firstMs = 60000, idleMs = 20000, totalMs = 150000;
    size_t maxBody = 8 << 20;  // 두 언어가 한 응답에 오고 글자 몇 개마다 이벤트가 하나라, 다른 요청의 상한(1MB)을 긴 답이 넘는다
    HttpResponse whole(HttpResponse r) { if (r.err == HttpResponse::Err::None && onData) onData(r.status, r.body); return r; }
};

struct HttpTransport {
    virtual ~HttpTransport() = default;
    // authorization 은 Authorization 헤더 값 전체("Bearer ..."). 구현은 이 값을 기록·출력하지 않는다.
    virtual HttpResponse post(const std::string& authorization, const std::string& jsonBody) = 0;
    // 오는 대로 받는 요청. 이것을 따로 만들지 않은 구현(가짜)은 다 받은 뒤 한 번에 넘긴다.
    virtual HttpResponse stream(const std::string& authorization, const std::string& jsonBody, Flow& flow) { return flow.whole(post(authorization, jsonBody)); }
};
