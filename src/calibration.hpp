#pragma once
// 보정 대화(Issue #81): 추가한 캐릭터에게 앱이 정한 분야의 상황 10개를 건네고, 사용자가 답마다 같다/애매/아니다로 채점하면 인격 파일을 한 번 다시 쓴다.
// 한 회차의 공급자 호출: 상황 만들기 1 + 답 10(문항마다 1) + 다시 쓰기 1 = 약 12회. 호출할 때마다 세어 화면에 보인다.
// 대화 예시(examples)는 앱이 채점 결과로 직접 만든다: ① "아니다"에 사용자가 적은 문장 → ② "같다" 답 → 기존 예시. "애매"와 문장 없는 "아니다"는 예시가 되지 않는다.
// 다시 쓴 파일은 인격 로더·크기 검사(examples 3,000자, 시스템 글 16,000바이트)를 통과할 때만 저장하고, 저장 전 파일은 persona.backup.txt 로 남겨 되돌릴 수 있다.
// Issue #87: ① 회차를 반영한 뒤 그 회차에서 "아니다"였던 상황만 새 인격으로 다시 답하게 하고 사용자가 된다/아직을 고른다(다시 묻기, 문항마다 호출 1회). "아직"은 다음 회차의
// 같은 번호 문항으로 이어진다(calibration-priority.txt). ② "애매"도 이유 한 줄(300자 이하)을 적을 수 있고 반영 요청에 "무엇이 애매한가"로 들어간다. ③ 문항 3은 직접 감사, 문항 8은 직접 칭찬으로 앱이 고정한다.
// ④ 대화 예시는 대화 요청에서 사용자/캐릭터 턴으로 간다(chat.hpp exampleItems). 이 파일은 예시 글을 만들 뿐이고, 3,000자·시스템 글 16,000바이트 상한을 지킨다.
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
constexpr const char* kSizeGuide = " 인격 파일(persona.txt)과 되돌리기용 백업(persona.backup.txt)은 그대로야. 다음 방법: ① 캐릭터 폴더의 persona.txt 를 직접 열어 겹치는 규칙을 줄이거나 ② 다음 회차에서 같다 답과 문장을 적은 아니다를 적게 반영해 대화 예시를 줄여 봐.";
constexpr size_t kSizeMargin = 400;  // 줄여 쓰기 목표(본문 합계)에 두는 여유 바이트(Issue #89). 모델이 바이트를 정확히 세지 못한다
constexpr const char* kBackupFile = "persona.backup.txt";
constexpr const char* kLogFile = "calibration-log.txt";
constexpr const char* kPriorityFile = "calibration-priority.txt";  // "아직"으로 남은 문항: 줄마다 "번호<TAB>상황". 다음 회차가 시작하면 읽고 지운다
// 칭찬·걱정 반응 분야의 고정 종류(문항 번호 0부터 2·7 = 문항 3·8). 상황 문장은 모델이 만들되 종류는 앱이 정한다.
constexpr const char* kSlotKind[kQuestions] = {nullptr, nullptr, "직접 감사: 사용자가 캐릭터에게 직접 고맙다고 말한다", nullptr, nullptr, nullptr, nullptr, "직접 칭찬: 사용자가 캐릭터를 직접 칭찬한다", nullptr, nullptr};
constexpr bool fixedSlot(size_t i) { return i < kQuestions && kSlotKind[i] != nullptr; }

enum class Grade { None, Same, Unsure, No };
struct Item { int field = 0; std::string situation, answer, line, note; Grade grade = Grade::None; };  // line: "아니다"의 이 캐릭터라면 한 줄, note: "애매"의 무엇이 애매한가 한 줄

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
    for (size_t i = 0; i < kQuestions; ++i) s += std::to_string(i + 1) + ". " + kFields[kPlan[i]] + (kSlotKind[i] ? std::string(" — ") + kSlotKind[i] : std::string()) + "\n";
    return s + "\n[인격 글]\n" + personaFile;
}

// identity·voice·conduct·narration 본문의 바이트 합(시스템 글에 들어가는 글). 구역 머리 줄과 dub 는 세지 않는다.
inline size_t bodySum(const std::string& text) {
    size_t n = 0;
    for (const auto& s : generator::sectionsOf(text)) if (s.name == "identity" || s.name == "voice" || s.name == "conduct" || s.name == "narration") n += generator::trim(s.body).size();
    return n;
}
// 대화 요청 하나에 실리는 시스템 글(인격·지문·공통 경계)과 예시 턴의 바이트 합. 기억·보강 지시는 세지 않는다(compose 의 상한 검사와 같다).
inline size_t systemBytes(const PersonaState& p) { return assembleSystem(p, "").size() + exampleBytes(p); }

// 다시 쓰기 요청의 사용자 글. "애매"는 이유 한 줄이 있을 때만 "무엇이 애매한가"로 넣는다.
inline std::string rewriteText(const std::string& personaFile, const std::vector<Item>& items, size_t bodyLimit = 0) {
    std::string s = "[지금 인격 파일]\n" + personaFile + "\n\n[채점 결과]\n";
    for (const auto& it : items) {
        if (it.grade != Grade::Same && it.grade != Grade::No && !(it.grade == Grade::Unsure && !it.note.empty())) continue;
        s += "- 분야: " + std::string(kFields[it.field]) + "\n  상황: " + it.situation + "\n  캐릭터의 답: " + it.answer + "\n  채점: " + gradeText(it.grade) + "\n";
        if (it.grade == Grade::No && !it.line.empty()) s += "  사용자가 적은 이 캐릭터다운 답: " + it.line + "\n";
        if (it.grade == Grade::Unsure) s += "  무엇이 애매한가: " + it.note + "\n";
    }
    if (bodyLimit) s += "\n[크기 안내]\nidentity·voice·conduct(·narration) 본문 합계를 " + std::to_string(bodyLimit) + "바이트 이하로 쓴다. 지금 파일의 합계는 " + std::to_string(bodySum(personaFile)) + "바이트다.\n";
    return s;
}
// 줄여 쓰기 요청의 사용자 글: 상한을 넘은 글과 목표 크기.
inline std::string shrinkText(const std::string& body, size_t bodyLimit) {
    return "[지금 인격 파일]\n" + body + "\n\n[크기]\nidentity·voice·conduct(·narration) 본문 합계가 지금 " + std::to_string(bodySum(body)) + "바이트다. " + std::to_string(bodyLimit) + "바이트 이하로 줄여 쓴다.\n";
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

// 대화 예시: 고정 문항(3·8: 직접 감사·칭찬)의 ① "아니다"+사용자 문장 ② "같다" 답을 맨 앞에, 그다음 나머지 문항의 ① ② 순서로, 기존 예시(빈 줄로 나뉜 덩어리)가 맨 뒤다. 3,000자 안에 들어가는 것만 넣는다.
// items 는 문항 순서(번호 0부터)로 채점한 앞부분이다.
// 예시 한 덩어리는 빈 줄에서 갈리므로(읽을 때 "\n\n"로 나눈다) 답·문장의 빈 줄은 줄바꿈 하나로 접는다.
inline std::string foldBlankLines(const std::string& s) {
    std::string out;
    for (size_t pos = 0; pos <= s.size();) {
        size_t end = s.find('\n', pos); if (end == std::string::npos) end = s.size();
        const std::string ln = generator::trim(s.substr(pos, end - pos)); pos = end + 1;
        if (!ln.empty()) out += (out.empty() ? "" : "\n") + ln;
    }
    return out;
}
inline std::string buildExamples(const std::string& name, const std::vector<Item>& items, const std::string& oldExamples) {
    std::vector<std::string> blocks;
    for (int pass = 0; pass < 2; ++pass) {  // 0: 고정 문항, 1: 나머지
        for (size_t i = 0; i < items.size(); ++i) if ((pass == 0) == fixedSlot(i) && items[i].grade == Grade::No && !items[i].line.empty()) blocks.push_back("사용자: " + items[i].situation + "\n" + name + ": " + foldBlankLines(items[i].line));
        for (size_t i = 0; i < items.size(); ++i) if ((pass == 0) == fixedSlot(i) && items[i].grade == Grade::Same) blocks.push_back("사용자: " + items[i].situation + "\n" + name + ": " + foldBlankLines(items[i].answer));
    }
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

// 다시 쓴 본문(identity·voice·conduct·narration 합계)에 줄 바이트 수: 시스템 글 16,000바이트에서 공통 경계·지문 지시·예시 턴을 뺀 나머지에서 여유를 둔다. 읽지 못하면 0(안내하지 않는다).
inline size_t bodyBudget(const std::string& oldFile, const std::vector<Item>& items) {
    const PersonaState before = parsePersona(oldFile);
    if (!before.ok()) return 0;
    const std::string name = before.name.substr(0, before.name.find('\n')), ex = buildExamples(name, items, before.examples);
    const bool narr = !before.narration.empty();
    std::string stub = "== name ==\n" + before.name + "\n== identity ==\nx\n== voice ==\nx\n== conduct ==\nx\n";
    if (narr) stub += "== narration ==\nx\n";
    if (!ex.empty()) stub += "== examples ==\n" + ex + "\n";
    const PersonaState s = parsePersona(stub);
    const size_t fixed = s.ok() ? systemBytes(s) : kMaxSystemBytes;  // 본문 칸을 한 글자씩 둔 시스템 글
    const size_t free_ = kMaxSystemBytes + (narr ? 4 : 3) - kSizeMargin;  // 한 글자씩(구역마다 1바이트)은 다시 돌려받는다
    return fixed < free_ ? free_ - fixed : 0;
}

// 모델이 다시 쓴 글로 새 인격 파일을 만든다. 검사를 통과하지 못하면 false 와 이유.
inline bool compose(const std::string& oldFile, const std::string& rewritten, const std::vector<Item>& items, std::string& out, std::string& why, size_t* over = nullptr) {
    if (over) *over = 0;
    const PersonaState before = parsePersona(oldFile);
    if (!before.ok()) { why = "지금 인격 파일을 읽지 못해: " + personaErrorText(before.err); return false; }
    std::string body = unfence(rewritten);
    if (body.empty()) { why = "형식 불일치: 다시 쓴 글이 비어 있어."; return false; }
    body = withoutSection(withoutSection(withoutSection(body, "examples"), "sources"), "nature");
    const std::string name = before.name.substr(0, before.name.find('\n'));
    const std::string examples = buildExamples(name, items, before.examples);
    out = headerLines(oldFile) + "# 보정 대화(Issue #81)로 다시 썼다. 직전 버전은 같은 폴더의 persona.backup.txt.\n" + generator::trim(body) + "\n";
    if (!examples.empty()) out += "\n== examples ==\n" + examples + "\n";
    for (const auto& s : generator::sectionsOf(oldFile))  // 원작이 사람인지의 표시는 모델이 다시 쓰지 않고 지금 파일의 것을 그대로 둔다(Issue #93)
        if (s.name == "nature" && !generator::trim(s.body).empty()) out += "\n== nature ==\n" + generator::trim(s.body) + "\n";
    const PersonaState after = parsePersona(out);
    if (!after.ok()) { why = "형식 불일치: " + personaErrorText(after.err); return false; }
    if (after.name != before.name) { why = "형식 불일치: 이름(name 구역)이 바뀌었어."; return false; }
    if (!before.dub.empty() && after.dub.empty()) { why = "형식 불일치: dub(일본어 말투) 구역이 없어졌어."; return false; }
    if (systemBytes(after) > kMaxSystemBytes) {  // 예시 턴도 같은 요청에 실리므로 합쳐서 본다
        if (over) *over = systemBytes(after) - kMaxSystemBytes;
        why = "시스템 글이 16,000바이트를 " + std::to_string(systemBytes(after) - kMaxSystemBytes) + "바이트 넘어."; return false;
    }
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

// 파일을 바꾼 뒤의 반영 안내. 지금 캐릭터의 다시 읽기에 실패하면 반영됐다고 하지 않는다.
inline const char* reflectNote(bool restart) { return restart ? "지금 대화에는 아직 반영되지 않았어. 앱을 다시 시작해야 반영돼." : "이 캐릭터와의 대화에는 다음 답부터 반영돼."; }

struct Calibrator {
    fs::path situationsPrompt, rewritePrompt, shrinkPrompt, builtinDir, userDir;
    std::function<bool(const std::string& id)> personaChanged;  // persona.txt 를 새로 썼거나 되돌린 뒤. 앱은 지금 대화 중인 캐릭터면 인격을 다시 읽고, 읽지 못하면 false(Issue #91)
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
        if (path == "/api/calibration/reask") return reask(code);
        if (path == "/api/calibration/regrade") return regrade(body, code);
        if (path == "/api/calibration/reask-stop") return reaskStop(code);
        return fail(code, 404, "없는 경로야.");
    }

private:
    // reasking: 인격을 다시 쓴 뒤의 다시 묻기 단계. again 은 다시 물을 문항 번호들(아니다였던 것), reaskDone 은 그중 판정을 끝낸 수, kept 는 문항별 결과(1 된다, 2 아직, 0 아직 안 함).
    struct Session {
        bool active = false, reasking = false; std::string id, name; fs::path dir; PersonaState persona; std::vector<Item> items; size_t graded = 0; unsigned calls = 0;
        std::vector<size_t> again; std::vector<std::string> fresh; std::vector<int> verdict; size_t reaskDone = 0;  // fresh: 새 인격의 답
    };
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
        for (const auto& pr : readPriority(dir)) lines[pr.first] = pr.second;  // 지난 회차에서 "아직"이었던 상황이 같은 번호 문항으로 다시 나온다
        std::error_code rm; fs::remove(dir / fs::u8path(kPriorityFile), rm);
        for (size_t i = 0; i < kQuestions; ++i) { Item it; it.field = kPlan[i]; it.situation = lines[i]; s_.items.push_back(it); }
        code = 200;
        return startJson(false);
    }
    std::string startJson(bool resumed) const {
        return "{\"ok\":true,\"name\":\"" + jsonEscape(s_.name) + "\",\"total\":" + std::to_string(kQuestions) + ",\"graded\":" + std::to_string(s_.graded) +
               ",\"resumed\":" + (resumed ? "true" : "false") + ",\"reasking\":" + (s_.reasking ? "true" : "false") + ",\"reaskTotal\":" + std::to_string(s_.again.size()) +
               ",\"reaskDone\":" + std::to_string(s_.reaskDone) + calls(s_.calls) + "}";
    }

    std::string itemJson() const {
        const Item& it = s_.items[s_.graded];
        return "{\"ok\":true,\"index\":" + std::to_string(s_.graded + 1) + ",\"total\":" + std::to_string(kQuestions) + ",\"field\":\"" + kFields[it.field] +
               "\",\"situation\":\"" + jsonEscape(it.situation) + "\",\"answer\":\"" + jsonEscape(it.answer) + "\"" + calls(s_.calls) + "}";
    }

    // 다음 문항의 답을 받는다(호출 1). 이미 받은 답이 채점 전이면 다시 부르지 않고 그 답을 준다.
    std::string next(int& code) {
        if (!s_.active) return fail(code, 400, "진행 중인 보정 대화가 없어.");
        if (s_.reasking) return fail(code, 400, "지금은 다시 묻기 단계야. 새 답에 된다·아직을 골라.", s_.calls);
        if (s_.graded >= kQuestions) return fail(code, 400, "10문항을 다 채점했어. '멈추고 반영'을 눌러.", s_.calls);
        Item& it = s_.items[s_.graded];
        if (it.answer.empty()) {
            ++s_.calls;
            ChatResult r = answer(s_.persona, it.situation);
            s_.calls += r.meta.extraCalls;  // 답 점검의 다시 받기(Issue #93)
            if (r.ok && r.scened) splitScene(r);  // 지문은 빼고 대사만 채점한다
            if (!r.ok) return fail(code, 200, "답을 받지 못했어: " + r.text + " '다시 받기'를 누르면 한 번 더 호출해.", s_.calls);
            if (generator::trim(r.text).empty()) return fail(code, 200, "빈 답이 왔어. '다시 받기'를 누르면 한 번 더 호출해.", s_.calls);
            it.answer = generator::trim(r.text);
        }
        code = 200;
        return itemJson();
    }

    // 본문: 첫 줄이 same|unsure|no, "no" 다음 줄은 선택으로 "이 캐릭터라면" 한 줄, "unsure" 다음 줄은 선택으로 "무엇이 애매한가" 한 줄.
    std::string grade(const std::string& body, int& code) {
        if (!s_.active) return fail(code, 400, "진행 중인 보정 대화가 없어.");
        if (s_.reasking) return fail(code, 400, "지금은 다시 묻기 단계야. 새 답에 된다·아직을 골라.", s_.calls);
        if (s_.graded >= kQuestions || s_.items[s_.graded].answer.empty()) return fail(code, 400, "채점할 답이 없어.", s_.calls);
        const size_t nl = body.find('\n');
        const std::string g = body.substr(0, nl);
        const std::string line = nl == std::string::npos ? std::string() : generator::trim(body.substr(nl + 1));
        Item& it = s_.items[s_.graded];
        if (g == "same") it.grade = Grade::Same;
        else if (g == "unsure") it.grade = Grade::Unsure;
        else if (g == "no") it.grade = Grade::No;
        else return fail(code, 400, "채점은 같다·애매·아니다 중 하나야.", s_.calls);
        if ((it.grade == Grade::No || it.grade == Grade::Unsure) && !line.empty()) {
            if (!validUtf8(line) || !generator::controlFree(line) || generator::chars(line) > kMaxLineChars || !sectionSafe(line)) {
                const bool isNo = it.grade == Grade::No; it.grade = Grade::None;
                return fail(code, 400, isNo ? "'이 캐릭터라면' 문장은 300자 이하의 한 줄이어야 해." : "'무엇이 애매한가' 문장은 300자 이하의 한 줄이어야 해.", s_.calls);
            }
            (it.grade == Grade::No ? it.line : it.note) = line;
        }
        ++s_.graded;
        code = 200;
        return "{\"ok\":true,\"graded\":" + std::to_string(s_.graded) + ",\"total\":" + std::to_string(kQuestions) + ",\"done\":" + (s_.graded == kQuestions ? "true" : "false") + calls(s_.calls) + "}";
    }

    // 회차를 끝낸다(10문항을 마쳤거나 중간에 멈춤). 채점한 문항만 반영 대상이다. 인격을 새로 썼고 "아니다"가 있으면 회차는 다시 묻기 단계로 이어진다(reask 가 다시 물을 수).
    std::string finish(int& code) {
        if (!s_.active) return fail(code, 400, "진행 중인 보정 대화가 없어.");
        if (s_.reasking) return fail(code, 400, "지금은 다시 묻기 단계야. 새 답에 된다·아직을 고르거나 '다시 묻기 그만'을 눌러.", s_.calls);
        Session s = std::move(s_); s_ = Session();
        std::vector<Item> graded(s.items.begin(), s.items.begin() + static_cast<std::ptrdiff_t>(s.graded));
        bool changed = false, shrunk = false, restart = false;
        size_t fileBytes = 0, sysBytes = 0;
        std::string note, written;
        const bool useful = std::any_of(graded.begin(), graded.end(), [](const Item& i) { return i.grade == Grade::Same || (i.grade == Grade::No && !i.line.empty()) || (i.grade == Grade::Unsure && !i.note.empty()); });
        if (graded.empty()) note = "채점한 답이 없어 인격 파일은 그대로야.";
        else if (!useful) note = "반영할 답('같다', 문장을 적은 '아니다', 이유를 적은 '애매')이 없어 인격 파일은 그대로야. 채점 기록만 남겼어.";
        else {
            std::string instr, file, out, why;
            if (!generator::readInstructions(rewritePrompt, instr)) note = "다시 쓰기 지시문 파일(prompts/calibration-rewrite.txt)을 읽지 못해 바꾸지 않았어.";
            else if (!readFile(s.dir / L"persona.txt", file, kMaxPersonaFileBytes)) note = "인격 파일을 읽지 못해 바꾸지 않았어.";
            else {
                ++s.calls;
                const size_t limit = bodyBudget(file, graded);
                const ChatResult r = complete(instr, rewriteText(withoutSection(file, "examples"), graded, limit));  // 호출 1
                size_t over = 0;
                bool good = false;
                if (!r.ok) note = "다시 쓰지 못했어: " + r.text;
                else {
                    good = compose(file, r.text, graded, out, why, &over);
                    if (!good && over > 0) {  // 시스템 글 상한 초과: 줄여 쓰기를 한 번만 더 요청한다(호출 1)
                        std::string shrinkInstr;
                        if (!generator::readInstructions(shrinkPrompt, shrinkInstr)) note = "줄여 쓰기 지시문 파일(prompts/calibration-shrink.txt)을 읽지 못해 저장하지 않았어." + std::string(kSizeGuide);
                        else {
                            ++s.calls; shrunk = true;
                            const std::string cand = withoutSection(withoutSection(unfence(r.text), "examples"), "sources");
                            const ChatResult r2 = complete(shrinkInstr, shrinkText(cand, limit));
                            if (!r2.ok) note = "줄여 쓰지 못했어: " + r2.text + kSizeGuide;
                            else {
                                over = 0; good = compose(file, r2.text, graded, out, why, &over);
                                if (!good) note = (over > 0 ? "줄여 쓴 뒤에도 시스템 글이 상한(16,000바이트)을 " + std::to_string(over) + "바이트 넘어 저장하지 않았어." + std::string(kSizeGuide) : "줄여 쓴 글이 검사를 통과하지 못해 저장하지 않았어: " + why);
                            }
                        }
                    } else if (!good) note = "검사를 통과하지 못해 저장하지 않았어: " + why;
                }
                if (good) {
                    if (!replaceWithBackup(s.dir, out)) note = "인격 파일을 저장하지 못했어. 폴더의 쓰기 권한과 디스크 공간을 확인해.";
                    else {
                        changed = true; written = out; fileBytes = out.size(); sysBytes = systemBytes(parsePersona(out)); restart = personaChanged && !personaChanged(s.id);
                        note = std::string("인격 파일을 다시 썼어") + (shrunk ? "(크기가 넘어 줄여 쓰기를 한 번 더 했어)" : "") + ". 직전 버전은 persona.backup.txt 에 있고 '되돌리기'로 돌릴 수 있어. " + reflectNote(restart);
                    }
                }
            }
        }
        if (!graded.empty() && !appendLog(s, graded, note)) note += " (채점 기록 파일을 저장하지 못했어.)";
        std::vector<size_t> again;  // 다시 묻기: 인격을 새로 썼을 때만, "아니다"였던 상황
        if (changed) for (size_t i = 0; i < graded.size(); ++i) if (graded[i].grade == Grade::No) again.push_back(i);
        if (!again.empty()) {
            s.persona = parsePersona(written); s.reasking = true; s.again = again; s.fresh.assign(again.size(), std::string()); s.verdict.assign(again.size(), 0); s.reaskDone = 0;
            note += " 이어서 '아니다'였던 상황 " + std::to_string(again.size()) + "개를 새 인격으로 다시 물어볼게.";
        }
        const unsigned total = s.calls;
        if (!again.empty()) s_ = std::move(s);
        code = 200;
        return std::string("{\"ok\":true,\"changed\":") + (changed ? "true" : "false") + ",\"graded\":" + std::to_string(graded.size()) + ",\"reask\":" + std::to_string(again.size()) + ",\"fileBytes\":" + std::to_string(fileBytes) + ",\"systemBytes\":" + std::to_string(sysBytes) + ",\"limit\":" + std::to_string(kMaxSystemBytes) +
               ",\"shrunk\":" + (shrunk ? "true" : "false") + ",\"restart\":" + (restart ? "true" : "false") + ",\"note\":\"" + jsonEscape(note) + "\"" + calls(total) + "}";
    }

    // 다음 다시 묻기 상황의 새 답을 받는다(호출 1). 이미 받은 답이 판정 전이면 다시 부르지 않고 그 답을 준다.
    std::string reask(int& code) {
        if (!s_.active || !s_.reasking) return fail(code, 400, "다시 묻는 중이 아니야.");
        if (s_.reaskDone >= s_.again.size()) return fail(code, 400, "다시 묻기를 모두 끝냈어.", s_.calls);
        const size_t k = s_.reaskDone;
        const Item& it = s_.items[s_.again[k]];
        if (s_.fresh[k].empty()) {
            ++s_.calls;
            ChatResult r = answer(s_.persona, it.situation);
            s_.calls += r.meta.extraCalls;  // 답 점검의 다시 받기(Issue #93)
            if (r.ok && r.scened) splitScene(r);
            if (!r.ok) return fail(code, 200, "답을 받지 못했어: " + r.text + " '다시 받기'를 누르면 한 번 더 호출해.", s_.calls);
            if (generator::trim(r.text).empty()) return fail(code, 200, "빈 답이 왔어. '다시 받기'를 누르면 한 번 더 호출해.", s_.calls);
            s_.fresh[k] = generator::trim(r.text);
        }
        code = 200;
        return "{\"ok\":true,\"index\":" + std::to_string(k + 1) + ",\"total\":" + std::to_string(s_.again.size()) + ",\"field\":\"" + kFields[it.field] + "\",\"situation\":\"" + jsonEscape(it.situation) +
               "\",\"answer\":\"" + jsonEscape(s_.fresh[k]) + "\"" + calls(s_.calls) + "}";
    }

    // 본문: ok(된다) | still(아직). 다 판정하면 다시 묻기를 끝낸다.
    std::string regrade(const std::string& body, int& code) {
        if (!s_.active || !s_.reasking) return fail(code, 400, "다시 묻는 중이 아니야.");
        if (s_.reaskDone >= s_.again.size() || s_.fresh[s_.reaskDone].empty()) return fail(code, 400, "판정할 새 답이 없어.", s_.calls);
        if (body != "ok" && body != "still") return fail(code, 400, "된다·아직 중 하나야.", s_.calls);
        s_.verdict[s_.reaskDone++] = body == "ok" ? 1 : 2;
        if (s_.reaskDone < s_.again.size()) { code = 200; return "{\"ok\":true,\"done\":false,\"decided\":" + std::to_string(s_.reaskDone) + ",\"total\":" + std::to_string(s_.again.size()) + calls(s_.calls) + "}"; }
        return finishReask(code);
    }
    std::string reaskStop(int& code) {
        if (!s_.active || !s_.reasking) return fail(code, 400, "다시 묻는 중이 아니야.");
        return finishReask(code);
    }
    std::string finishReask(int& code) {
        Session s = std::move(s_); s_ = Session();
        int fixed = 0, still = 0, skipped = 0;
        std::vector<std::pair<size_t, std::string>> carry = readPriority(s.dir);
        std::string t = "## " + now() + " · 다시 묻기 · ";
        std::string rows;
        for (size_t k = 0; k < s.again.size(); ++k) {
            const Item& it = s.items[s.again[k]];
            const int v = s.verdict[k];
            (v == 1 ? fixed : v == 2 ? still : skipped) += 1;
            rows += std::to_string(s.again[k] + 1) + ". [" + kFields[it.field] + "] " + (v == 1 ? "된다" : v == 2 ? "아직" : "묻지 않음") + "\n- 상황: " + it.situation + "\n" + (s.fresh[k].empty() ? std::string() : "- 새 답: " + s.fresh[k] + "\n");
            if (v == 2) { carry.erase(std::remove_if(carry.begin(), carry.end(), [&](const std::pair<size_t, std::string>& c) { return c.first == s.again[k]; }), carry.end()); carry.emplace_back(s.again[k], it.situation); }
        }
        t += "된다 " + std::to_string(fixed) + " · 아직 " + std::to_string(still) + " · 호출 누계 " + std::to_string(s.calls) + "회\n" + rows + "\n";
        bool saved = true;
        { std::ofstream f(s.dir / fs::u8path(kLogFile), std::ios::binary | std::ios::app); f.write(t.data(), static_cast<std::streamsize>(t.size())); saved = static_cast<bool>(f.flush()); }
        if (!carry.empty() && !writePriority(s.dir, carry)) saved = false;
        code = 200;
        std::string note = "다시 묻기를 끝냈어. 된다 " + std::to_string(fixed) + "개, 아직 " + std::to_string(still) + "개." + (still ? " '아직'은 다음 회차의 같은 번호 문항으로 다시 나와." : "") + (saved ? "" : " (기록 파일을 저장하지 못했어.)");
        return "{\"ok\":true,\"done\":true,\"fixed\":" + std::to_string(fixed) + ",\"still\":" + std::to_string(still) + ",\"skipped\":" + std::to_string(skipped) + ",\"note\":\"" + jsonEscape(note) + "\"" + calls(s.calls) + "}";
    }

    // 다음 회차 우선 문항: 줄마다 "번호<TAB>상황". 읽을 때 번호(1~10)와 상황 형식을 다시 검사한다.
    static std::vector<std::pair<size_t, std::string>> readPriority(const fs::path& dir) {
        std::vector<std::pair<size_t, std::string>> out;
        std::string data;
        if (!readFile(dir / fs::u8path(kPriorityFile), data, 4000) || !validUtf8(data)) return out;
        for (size_t pos = 0; pos < data.size();) {
            size_t end = data.find('\n', pos); if (end == std::string::npos) end = data.size();
            const std::string line = data.substr(pos, end - pos); pos = end + 1;
            const size_t tab = line.find('\t');
            if (tab == std::string::npos || tab == 0 || tab > 2 || line.find_first_not_of("0123456789") < tab) continue;
            const size_t slot = static_cast<size_t>(std::stoul(line.substr(0, tab)));
            const std::string s = generator::trim(line.substr(tab + 1));
            if (slot < 1 || slot > kQuestions || s.empty() || !generator::controlFree(s) || generator::chars(s) > kMaxSituationChars) continue;
            out.emplace_back(slot - 1, s);
        }
        return out;
    }
    static bool writePriority(const fs::path& dir, const std::vector<std::pair<size_t, std::string>>& list) {
        std::string t;
        for (const auto& p : list) { std::string s = p.second; for (char& c : s) if (c == '\t') c = ' '; t += std::to_string(p.first + 1) + "\t" + s + "\n"; }
        std::ofstream f(dir / fs::u8path(kPriorityFile), std::ios::binary | std::ios::trunc);
        f.write(t.data(), static_cast<std::streamsize>(t.size()));
        return static_cast<bool>(f.flush());
    }

    bool appendLog(const Session& s, const std::vector<Item>& graded, const std::string& note) const {
        std::string t = "## " + now() + " · 채점 " + std::to_string(graded.size()) + "/" + std::to_string(kQuestions) + " · 호출 " + std::to_string(s.calls) + "회\n" + note + "\n\n";
        for (size_t i = 0; i < graded.size(); ++i) {
            const Item& it = graded[i];
            t += std::to_string(i + 1) + ". [" + kFields[it.field] + "] " + gradeText(it.grade) + "\n- 상황: " + it.situation + "\n- 답: " + it.answer + "\n";
            if (!it.line.empty()) t += "- 이 캐릭터라면: " + it.line + "\n";
            if (!it.note.empty()) t += "- 애매한 점: " + it.note + "\n";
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
        if (s_.active && characters::sameId(s_.id, c->id)) return fail(code, 409, s_.reasking ? "다시 묻는 중에는 되돌릴 수 없어. 먼저 '다시 묻기 그만'을 눌러." : "보정 대화 중에는 되돌릴 수 없어. 먼저 '멈추고 반영'을 눌러.", s_.calls);
        const fs::path dir = userDir / fs::u8path(c->id), backup = dir / fs::u8path(kBackupFile);
        std::string data;
        std::error_code ec;
        if (!fs::exists(backup, ec)) return fail(code, 400, "되돌릴 백업(persona.backup.txt)이 없어.");
        if (!readFile(backup, data, kMaxPersonaFileBytes) || !parsePersona(data).ok()) return fail(code, 500, "백업 파일을 인격 파일로 읽지 못해 되돌리지 않았어.");
        if (!MoveFileExW(backup.c_str(), (dir / L"persona.txt").c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(code, 500, "되돌리지 못했어. 폴더의 쓰기 권한을 확인해.");
        const bool restart = personaChanged && !personaChanged(c->id);
        code = 200;
        return "{\"ok\":true,\"note\":\"" + jsonEscape(std::string("직전 버전으로 되돌렸어. ") + reflectNote(restart)) + "\"}";
    }
};

}  // namespace calibration
