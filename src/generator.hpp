#pragma once
// 기초 인격 자동 생성(Issue #79): 캐릭터 이름·작품명으로 사용자가 고른 공급자의 내장 웹 검색을 써서 characters/<이름>/persona.txt 와 sources.txt 를 만든다.
// 지시문은 캐릭터와 무관한 고정 파일(prompts/persona-generator.txt)이다. 요청에 넣는 값은 이름과 작품명뿐이다(기억·대화·인격 글 없음).
// 생성 결과가 인격 로더와 크기 검사를 통과하고 출처가 있어야 저장한다. 실패하면 파일을 남기지 않고 이유만 보인다. 다른 공급자로 바꾸지 않고 다시 보내지 않는다.
// 설명: docs/operations/characters.md
#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
#include "characters.hpp"

namespace generator {

namespace fs = std::filesystem;

constexpr size_t kMaxNameChars = 40, kMaxWorkChars = 80;
constexpr size_t kMaxInstructionBytes = 16 * 1024;
constexpr size_t kMaxSources = 30, kMaxUrlBytes = 500;
constexpr unsigned kTimeoutMs = 180000;  // 웹 검색과 긴 생성이 함께라 대화 요청(60초)보다 길게 둔다
constexpr const char* kSourcesFile = "sources.txt";

struct Outcome { bool ok = false; int status = 200; std::string id, error; size_t sources = 0; };

inline size_t chars(const std::string& s) { size_t n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
inline bool controlFree(const std::string& s) { for (unsigned char c : s) if (c < 0x20 || c == 0x7F) return false; return true; }

// 화면이 보내는 본문은 "이름\n작품명" 두 줄이다. 이름은 폴더 이름이 되므로 인격 이름 규칙(경로 문자·점 불가, 64바이트)을 따른다.
inline bool parseInput(const std::string& body, std::string& name, std::string& work, std::string& why) {
    const size_t nl = body.find('\n');
    name = trim(body.substr(0, nl)); work = nl == std::string::npos ? std::string() : trim(body.substr(nl + 1));
    if (name.empty() || work.empty()) { why = "캐릭터 이름과 작품명을 모두 넣어."; return false; }
    if (!validUtf8(name) || !validUtf8(work) || !controlFree(name) || !controlFree(work)) { why = "이름과 작품명은 한 줄 글자만 받아."; return false; }
    if (chars(name) > kMaxNameChars || chars(work) > kMaxWorkChars) { why = "이름은 40자, 작품명은 80자 이하로 넣어."; return false; }
    if (!validPersonaName(name)) { why = "이름에는 점과 경로 문자(\\ / : * ? \" < > |)를 쓸 수 없고 64바이트(한글 약 21자) 이하여야 해."; return false; }
    return true;
}

// 요청에 들어가는 사용자 글. 이름과 작품명 말고는 아무것도 넣지 않는다(GEN-03).
inline std::string userText(const std::string& name, const std::string& work) { return "캐릭터 이름: " + name + "\n작품: " + work; }

inline bool readInstructions(const fs::path& file, std::string& out) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    out.assign(kMaxInstructionBytes + 1, '\0');
    f.read(out.data(), static_cast<std::streamsize>(out.size()));
    out.resize(static_cast<size_t>(f.gcount()));
    return !out.empty() && out.size() <= kMaxInstructionBytes && validUtf8(out);
}

inline bool validUrl(const std::string& u) {
    if (u.size() > kMaxUrlBytes || !(u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0)) return false;
    const size_t host = u.find("://") + 3;
    if (host >= u.size() || u[host] == '/') return false;
    for (unsigned char c : u) if (c <= 0x20 || c == 0x7F || c == '"' || c == '<' || c == '>') return false;
    return true;
}

// 생성 응답을 인격 글과 출처로 나눈다. 출처는 '== sources ==' 구역의 URL 줄이다. 코드 울타리(```)로 감싼 응답도 받는다.
// 인격 글은 로더(parsePersona: 32KB, UTF-8, 필수 구역, examples 3,000자)를 통과하고 dub 구역이 있어야 한다.
inline bool splitOutput(const std::string& raw, std::string& persona, std::vector<std::string>& urls, std::string& why) {
    std::string text = trim(raw);
    if (text.rfind("```", 0) == 0) {
        const size_t first = text.find('\n'), last = text.rfind("```");
        if (first == std::string::npos || last <= first) { why = "형식 불일치: 응답이 인격 파일 형식이 아니야."; return false; }
        text = trim(text.substr(first + 1, last - first - 1));
    }
    const std::string mark = "== sources ==";
    const size_t at = text.find(mark);
    if (at == std::string::npos || (at > 0 && text[at - 1] != '\n') || text.find(mark, at + 1) != std::string::npos) { why = "형식 불일치: 출처(sources) 구역이 없어."; return false; }
    persona = trim(text.substr(0, at)) + "\n";
    const std::string tail = text.substr(at + mark.size());
    if (tail.find("\n== ") != std::string::npos) { why = "형식 불일치: 출처 구역은 마지막이어야 해."; return false; }
    urls.clear();
    for (size_t pos = 0; pos <= tail.size();) {
        size_t end = tail.find('\n', pos); if (end == std::string::npos) end = tail.size();
        std::string line = trim(tail.substr(pos, end - pos)); pos = end + 1;
        if (line.rfind("- ", 0) == 0) line = trim(line.substr(2));
        if (line.empty()) continue;
        if (!validUrl(line)) { why = "형식 불일치: 출처 줄은 http(s) 주소 하나씩이어야 해."; return false; }
        if (std::find(urls.begin(), urls.end(), line) == urls.end()) urls.push_back(line);
    }
    if (urls.empty()) { why = "출처 없음: 검색 자료의 주소가 하나도 없어 저장하지 않았어."; return false; }
    if (urls.size() > kMaxSources) { why = "형식 불일치: 출처가 30개를 넘어."; return false; }
    const PersonaState st = parsePersona(persona);
    if (!st.ok()) { why = "형식 불일치: " + personaErrorText(st.err); return false; }
    if (st.dub.empty()) { why = "형식 불일치: dub(일본어 말투) 구역이 없어."; return false; }
    return true;
}

// 같은 폴더의 임시 파일에 다 쓴 뒤 이름을 바꾼다.
inline bool writeFile(const fs::path& file, const std::string& data) {
    fs::path temp = file; temp += L".tmp";
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.close();
        if (!f) { DeleteFileW(temp.c_str()); return false; }
    }
    if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH)) { DeleteFileW(temp.c_str()); return false; }  // 덮어쓰지 않는다
    return true;
}

// 생성 한 번. provider 는 연결 화면에서 고른 공급자, research 는 웹 검색을 붙인 응답 요청 한 번이다(ChatGPT 만 있다).
struct Generator {
    fs::path instructions, builtinDir, userDir;
    std::function<std::string()> provider;
    std::function<ChatResult(const std::string& instructions, const std::string& userText)> research;

    Outcome create(const std::string& body) {
        Outcome o;
        if (busy_.exchange(true)) return fail(409, "이미 만드는 중이야. 끝날 때까지 기다려.");
        struct Done { std::atomic<bool>& b; ~Done() { b = false; } } done{busy_};
        std::string name, work, why;
        if (!parseInput(body, name, work, why)) return fail(400, why);
        if (userDir.empty()) return fail(400, "캐릭터를 저장할 사용자 폴더가 없는 실행이야.");
        const std::string p = provider ? provider() : std::string();
        if (p.empty()) return fail(400, "공급자 미선택: 연결 화면(⚙)에서 공급자를 먼저 골라.");
        if (p != "chatgpt" || !research) return fail(400, "이 공급자는 자동 생성 불가: 내장 웹 검색을 쓸 수 있는 공급자(ChatGPT)를 연결 화면에서 골라. 지금 공급자는 바꾸지 않았어.");
        const characters::Catalog catalog = characters::scan(builtinDir, userDir);
        if (const characters::Character* same = catalog.find(name)) return fail(409, "같은 이름의 캐릭터가 이미 있어(" + same->name + "). 덮어쓰지 않아. 다른 이름을 넣어.");
        const fs::path dir = userDir / fs::u8path(name);
        std::error_code ec;
        if (fs::exists(dir / L"persona.txt", ec) || fs::exists(dir / fs::u8path(kSourcesFile), ec)) return fail(409, "그 이름의 폴더에 이미 인격 파일이나 출처 파일이 있어. 덮어쓰지 않아.");
        std::string instr;
        if (!readInstructions(instructions, instr)) return fail(500, "생성 지시문 파일(prompts/persona-generator.txt)을 읽지 못했어.");

        ChatResult r = research(instr, userText(name, work));
        if (!r.ok) return fail(200, "만들지 못했어: " + r.text);
        std::string persona; std::vector<std::string> urls;
        const bool good = splitOutput(r.text, persona, urls, why);
        SecureZeroMemory(r.text.data(), r.text.size());
        if (!good) return fail(200, "만들지 못했어: " + why);

        const bool created = !fs::exists(dir, ec);
        fs::create_directories(dir, ec);
        std::string list = "# 자동 생성(Issue #79)에 참고한 출처. 작품: " + work + "\n";
        for (const auto& u : urls) list += u + "\n";
        const std::string head = "# 자동 생성한 기초 인격(Issue #79). 작품: " + work + ". 출처는 같은 폴더의 sources.txt.\n";
        const fs::path sourcesPath = dir / fs::u8path(kSourcesFile), personaPath = dir / L"persona.txt";
        if (!writeFile(sourcesPath, list)) { cleanup(dir, created); return fail(500, "출처 파일을 저장하지 못했어. 사용자 폴더의 쓰기 권한과 디스크 공간을 확인해."); }
        if (!writeFile(personaPath, head + persona)) { fs::remove(sourcesPath, ec); cleanup(dir, created); return fail(500, "인격 파일을 저장하지 못했어. 사용자 폴더의 쓰기 권한과 디스크 공간을 확인해."); }
        const characters::Catalog after = characters::scan(builtinDir, userDir);
        const characters::Character* made = after.find(name);
        if (!made || !made->usable()) {  // 저장한 파일을 로더가 다시 읽지 못하면 남기지 않는다
            fs::remove(personaPath, ec); fs::remove(sourcesPath, ec); cleanup(dir, created);
            return fail(500, "저장한 인격 파일을 다시 읽지 못해 지웠어.");
        }
        o.ok = true; o.id = made->id; o.sources = urls.size();
        return o;
    }

private:
    static Outcome fail(int status, const std::string& error) { Outcome o; o.status = status; o.error = error; return o; }
    static void cleanup(const fs::path& dir, bool created) { std::error_code ec; if (created) fs::remove(dir, ec); }  // 비어 있을 때만 지워진다
    std::atomic<bool> busy_{false};
};

}  // namespace generator
