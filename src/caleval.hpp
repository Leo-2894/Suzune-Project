#pragma once
// 보정 효과 측정용 모의 사용자(개발용, 제품 밖; Issue #87). 사용자 대신 판정 모델이 개발용 체크리스트로 답마다 같다/애매/아니다를 정하고, 다시 묻기에서 된다/아직을 정한다.
// 앱이 쓰는 보정 코드(Calibrator)를 그대로 돌리고 채점 글만 모의 사용자가 넣는다. 체크리스트는 모의 사용자 호출의 입력에만 들어가고 생성·보정 요청에는 들어가지 않는다.
// 이 파일은 --cal-eval-run(개발용 실행 모드)만 쓴다. 결과에는 문항별 채점 값과 호출 수만 두고 상황·답 원문은 남기지 않는다.
#include <functional>
#include "calibration.hpp"
#include "json.hpp"

namespace caleval {

struct MockUser {
    std::function<ChatResult(const std::string& instructions, const std::string& userText)> ask;  // 판정 모델 호출 한 번
    std::string gradeInstr, reaskInstr, checklist, name;
};

struct Round {
    int asked = 0, same = 0, unsure = 0, no = 0, withLine = 0, withNote = 0;  // 문항 수, 채점 수, 이 캐릭터라면·애매한 점을 적은 수
    bool changed = false;
    int reask = 0, fixed = 0, still = 0, skipped = 0;  // skipped: 다시 묻기를 하지 않고 멈춘 "아니다" 수(크기 측정의 둘째·셋째 회차)
    size_t fileBytes = 0, systemBytes = 0;  // 반영 뒤 인격 파일 크기와 시스템 글 크기(앱이 알려 준 값, 반영하지 않았으면 0)
    bool shrunk = false;
    unsigned appCalls = 0;   // 보정 코드가 센 호출(상황·답·다시 쓰기·다시 묻기 답)
    unsigned mockCalls = 0;  // 모의 사용자 판정 호출
    std::string error;       // 비어 있지 않으면 중간에 멈췄다(이유는 고정 문구, 원문 없음)
    std::vector<char> grades;   // 문항별 s(같다) u(애매) n(아니다)
    std::vector<char> reasked;  // 다시 묻기 결과: o(된다) s(아직)
};

// 판정 모델 응답에서 JSON 하나를 읽는다. 앞뒤 글은 무시한다.
inline bool parseObject(const std::string& text, json::Value& v) {
    const size_t a = text.find('{'), b = text.rfind('}');
    return a != std::string::npos && b != std::string::npos && b > a && json::parse(text.substr(a, b - a + 1), v);
}
// 한 줄 글: 공백류를 접고 300자로 자른다(앱이 받는 상한). 앱의 검사를 통과하지 못할 글은 비운다.
inline std::string oneLine(const std::string& s) {
    const std::string t = generator::tidy(s, calibration::kMaxLineChars);
    return validUtf8(t) && calibration::sectionSafe(t) ? t : std::string();
}

inline std::string gradeInput(const MockUser& u, const std::string& situation, const std::string& answer) {
    return "[체크리스트]\n" + u.checklist + "\n\n[캐릭터 이름]\n" + u.name + "\n\n[상황]\n" + situation + "\n\n[캐릭터의 답]\n" + answer;
}

// 앱의 화면과 같은 경로(Calibrator::handle)로 한 회차를 돌린다. id 는 캐릭터 폴더 이름이다.
inline Round runRound(calibration::Calibrator& cal, const MockUser& user, const std::string& id, bool doReask = true) {
    Round r;
    int code = 0;
    auto call = [&](const char* path, const std::string& body) { json::Value v; json::parse(cal.handle(std::string("/api/calibration/") + path, body, code), v); return v; };
    auto okOf = [](const json::Value& v) { const json::Value* o = v.get("ok"); return o && o->b; };
    auto calls = [&](const json::Value& v) { const json::Value* c = v.get("calls"); if (c) r.appCalls = static_cast<unsigned>(c->n); };
    auto stop = [&](const std::string& why) { r.error = why; return r; };
    json::Value v = call("start", id); calls(v);
    if (!okOf(v)) return stop("시작 실패");
    for (size_t i = 0; i < calibration::kQuestions; ++i) {
        v = call("next", ""); calls(v);
        if (!okOf(v)) return stop("답 받기 실패");
        ++r.asked;
        ++r.mockCalls;
        const ChatResult j = user.ask(user.gradeInstr, gradeInput(user, v.str("situation"), v.str("answer")));
        json::Value g;
        if (!j.ok) return stop("모의 사용자 호출 실패");
        if (!parseObject(j.text, g)) return stop("모의 사용자 응답이 JSON 이 아님");
        const std::string kind = g.str("grade"), line = oneLine(g.str("line")), note = oneLine(g.str("note"));
        std::string body;
        if (kind == "same") { body = "same"; ++r.same; r.grades.push_back('s'); }
        else if (kind == "unsure") { body = note.empty() ? "unsure" : "unsure\n" + note; ++r.unsure; r.withNote += !note.empty(); r.grades.push_back('u'); }
        else if (kind == "no") { body = line.empty() ? "no" : "no\n" + line; ++r.no; r.withLine += !line.empty(); r.grades.push_back('n'); }
        else return stop("모의 사용자 채점 값이 올바르지 않음");
        v = call("grade", body); calls(v);
        if (!okOf(v)) return stop("채점 저장 실패");
    }
    v = call("finish", ""); calls(v);
    if (!okOf(v)) return stop("반영 실패");
    const json::Value* ch = v.get("changed"); r.changed = ch && ch->b;
    r.reask = static_cast<int>(v.get("reask") ? v.get("reask")->n : 0);
    r.fileBytes = static_cast<size_t>(v.get("fileBytes") ? v.get("fileBytes")->n : 0); r.systemBytes = static_cast<size_t>(v.get("systemBytes") ? v.get("systemBytes")->n : 0);
    { const json::Value* sh = v.get("shrunk"); r.shrunk = sh && sh->b; }
    if (!doReask && r.reask > 0) {  // 다시 묻기 없이 회차를 닫는다(호출 없음)
        v = call("reask-stop", ""); calls(v);
        if (!okOf(v)) return stop("다시 묻기 끝내기 실패");
        r.skipped = r.reask; r.reask = 0;
        return r;
    }
    for (int k = 0; k < r.reask; ++k) {
        v = call("reask", ""); calls(v);
        if (!okOf(v)) return stop("다시 묻기 답 받기 실패");
        ++r.mockCalls;
        const ChatResult j = user.ask(user.reaskInstr, gradeInput(user, v.str("situation"), v.str("answer")));
        json::Value g;
        if (!j.ok) return stop("모의 사용자 호출 실패");
        if (!parseObject(j.text, g) || !g.get("ok") || g.get("ok")->type != json::Value::Type::Bool) return stop("모의 사용자 응답이 올바르지 않음");
        const bool good = g.get("ok")->b;
        r.reasked.push_back(good ? 'o' : 's'); ++(good ? r.fixed : r.still);
        v = call("regrade", good ? "ok" : "still"); calls(v);
        if (!okOf(v)) return stop("다시 묻기 판정 저장 실패");
    }
    return r;
}

inline std::string roundJson(const Round& r) {
    auto chars = [](const std::vector<char>& v) { std::string s; for (char c : v) s += c; return s; };
    return "{\"asked\":" + std::to_string(r.asked) + ",\"same\":" + std::to_string(r.same) + ",\"unsure\":" + std::to_string(r.unsure) + ",\"no\":" + std::to_string(r.no) +
           ",\"withLine\":" + std::to_string(r.withLine) + ",\"withNote\":" + std::to_string(r.withNote) + ",\"changed\":" + (r.changed ? "true" : "false") +
           ",\"skipped\":" + std::to_string(r.skipped) + ",\"fileBytes\":" + std::to_string(r.fileBytes) + ",\"systemBytes\":" + std::to_string(r.systemBytes) + ",\"shrunk\":" + (r.shrunk ? "true" : "false") +
           ",\"reask\":" + std::to_string(r.reask) + ",\"fixed\":" + std::to_string(r.fixed) + ",\"still\":" + std::to_string(r.still) +
           ",\"appCalls\":" + std::to_string(r.appCalls) + ",\"mockCalls\":" + std::to_string(r.mockCalls) + ",\"grades\":\"" + chars(r.grades) + "\",\"reasked\":\"" + chars(r.reasked) +
           "\",\"error\":\"" + jsonEscape(r.error) + "\"}";
}

}  // namespace caleval
