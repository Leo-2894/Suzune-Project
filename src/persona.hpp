#pragma once
// 인격 파일(personas/<이름>.txt) 읽기. 형식은 CPP_A 인격 파일과 같다: '== 구역이름 ==' 한 줄이 구역의 시작, UTF-8.
// 읽는 구역은 name, identity, voice, conduct 뿐이다. 그 밖의 구역은 무시한다. 인격 글은 코드에 두지 않는다.
#include <algorithm>
#include <fstream>
#include <string>

constexpr size_t kMaxPersonaFileBytes = 32 * 1024;

struct PersonaState {
    enum class Err { None, NotFound, Format, Missing } err = Err::None;
    std::string name;    // 표시용
    std::string system;  // 시스템 메시지(identity, voice, conduct 를 차례로 합친 것). 비어 있으면 시스템 메시지를 보내지 않는다.
    bool ok() const { return err == Err::None; }
};

inline std::string personaErrorText(PersonaState::Err e) {
    switch (e) {
        case PersonaState::Err::NotFound: return "인격 파일 없음: personas 폴더에 해당 인격 파일이 없어.";
        case PersonaState::Err::Format: return "인격 파일 형식 오류: 구역 표시(== 이름 ==)와 UTF-8 인지 확인해.";
        case PersonaState::Err::Missing: return "인격 구역 누락: name, identity, voice, conduct 가 모두 있어야 해.";
        default: return {};
    }
}

inline std::string trimBlankLines(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
    auto a = s.find_first_not_of(" \t\n"); if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\n") - a + 1);
}

// 인격 파일 본문을 해석한다. 첫 구역 앞에서는 '#' 설명 줄과 빈 줄만 쓸 수 있다.
inline PersonaState parsePersona(std::string text) {
    PersonaState st;
    if (text.size() > kMaxPersonaFileBytes) { st.err = PersonaState::Err::Format; return st; }
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);  // UTF-8 BOM
    std::string sec[4], cur; bool have[4] = {false, false, false, false};
    static const char* names[4] = {"name", "identity", "voice", "conduct"};
    int idx = -2;  // -2: 첫 구역 전, -1: 허용하지 않는 구역, 0..3: 읽는 구역
    size_t pos = 0; bool any = false;
    auto flush = [&] { if (idx >= 0) sec[idx] += cur; cur.clear(); };
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos); if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos); pos = end + 1;
        std::string t = line; while (!t.empty() && (t.back() == '\r' || t.back() == ' ' || t.back() == '\t')) t.pop_back();
        bool header = t.size() > 6 && t.compare(0, 3, "== ") == 0 && t.compare(t.size() - 3, 3, " ==") == 0;
        std::string nm;
        if (header) {
            nm = t.substr(3, t.size() - 6);
            for (char c : nm) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) header = false;
        }
        if (header) {
            flush(); any = true; idx = -1;
            for (int k = 0; k < 4; ++k) if (nm == names[k]) {
                if (have[k]) { st.err = PersonaState::Err::Format; return st; }  // 같은 구역이 둘
                have[k] = true; idx = k;
            }
            continue;
        }
        if (idx == -2) {
            if (!t.empty() && t[0] != '#') { st.err = PersonaState::Err::Format; return st; }  // 구역 전에는 설명만
            continue;
        }
        cur += line + "\n";
    }
    flush();
    if (!any) { st.err = PersonaState::Err::Format; return st; }
    for (int k = 0; k < 4; ++k) { sec[k] = trimBlankLines(sec[k]); if (!have[k] || sec[k].empty()) { st.err = PersonaState::Err::Missing; return st; } }
    st.name = sec[0];
    st.system = sec[1] + "\n\n" + sec[2] + "\n\n" + sec[3];
    return st;
}

// 인격 이름은 personas 폴더 밖을 가리킬 수 없다(경로 문자·점·제어 문자 거절).
inline bool validPersonaName(const std::string& n) {
    if (n.empty() || n.size() > 64) return false;
    for (unsigned char c : n) if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '.' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
    return true;
}

inline PersonaState loadPersona(const std::string& dir, const std::string& name) {
    PersonaState st;
    if (!validPersonaName(name)) { st.err = PersonaState::Err::Format; return st; }
    std::ifstream f(dir + "\\" + name + ".txt", std::ios::binary);
    if (!f) { st.err = PersonaState::Err::NotFound; return st; }
    std::string data(kMaxPersonaFileBytes + 1, '\0');
    f.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(f.gcount()));
    return parsePersona(data);
}
