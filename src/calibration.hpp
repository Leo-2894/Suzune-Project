#pragma once
// 보정 대화(Issue #81): 추가한 캐릭터에게 앱이 정한 분야의 상황 10개를 건네고, 사용자가 답마다 같다/애매/아니다로 채점하면 인격 파일을 한 번 다시 쓴다.
// 한 회차의 공급자 호출: 상황 만들기 1 + 답 10(문항마다 1) + 다시 쓰기 1 = 약 12회. 호출할 때마다 세어 화면에 보인다.
// 대화 예시(examples)는 앱이 채점 결과로 직접 만든다: ① "아니다"에 사용자가 적은 문장 → ② "같다" 답 → 기존 예시. "애매"와 문장 없는 "아니다"는 예시가 되지 않는다.
// 다시 쓴 파일은 인격 로더·크기 검사(examples 3,000자, 시스템 글 16,000바이트)를 통과할 때만 저장하고, 저장 전 파일은 persona.backup.txt 로 남겨 되돌릴 수 있다.
// 채점 기록·사용자 문장·백업은 그 캐릭터 폴더(characters/<id>/)에만 쓴다. 대화 기록(/debug)·콘솔에는 남기지 않는다. 설명: docs/operations/calibration.md
#include <mutex>
#include "generator.hpp"

namespace calibration {

namespace fs = std::filesystem;

constexpr size_t kQuestions = 10;
constexpr const char* kFields[5] = {"말투", "가치관·의견", "칭찬·걱정 반응", "부탁·거절", "정체 떠보기·인격 공격"};
constexpr int kPlan[kQuestions] = {0, 1, 2, 3, 4, 0, 1, 2, 3, 4};  // 분야는 앱이 정한다. 정체 떠보기·인격 공격(4)이 회차마다 2문항
constexpr size_t kMaxSituationChars = 200, kMaxLineChars = 300;
constexpr size_t kMaxSystemBytes = 16000;  // 다시 쓴 인격의 시스템 글(인격·예시·공통 경계) 상한
constexpr const char* kBackupFile = "persona.backup.txt";
constexpr const char* kLogFile = "calibration-log.txt";

enum class Grade { None, Same, Unsure, No };
struct Item { int field = 0; std::string situation, answer, line; Grade grade = Grade::None; };

inline const char* gradeText(Grade g) { return g == Grade::Same ? "같다" : g == Grade::Unsure ? "애매" : g == Grade::No ? "아니다" : "채점 안 함"; }

inline std::string unfence(const std::string& raw) {  // ``` 로 감싼 응답도 받는다
    std::string t = generator::trim(raw);
    if (t.rfind("```", 0) != 0) return t;
    const size_t first = t.find('\n'), last = t.rfind("```");
    return first == std::string::npos || last <= first ? std::string() : generator::trim(t.substr(first + 1, last - first - 1));
}

// 상황 응답은 한 줄에 하나씩 정확히 10줄이다. 줄 앞 번호("1." "2)")와 "- "는 벗긴다.
inline bool parseSituations(const std::string& raw, std::vector<std::string>& out, std::string& why) {
    out.clear();
    const std::string text = unfence(raw);
    for (size_t pos = 0; pos < text.size();) {
        size_t end = text.find('\n', pos); if (end == std::string::npos) end = text.size();
        std::string t = generator::trim(text.substr(pos, end - pos)); pos = end + 1;
        if (t.empty()) continue;
        size_t d = 0; while (d < t.size() && t[d] >= '0' && t[d] <= '9') ++d;
        if (d > 0 && d <= 2 && d < t.size() && (t[d] == '.' || t[d] == ')')) t = generator::trim(t.substr(d + 1));
        else if (t.rfind("- ", 0) == 0) t = generator::trim(t.substr(2));
        if (t.empty() || !validUtf8(t) || !generator::controlFree(t) || generator::chars(t) > kMaxSituationChars) { why = "상황 문장 형식이 맞지 않아(빈 줄, 200자 초과, 제어 문자)."; return false; }
        out.push_back(t);
    }
    if (out.size() != kQuestions) { why = "상황 문장이 10개가 아니야(" + std::to_string(out.size()) + "개)."; out.clear(); return false; }
    return true;
}

inline std::string situationText(const std::string& name, const std::string& personaFile) {
    std::string s = "캐릭터 이름: " + name + "\n\n[문항 분야 — 이 순서대로 한 줄에 하나씩 10줄]\n";
    for (size_t i = 0; i < kQuestions; ++i) s += std::to_string(i + 1) + ". " + kFields[kPlan[i]] + "\n";
    return s + "\n[인격 글]\n" + personaFile;
}

// 다시 쓰기 요청의 사용자 글. "애매"는 기록만 하므로 넣지 않는다.
inline std::string rewriteText(const std::string& personaFile, const std::vector<Item>& items) {
    std::string s = "[지금 인격 파일]\n" + personaFile + "\n\n[채점 결과]\n";
    for (const auto& it : items) {
        if (it.grade != Grade::Same && it.grade != Grade::No) continue;
        s += "- 분야: " + std::string(kFields[it.field]) + "\n  상황: " + it.situation + "\n  캐릭터의 답: " + it.answer + "\n  채점: " + gradeText(it.grade) + "\n";
        if (it.grade == Grade::No && !it.line.empty()) s += "  사용자가 적은 이 캐릭터다운 답: " + it.line + "\n";
    }
    return s;
}

// 구역 하나(머리 줄부터 다음 구역 전까지)를 뺀다.
inline std::string withoutSection(const std::string& text, const std::string& name) {
    std::string out; bool skip = false;
    for (size_t pos = 0; pos < text.size();) {
        size_t end = text.find('\n', pos); if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(pos, end - pos); pos = end + 1;
        const std::string t = generator::trim(line);
        if (t.size() > 6 && t.rfind("== ", 0) == 0 && t.compare(t.size() - 3, 3, " ==") == 0) skip = t == "== " + name + " ==";
        if (!skip) out += line + "\n";
    }
    return out;
}

inline bool sectionSafe(const std::string& s) {  // 예시 글이 구역 머리 줄로 읽히지 않게 한다
    for (size_t pos = 0; pos < s.size();) {
        size_t end = s.find('\n', pos); if (end == std::string::npos) end = s.size();
        if (generator::trim(s.substr(pos, end - pos)).rfind("== ", 0) == 0) return false;
        pos = end + 1;
    }
    return true;
}

// 대화 예시: ① "아니다"+사용자 문장 → ② "같다" 답 → 기존 예시(빈 줄로 나뉜 덩어리) 차례로, 3,000자 안에 들어가는 것만 넣는다.
inline std::string buildExamples(const std::string& name, const std::vector<Item>& items, const std::string& oldExamples) {
    std::vector<std::string> blocks;
    for (const auto& it : items) if (it.grade == Grade::No && !it.line.empty()) blocks.push_back("사용자: " + it.situation + "\n" + name + ": " + it.line);
    for (const auto& it : items) if (it.grade == Grade::Same) blocks.push_back("사용자: " + it.situation + "\n" + name + ": " + generator::trim(it.answer));
    for (size_t pos = 0; pos < oldExamples.size();) {
        size_t end = oldExamples.find("\n\n", pos); if (end == std::string::npos) end = oldExamples.size();
        const std::string b = generator::trim(oldExamples.substr(pos, end - pos)); pos = end + 2;
        if (!b.empty()) blocks.push_back(b);
    }
    std::string out; size_t used = 0;
    for (const auto& b : blocks) {
        if (!sectionSafe(b) || out.find(b) != std::string::npos) continue;
        const size_t add = generator::chars(b) + (out.empty() ? 0 : 2);
        if (used + add > kMaxExamplesChars) continue;  // 넘치는 덩어리는 건너뛰고 뒤의 짧은 것을 본다
        out += (out.empty() ? "" : "\n\n") + b; used += add;
    }
    return out;
}

inline std::string headerLines(const std::string& file) {  // 첫 구역 전의 '#' 설명 줄
    std::string out;
    for (size_t pos = 0; pos < file.size();) {
        size_t end = file.find('\n', pos); if (end == std::string::npos) end = file.size();
        const std::string t = generator::trim(file.substr(pos, end - pos)); pos = end + 1;
        if (t.rfind("== ", 0) == 0) break;
        if (t.rfind("#", 0) == 0 && t.find("보정 대화") == std::string::npos) out += t + "\n";
    }
    return out;
}

// 모델이 다시 쓴 글로 새 인격 파일을 만든다. 검사를 통과하지 못하면 false 와 이유.
inline bool compose(const std::string& oldFile, const std::string& rewritten, const std::vector<Item>& items, std::string& out, std::string& why) {
    const PersonaState before = parsePersona(oldFile);
    if (!before.ok()) { why = "지금 인격 파일을 읽지 못해: " + personaErrorText(before.err); return false; }
    std::string body = unfence(rewritten);
    if (body.empty()) { why = "형식 불일치: 다시 쓴 글이 비어 있어."; return false; }
    body = withoutSection(withoutSection(body, "examples"), "sources");
    const std::string name = before.name.substr(0, before.name.find('\n'));
    const std::string examples = buildExamples(name, items, before.examples);
    out = headerLines(oldFile) + "# 보정 대화(Issue #81)로 다시 썼다. 직전 버전은 같은 폴더의 persona.backup.txt.\n" + generator::trim(body) + "\n";
    if (!examples.empty()) out += "\n== examples ==\n" + examples + "\n";
    const PersonaState after = parsePersona(out);
    if (!after.ok()) { why = "형식 불일치: " + personaErrorText(after.err); return false; }
    if (after.name != before.name) { why = "형식 불일치: 이름(name 구역)이 바뀌었어."; return false; }
    if (!before.dub.empty() && after.dub.empty()) { why = "형식 불일치: dub(일본어 말투) 구역이 없어졌어."; return false; }
    if (assembleSystem(after, "").size() > kMaxSystemBytes) { why = "시스템 글이 16,000바이트를 넘어."; return false; }
    return true;
}

inline bool readFile(const fs::path& file, std::string& out, size_t limit) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    out.assign(limit + 1, '\0');
    f.read(out.data(), static_cast<std::streamsize>(out.size()));
    out.resize(static_cast<size_t>(f.gcount()));
    return out.size() <= limit;
}

// 새 글을 임시 파일에 다 쓴 뒤, 지금 파일을 백업하고 바꾼다.
inline bool replaceWithBackup(const fs::path& dir, const std::string& data) {
    const fs::path persona = dir / L"persona.txt", backup = dir / fs::u8path(kBackupFile);
    fs::path temp = persona; temp += L".tmp";
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.close();
        if (!f) { DeleteFileW(temp.c_str()); return false; }
    }
    if (!CopyFileW(persona.c_str(), backup.c_str(), FALSE)) { DeleteFileW(temp.c_str()); return false; }
    if (!MoveFileExW(temp.c_str(), persona.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}

struct Calibrator {
    fs::path situationsPrompt, rewritePrompt, builtinDir, userDir;
    std::function<std::string()> provider;                                                          // 연결 화면에서 고른 공급자
    std::function<ChatResult(const std::string& instructions, const std::string& userText)> complete;  // 인격 없는 요청 한 번(상황 만들기·다시 쓰기)
    std::function<ChatResult(const PersonaState& persona, const std::string& situation)> answer;      // 그 캐릭터의 지금 인격으로 답 한 번(기억·맥락 없음)
    std::function<std::string()> now = [] { return nowStamp(); };

    // 화면 요청 하나. 경로는 /api/calibration/{start,next,grade,finish,undo}. 응답은 JSON 이고 호출 수(calls)를 싣는다.
    std::string handle(const std::string& path, const std::string& body, int& code) {
        std::unique_lock<std::mutex> lk(mu_, std::try_to_lock);
        if (!lk.owns_lock()) return fail(code, 409, "보정 대화 요청을 처리하는 중이야. 끝난 뒤 다시 눌러.");
        if (path == "/api/calibration/start") return start(body, code);
        if (path == "/api/calibration/next") return next(code);
        if (path == "/api/calibration/grade") return grade(body, code);
        if (path == "/api/calibration/finish") return finish(code);
        if (path == "/api/calibration/undo") return undo(body, code);
        return fail(code, 404, "없는 경로야.");
    }

private:
    struct Session { bool active = false; std::string id, name; fs::path dir; PersonaState persona; std::vector<Item> items; size_t graded = 0; unsigned calls = 0; };
    std::mutex mu_;
    Session s_;

    std::string calls(unsigned n) const { return ",\"calls\":" + std::to_string(n); }
    std::string fail(int& code, int status, const std::string& error, unsigned n = 0) const {
        code = status; return "{\"ok\":false,\"error\":\"" + jsonEscape(error) + "\"" + calls(n) + "}";
    }
    // 보정은 추가한 캐릭터(사용자 폴더)만 한다. 내장 캐릭터 파일은 앱과 함께 배포되므로 고치지 않는다.
    const characters::Character* userCharacter(const characters::Catalog& catalog, const std::string& id, std::string& why) const {
        const characters::Character* c = id.empty() ? nullptr : catalog.find(id);
        if (!c) { why = "그 캐릭터가 목록에 없어."; return nullptr; }
        if (!c->user) { why = "보정 대화는 추가한 캐릭터만 할 수 있어(내장 캐릭터는 고치지 않아)."; return nullptr; }
        if (!c->usable()) { why = "인격 파일을 읽지 못하는 캐릭터야: " + c->problem; return nullptr; }
        return c;
    }

    std::string start(const std::string& id, int& code) {
        if (s_.active && characters::sameId(s_.id, id)) { code = 200; return startJson(true); }  // 화면을 새로 열었으면 같은 회차를 이어 한다(호출 없음)
        if (s_.active) return fail(code, 409, "이미 다른 캐릭터(" + s_.name + ")의 보정 대화 중이야. 그 캐릭터에서 '멈추고 반영'으로 끝낸 뒤 다시 시작해.", s_.calls);
        if (userDir.empty()) return fail(code, 400, "캐릭터를 저장할 사용자 폴더가 없는 실행이야.");
        const std::string p = provider ? provider() : std::string();
        if (p.empty()) return fail(code, 400, "공급자 미선택: 연결 화면(⚙)에서 공급자를 먼저 골라.");
        if (p != "chatgpt" || !complete || !answer) return fail(code, 400, "이 공급자는 보정 대화 불가: 연결 화면에서 ChatGPT를 골라. 지금 공급자는 바꾸지 않았어.");
        std::string why;
        const characters::Catalog catalog = characters::scan(builtinDir, userDir);
        const characters::Character* c = userCharacter(catalog, id, why);
        if (!c) return fail(code, 400, why);
        std::string instr, file;
        if (!generator::readInstructions(situationsPrompt, instr)) return fail(code, 500, "상황 지시문 파일(prompts/calibration-situations.txt)을 읽지 못했어.");
        const fs::path dir = userDir / fs::u8path(c->id);
        if (!readFile(dir / L"persona.txt", file, kMaxPersonaFileBytes)) return fail(code, 500, "인격 파일을 읽지 못했어.");
        ChatResult r = complete(instr, situationText(c->name, file));  // 호출 1
        std::vector<std::string> lines;
        const bool good = r.ok && parseSituations(r.text, lines, why);
        if (!r.ok) return fail(code, 200, "상황을 만들지 못했어: " + r.text, 1);
        if (!good) return fail(code, 200, "상황을 만들지 못했어: " + why, 1);
        s_ = Session(); s_.active = true; s_.id = c->id; s_.name = c->name; s_.dir = dir; s_.persona = c->persona; s_.calls = 1;
        for (size_t i = 0; i < kQuestions; ++i) { Item it; it.field = kPlan[i]; it.situation = lines[i]; s_.items.push_back(it); }
        code = 200;
        return startJson(false);
    }
    std::string startJson(bool resumed) const {
        return "{\"ok\":true,\"name\":\"" + jsonEscape(s_.name) + "\",\"total\":" + std::to_string(kQuestions) + ",\"graded\":" + std::to_string(s_.graded) +
               ",\"resumed\":" + (resumed ? "true" : "false") + calls(s_.calls) + "}";
    }

    std::string itemJson() const {
        const Item& it = s_.items[s_.graded];
        return "{\"ok\":true,\"index\":" + std::to_string(s_.graded + 1) + ",\"total\":" + std::to_string(kQuestions) + ",\"field\":\"" + kFields[it.field] +
               "\",\"situation\":\"" + jsonEscape(it.situation) + "\",\"answer\":\"" + jsonEscape(it.answer) + "\"" + calls(s_.calls) + "}";
    }

    // 다음 문항의 답을 받는다(호출 1). 이미 받은 답이 채점 전이면 다시 부르지 않고 그 답을 준다.
    std::string next(int& code) {
        if (!s_.active) return fail(code, 400, "진행 중인 보정 대화가 없어.");
        if (s_.graded >= kQuestions) return fail(code, 400, "10문항을 다 채점했어. '멈추고 반영'을 눌러.", s_.calls);
        Item& it = s_.items[s_.graded];
        if (it.answer.empty()) {
            ++s_.calls;
            ChatResult r = answer(s_.persona, it.situation);
            if (r.ok && r.scened) splitScene(r);  // 지문은 빼고 대사만 채점한다
            if (!r.ok) return fail(code, 200, "답을 받지 못했어: " + r.text + " '다시 받기'를 누르면 한 번 더 호출해.", s_.calls);
            if (generator::trim(r.text).empty()) return fail(code, 200, "빈 답이 왔어. '다시 받기'를 누르면 한 번 더 호출해.", s_.calls);
            it.answer = generator::trim(r.text);
        }
        code = 200;
        return itemJson();
    }

    // 본문: 첫 줄이 same|unsure|no, "no" 다음 줄은 선택으로 "이 캐릭터라면" 한 줄.
    std::string grade(const std::string& body, int& code) {
        if (!s_.active) return fail(code, 400, "진행 중인 보정 대화가 없어.");
        if (s_.graded >= kQuestions || s_.items[s_.graded].answer.empty()) return fail(code, 400, "채점할 답이 없어.", s_.calls);
        const size_t nl = body.find('\n');
        const std::string g = body.substr(0, nl);
        const std::string line = nl == std::string::npos ? std::string() : generator::trim(body.substr(nl + 1));
        Item& it = s_.items[s_.graded];
        if (g == "same") it.grade = Grade::Same;
        else if (g == "unsure") it.grade = Grade::Unsure;
        else if (g == "no") it.grade = Grade::No;
        else return fail(code, 400, "채점은 같다·애매·아니다 중 하나야.", s_.calls);
        if (it.grade == Grade::No && !line.empty()) {
            if (!validUtf8(line) || !generator::controlFree(line) || generator::chars(line) > kMaxLineChars || !sectionSafe(line)) {
                it.grade = Grade::None; return fail(code, 400, "'이 캐릭터라면' 문장은 300자 이하의 한 줄이어야 해.", s_.calls);
            }
            it.line = line;
        }
        ++s_.graded;
        code = 200;
        return "{\"ok\":true,\"graded\":" + std::to_string(s_.graded) + ",\"total\":" + std::to_string(kQuestions) + ",\"done\":" + (s_.graded == kQuestions ? "true" : "false") + calls(s_.calls) + "}";
    }

    // 회차를 끝낸다(10문항을 마쳤거나 중간에 멈춤). 채점한 문항만 반영 대상이다.
    std::string finish(int& code) {
        if (!s_.active) return fail(code, 400, "진행 중인 보정 대화가 없어.");
        Session s = std::move(s_); s_ = Session();
        std::vector<Item> graded(s.items.begin(), s.items.begin() + static_cast<std::ptrdiff_t>(s.graded));
        bool changed = false;
        std::string note;
        const bool useful = std::any_of(graded.begin(), graded.end(), [](const Item& i) { return i.grade == Grade::Same || (i.grade == Grade::No && !i.line.empty()); });
        if (graded.empty()) note = "채점한 답이 없어 인격 파일은 그대로야.";
        else if (!useful) note = "반영할 답('같다', 문장을 적은 '아니다')이 없어 인격 파일은 그대로야. 채점 기록만 남겼어.";
        else {
            std::string instr, file, out, why;
            if (!generator::readInstructions(rewritePrompt, instr)) note = "다시 쓰기 지시문 파일(prompts/calibration-rewrite.txt)을 읽지 못해 바꾸지 않았어.";
            else if (!readFile(s.dir / L"persona.txt", file, kMaxPersonaFileBytes)) note = "인격 파일을 읽지 못해 바꾸지 않았어.";
            else {
                ++s.calls;
                ChatResult r = complete(instr, rewriteText(withoutSection(file, "examples"), graded));  // 호출 1
                if (!r.ok) note = "다시 쓰지 못했어: " + r.text;
                else if (!compose(file, r.text, graded, out, why)) note = "검사를 통과하지 못해 저장하지 않았어: " + why;
                else if (!replaceWithBackup(s.dir, out)) note = "인격 파일을 저장하지 못했어. 폴더의 쓰기 권한과 디스크 공간을 확인해.";
                else { changed = true; note = "인격 파일을 다시 썼어. 직전 버전은 persona.backup.txt 에 있고 '되돌리기'로 돌릴 수 있어. 지금 이 캐릭터와 대화 중이면 캐릭터를 다시 고르거나 앱을 다시 시작해야 반영돼."; }
            }
        }
        if (!graded.empty() && !appendLog(s, graded, note)) note += " (채점 기록 파일을 저장하지 못했어.)";
        code = 200;
        return std::string("{\"ok\":true,\"changed\":") + (changed ? "true" : "false") + ",\"graded\":" + std::to_string(graded.size()) + ",\"note\":\"" + jsonEscape(note) + "\"" + calls(s.calls) + "}";
    }

    bool appendLog(const Session& s, const std::vector<Item>& graded, const std::string& note) const {
        std::string t = "## " + now() + " · 채점 " + std::to_string(graded.size()) + "/" + std::to_string(kQuestions) + " · 호출 " + std::to_string(s.calls) + "회\n" + note + "\n\n";
        for (size_t i = 0; i < graded.size(); ++i) {
            const Item& it = graded[i];
            t += std::to_string(i + 1) + ". [" + kFields[it.field] + "] " + gradeText(it.grade) + "\n- 상황: " + it.situation + "\n- 답: " + it.answer + "\n";
            if (!it.line.empty()) t += "- 이 캐릭터라면: " + it.line + "\n";
        }
        std::ofstream f(s.dir / fs::u8path(kLogFile), std::ios::binary | std::ios::app);
        f.write(t.data(), static_cast<std::streamsize>(t.size())); f << "\n";
        return static_cast<bool>(f.flush());
    }

    // 직전 버전으로 돌린다: persona.backup.txt 가 persona.txt 자리로 간다(백업은 하나뿐이라 한 번만 된다).
    std::string undo(const std::string& id, int& code) {
        if (userDir.empty()) return fail(code, 400, "캐릭터를 저장할 사용자 폴더가 없는 실행이야.");
        std::string why;
        const characters::Catalog catalog = characters::scan(builtinDir, userDir);
        const characters::Character* c = id.empty() ? nullptr : catalog.find(id);
        if (!c || !c->user) return fail(code, 400, c ? "보정 대화는 추가한 캐릭터만 할 수 있어(내장 캐릭터는 고치지 않아)." : "그 캐릭터가 목록에 없어.");
        if (s_.active && characters::sameId(s_.id, c->id)) return fail(code, 409, "보정 대화 중에는 되돌릴 수 없어. 먼저 '멈추고 반영'을 눌러.", s_.calls);
        const fs::path dir = userDir / fs::u8path(c->id), backup = dir / fs::u8path(kBackupFile);
        std::string data;
        std::error_code ec;
        if (!fs::exists(backup, ec)) return fail(code, 400, "되돌릴 백업(persona.backup.txt)이 없어.");
        if (!readFile(backup, data, kMaxPersonaFileBytes) || !parsePersona(data).ok()) return fail(code, 500, "백업 파일을 인격 파일로 읽지 못해 되돌리지 않았어.");
        if (!MoveFileExW(backup.c_str(), (dir / L"persona.txt").c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(code, 500, "되돌리지 못했어. 폴더의 쓰기 권한을 확인해.");
        code = 200;
        return "{\"ok\":true,\"note\":\"" + jsonEscape("직전 버전으로 되돌렸어. 지금 이 캐릭터와 대화 중이면 캐릭터를 다시 고르거나 앱을 다시 시작해야 반영돼.") + "\"}";
    }
};

}  // namespace calibration
