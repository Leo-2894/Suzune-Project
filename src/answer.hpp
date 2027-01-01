#pragma once
// 답 하나의 모양과, 답에서 앱의 줄(지문, 작업 제안, 기억, 알림)을 떼는 법. chat.hpp(공급자)와 sentences.hpp(문장마다 받기)가 같이 쓴다.
#include <memory>
#include <string>
#include <vector>
#include "onecall.hpp"
#include "proactive.hpp"

constexpr size_t kMaxReplyBytes = 8000;               // 화면에 보낼 응답 길이 상한

// ok=false 이면 text 는 사용자에게 보일 실패 사유. system=true 이면 앱이 직접 만든 "시스템 안내"(모델 응답이 아님).
// dub* 는 명령 처리 계층이 채운다: dub 는 이 답변의 더빙 번호(0 이면 더빙 없음), dubNote 는 더빙을 못 하는 이유, dubStop 은 이전 음성을 취소했다는 표시.
// scened 는 이 답에 지문 형식을 요청했다는 표시(공급자가 채운다). 명령 처리 계층이 text 를 scene(회색 지문), emotion, 대사(text)로 나눈다.
// mem 은 답에서 떼어 낸 기억 요약(없으면 빈 문자열), memNo 는 바꾸려는 기억 번호(0 이면 새 기억). notice 는 답과 따로 보일 시스템 안내(음성·모델 맥락에 넣지 않는다).
// taskName·taskWords 는 답에서 떼어 낸 작업 제안 줄(Issue #121)의 동작 이름과 대상이고, taskJson 은 화면의 승인 칸에 보낼 대기 작업이다(명령 처리 계층이 채운다).
// live 는 이 답의 대사를 문장마다 이미 내보냈다는 표시이고, cut 은 그 답이 끝까지 오지 못한 이유다(끝까지 왔으면 비어 있다, Issue #168).
// sources·queries 는 웹 검색(Issue #121 ④)이 받은 출처 주소와 실제로 쓰인 검색어다(답 아래에 보인다).
struct ChatResult { bool ok; std::string text; bool system = false; ResponseMeta meta; unsigned dub = 0; std::string dubNote; bool dubStop = false; bool scened = false; std::string scene, emotion; long long memNo = 0; std::string mem, notice; size_t turn = 0; bool calibrate = false; bool mic = false; bool alarm = false; std::string chores; std::string taskName, taskWords, taskJson; std::string callNote; std::vector<std::string> sources, queries; std::string first; std::vector<std::string> remind; std::string pcNote, said; std::shared_ptr<onecall::Voice> voice; bool live = false; std::string cut, omitted, added; std::vector<std::string> opened; std::string board; };  // opened: 검색 도구가 연 주소(#177 최저가 찾기의 다시 보기), board: 화면이 그릴 값 표와 단추(JSON)  // added: 문장마다 보인 답 뒤에 앱이 이은 말(작업의 결과)  // omitted: 화면에서 뺀 일본어(더빙인지 답의 글인지 알 수 없는 것)  // voice: 이 답과 한 호출로 오는 일본어(Issue #158). 명령 처리 계층이 더빙에 넘기고 비운다  // pcNote, said: 이 요청에 붙인 PC 상태와 최근 사용자 말. 기억에서 PC 수치를 거르는 데만 쓰고 바로 버린다(#162)  // chores: 답 아래에 단추와 함께 보일 할 일(JSON 배열, Issue #139 §4-3)  // turn: 이 답의 /debug 턴 번호(0 은 없음)  // remind: 답에서 떼어 낸 알림 줄 원문(Issue #126 범위 3)  // first: 대화 검색에서 검색 전에 한 첫 답(#126 범위 0-2)  // calibrate: /cal 이 화면에 보정 대화 창을 열게 한다  // alarm: /alarm 이 화면에 알림 목록을 열게 한다(Issue #131 §6)

// ---- 회색 지문(Issue #58) ----
// 대화와 같은 호출에서 받는다. 코드에는 형식 지시만 두고, 어떤 지문을 쓸지는 인격 파일의 narration 구역이 정한다.
constexpr const char* kSceneInstruction =
    "[지문 형식] 장면 지문이 필요할 때만, 답의 맨 첫 줄에 `[scene:감정] 지문` 한 줄을 쓰고 다음 줄부터 대사를 쓴다. "
    "감정은 shy(부끄러움), annoyed(언짢음), surprised(놀람), concerned(걱정), pleased(누그러짐), tired(지침), none(없음) 중 영어 이름 하나다. "
    "지문 줄은 답당 최대 한 줄이고 대사 없이 지문만 보내지 않는다. 지문이 필요 없으면 지문 줄 없이 대사만 쓴다. "
    "사용자가 답의 형식(줄 수, 단어, 문장 수, 코드, 표 등)을 지정했으면 지문 줄을 붙이지 않는다.";
constexpr size_t kMaxSceneChars = 160;  // 이보다 긴 첫 줄은 지문이 아니라 답일 수 있어 나누지 않는다

// 첫 글 줄이 "[scene:감정] 지문"이고 뒤에 대사가 남을 때만 나눈다. 아니면 아무것도 바꾸지 않아 원문이 그대로 대사다.
inline void splitScene(ChatResult& r) {
    const std::string& t = r.text;
    const size_t start = t.find_first_not_of(" \t\r\n");
    if (start == std::string::npos || t.compare(start, 7, "[scene:") != 0) return;
    const size_t close = t.find(']', start + 7), end = t.find('\n', start);
    if (close == std::string::npos || end == std::string::npos || close > end) return;
    const std::string emotion = t.substr(start + 7, close - start - 7);
    bool known = false;
    for (const char* e : {"shy", "annoyed", "surprised", "concerned", "pleased", "tired", "none"}) known = known || emotion == e;
    const size_t a = t.find_first_not_of(" \t\r", close + 1), b = t.find_last_not_of(" \t\r\n", end);
    if (!known || a >= end || b < a) return;
    const std::string scene = t.substr(a, b - a + 1);
    size_t chars = 0; for (unsigned char c : scene) if ((c & 0xC0) != 0x80) ++chars;
    const size_t first = t.find_first_not_of(" \t\r\n", end);  // 대사의 첫 글자
    if (chars > kMaxSceneChars || first == std::string::npos) return;
    r.scene = scene; r.emotion = emotion == "none" ? std::string() : emotion;
    r.text = t.substr(t.rfind('\n', first) + 1);  // 빈 줄만 버리고 대사의 들여쓰기는 둔다
}

// 화면과 음성에 나가는 답의 지문 줄. 감정 이름이 목록에 없으면 감정 없는 지문으로 보고, 지문으로 나눌 수 없으면(대사 없음, 너무 긺) 표시만 뗀다(Issue #168).
inline void cleanScene(ChatResult& r) {
    splitScene(r);
    const size_t at = r.text.find_first_not_of(" \t\r\n");
    if (!r.scene.empty() || at == std::string::npos || r.text.compare(at, 7, "[scene:") != 0) return;
    const size_t close = r.text.find(']', at);
    if (close == std::string::npos || r.text.find('\n', at) < close) return;
    ChatResult none{true, "[scene:none" + r.text.substr(close)}; splitScene(none);
    if (!none.scene.empty()) { r.scene = none.scene; r.text = none.text; return; }
    const size_t rest = r.text.find_first_not_of(" \t\r\n", close + 1);
    r.text = rest == std::string::npos ? std::string() : r.text.substr(rest);
}

// ---- 작업 제안 줄(Issue #121) ----
// 형식은 답의 한 줄 "[task:동작] 대상"이다(지시문은 tasks.hpp). 첫 줄의 동작·대상만 쓰고, 표시가 든 줄은 모두 답에서 떼어 화면·음성·맥락·/debug 에 남기지 않는다.
// 제안일 뿐이라 실행 여부는 앱(tasks.hpp)이 정한다. 형식이 틀린 표시도 떼어 내고, 그때 동작 이름은 비어 있어 기본 거부된다.
inline void splitTask(ChatResult& r) {
    constexpr size_t npos = std::string::npos;
    const std::string& t = r.text;
    std::string kept; bool removed = false;
    for (size_t pos = 0; pos < t.size();) {
        const size_t end = t.find('\n', pos), next = end == npos ? t.size() : end + 1;
        const std::string line = t.substr(pos, next - pos); pos = next;
        std::string low = line; for (char& c : low) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        const size_t cut = low.find("[task");
        if (cut == npos) { kept += line; continue; }
        if (!removed) {
            const size_t colon = cut + 5 < low.size() && low[cut + 5] == ':' ? cut + 6 : npos, close = low.find(']', cut);
            if (colon != npos && close != npos && close > colon) {
                const std::string name = low.substr(colon, close - colon);
                if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyz.") == npos) r.taskName = name;  // "volume.set" 같은 #131 동작 이름
                const size_t a = line.find_first_not_of(" \t", close + 1), b = line.find_last_not_of(" \t\r\n*_`");
                if (a != npos && b != npos && b >= a) r.taskWords = line.substr(a, b - a + 1);
            }
            if (r.taskName.empty()) r.taskName = "?";  // 틀린 표시: 동작 표에 없어 거부된다
        }
        removed = true;
        std::string before = line.substr(0, cut);
        if (before.find_first_not_of(" \t*_`>-#(") == npos) continue;
        before.resize(before.find_last_not_of(" \t*_`(") + 1);
        kept += before; if (end != npos) kept += '\n';
    }
    if (!removed) return;
    const size_t a = kept.find_first_not_of("\r\n"), b = kept.find_last_not_of(" \t\r\n");
    r.text = a == npos || b == npos ? std::string() : kept.substr(a, b - a + 1);
}

// ---- 기억 요약 줄(Issue #62) ----
// 형식은 답의 끝에 한 줄 "[mem:new] 내용" 또는 "[mem:번호] 내용"이다(지시문은 memory.hpp). 형식이 틀려도 답에서는 떼어 낸다.
// shortcut: 대괄호 등 아래에 적은 표시만 알아본다. 모델이 전혀 다른 표시를 쓰거나 요약을 여러 줄에 쓰면 그 글은 답에 남는다.
inline void splitMemory(ChatResult& r) {
    for (std::string line; r.remind.size() < 4 && !(line = proactive::cutLine(r.text)).empty();) r.remind.push_back(line);  // 알림 줄(Issue #126 범위 3)도 맥락·화면에 남기지 않는다. 뜻은 명령 처리 계층이 시계와 함께 읽는다
    splitTask(r);  // 모든 공급자가 답을 받자마자 이 함수를 부른다. 작업 제안 줄도 여기서 함께 뗀다(Issue #121)
    constexpr size_t npos = std::string::npos;
    const std::string& t = r.text;
    std::string kept; bool removed = false, fenced = false;
    for (size_t pos = 0; pos < t.size();) {
        const size_t end = t.find('\n', pos), next = end == npos ? t.size() : end + 1;
        const std::string line = t.substr(pos, next - pos); pos = next;
        std::string low = line; for (char& c : low) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        const size_t first = low.find_first_not_of(" \t");
        if (first != npos && low.compare(first, 3, "```") == 0 && low.find("[mem") == npos) { fenced = !fenced; kept += line; continue; }
        // 형식에 맞는 표시의 위치와 번호. 맞으면 true.
        auto parse = [&](size_t p, long long& no, size_t& body) {
            if (low.compare(p, 5, "[mem:") != 0) return false;
            size_t q = low.find_first_not_of(' ', p + 5); if (q == npos) return false;
            if (low.compare(q, 4, "new]") == 0) { no = 0; body = q + 4; return true; }
            size_t d = q; long long v = 0; while (d < low.size() && d - q < 15 && low[d] >= '0' && low[d] <= '9') v = v * 10 + (low[d++] - '0');
            if (d == q || d >= low.size() || low[d] != ']' || v == 0) return false;
            no = v; body = d + 1; return true;
        };
        size_t cut = npos; long long no = 0; size_t body = 0;
        if (fenced) {  // 코드 안에서는 형식에 정확히 맞는 표시만 뗀다(설정 파일의 [memory] 같은 글은 답이다)
            for (size_t p = low.find("[mem:"); p != npos && cut == npos; p = low.find("[mem:", p + 1)) if (parse(p, no, body)) cut = p;
        } else {
            cut = low.find("[mem:"); const size_t other = low.find("[memory:"); if (other < cut) cut = other;
            const size_t head = low.find_first_not_of(" \t*_`>-#");  // 줄 앞의 꾸밈 뒤에서 시작하는 틀린 표시
            if (head != npos && head < cut) {
                auto at = [&](const char* w) { return low.compare(head, std::char_traits<char>::length(w), w) == 0; };
                auto tag = [&](const char* w) { const size_t a = head + std::char_traits<char>::length(w); return at(w) && (a >= low.size() || low[a] < 'a' || low[a] > 'z'); };
                if (tag("[mem") || tag("[memory") || at("[기억:") || at("[기억]") || at("mem:new") || at("(mem:") || at("【mem")) cut = head;
            }
            if (cut != npos && !parse(cut, no, body)) body = 0;
        }
        if (cut == npos) { kept += line; continue; }
        removed = true;
        if (body && r.mem.empty()) {
            const size_t a = line.find_first_not_of(" \t", body), b = line.find_last_not_of(" \t\r\n*_`");
            if (a != npos && b != npos && b >= a) { r.mem = line.substr(a, b - a + 1); r.memNo = no; }
        }
        std::string before = line.substr(0, cut);
        if (before.find_first_not_of(" \t*_`>-#(") == npos) continue;  // 표시 앞에 말이 없으면 줄 전체를 버린다
        before.resize(before.find_last_not_of(" \t*_`(") + 1);
        kept += before; if (end != npos) kept += '\n';
    }
    if (!removed) return;
    const size_t a = kept.find_first_not_of("\r\n"), b = kept.find_last_not_of(" \t\r\n");
    r.text = a == npos || b == npos ? std::string() : kept.substr(a, b - a + 1);
}
