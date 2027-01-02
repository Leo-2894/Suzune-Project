#pragma once
// 2D 아바타 그림(PNG) 읽기와 검사. 그림은 사용자가 avatars/<이름>/portrait.png(추가한 캐릭터는 그 캐릭터 폴더)에 직접 넣는다(저장소에는 올리지 않는다).
// 서버는 시작할 때 한 번 읽고, 요청에서는 파일 이름이나 경로를 받지 않는다.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>
#include "persona.hpp"  // validPersonaName: 이름은 폴더 밖을 가리킬 수 없다

constexpr size_t kMaxAvatarBytes = 8u * 1024 * 1024;  // 파일 크기 상한 8MB
constexpr uint32_t kMaxAvatarDim = 4096;              // 가로·세로 상한(px)
constexpr size_t kMaxPartBytes = 32u * 1024 * 1024;   // 더 넣은 그림을 모두 합친 상한 32MB
// 더 넣는 그림(선택, Issue #161). portrait.png 와 같은 폴더의 <이름>.png 이고 요청 경로도 이 이름뿐이다
constexpr const char* kAvatarParts[] = {"mouth", "eyes", "face-shy", "face-annoyed", "face-surprised", "face-concerned", "face-pleased", "face-tired"};

// 머리 자리(그림 크기에 대한 비율): 감정 기호의 기준. 중심 x·y, 반지름 rx·ry, 뺨 높이 cheek(ry 의 배수). 기본값은 이전 구현(CPP_A portrait.json)에서 잰 값이다.
struct HeadBox { double x = .458, y = .084, rx = .172, ry = .087, cheek = .54; };
struct PartBox { double x = 0, y = 0, rx = 0, ry = 0; };  // 더 넣은 그림에서 잘라 겹칠 타원(그림 크기에 대한 비율)
struct AvatarPart { std::string key, png; PartBox box; };

struct AvatarInfo {
    enum class State { Ok, NoAlpha, None, BadName, BadFormat, TooLarge, DimTooLarge } state = State::None;
    std::string name, label, credit, relPath;  // relPath: 화면에 보일 상대 경로(avatars/<이름>/portrait.png). 캐릭터를 고르기 전이면 비어 있다
    double bottom = 0;                         // portrait.json framing.bottom (하단 여백 비율 0~0.5)
    HeadBox head;                              // portrait.json head (선택)
    std::string png;                           // 읽은 파일 내용(Ok, NoAlpha 일 때만)
    std::vector<AvatarPart> parts;             // 검사를 통과한 더 넣은 그림(portrait.png 를 쓸 수 있을 때만)
    std::string partsNote;                     // 쓰지 않은 그림과 이유. 없으면 빈 문자열
    bool servable() const { return state == State::Ok || state == State::NoAlpha; }
    const std::string* part(const std::string& key) const { for (const auto& p : parts) if (p.key == key) return &p.png; return nullptr; }
};

inline const char* avatarStateKey(AvatarInfo::State s) {
    switch (s) {
        case AvatarInfo::State::Ok: return "ok";
        case AvatarInfo::State::NoAlpha: return "noalpha";
        case AvatarInfo::State::None: return "none";
        case AvatarInfo::State::BadName: return "badname";
        case AvatarInfo::State::BadFormat: return "bad";
        case AvatarInfo::State::TooLarge: return "toolarge";
        case AvatarInfo::State::DimTooLarge: return "dimtoolarge";
    }
    return "none";
}

// 화면과 명령이 보이는 안내. 정상(Ok)이면 빈 문자열.
inline std::string avatarMessage(const AvatarInfo& a) {
    switch (a.state) {
        case AvatarInfo::State::Ok: return {};
        case AvatarInfo::State::NoAlpha: return "배경이 있는 그림 같아(알파 채널 없음). 배경 없는 PNG를 쓰면 더 잘 어울려.";
        case AvatarInfo::State::None: return a.relPath.empty() ? std::string("캐릭터를 고르면 그림이 보여.") : "그림 없음: " + a.relPath + "에 배경 없는 PNG를 넣어 줘.";
        case AvatarInfo::State::BadName: return "아바타 이름이 올바르지 않아(경로 문자·점 불가).";
        case AvatarInfo::State::BadFormat: return "그림 형식 오류: " + a.relPath + "가 올바른 PNG가 아니야.";
        case AvatarInfo::State::TooLarge: return "그림 크기 초과: 파일은 8MB 이하여야 해.";
        case AvatarInfo::State::DimTooLarge: return "그림 크기 초과: 가로·세로는 4096px 이하여야 해.";
    }
    return {};
}

inline uint32_t be32(const std::string& s, size_t o) {
    return (uint32_t(uint8_t(s[o])) << 24) | (uint32_t(uint8_t(s[o + 1])) << 16) | (uint32_t(uint8_t(s[o + 2])) << 8) | uint32_t(uint8_t(s[o + 3]));
}

// PNG 검사: 시그니처, IHDR(크기·색 종류), 청크 구조, IEND. 알파는 색 종류 4·6 이거나 IDAT 앞에 tRNS 가 있을 때다.
// shortcut: 청크 CRC 와 압축 데이터는 검사하지 않는다(그림을 직접 해석하지 않고 브라우저가 그린다). 깨진 압축 데이터는 화면에서 그림이 안 보이는 것으로 드러난다.
inline AvatarInfo::State checkPng(const std::string& d) {
    using S = AvatarInfo::State;
    static const unsigned char sigBytes[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    const std::string sig(reinterpret_cast<const char*>(sigBytes), 8);
    if (d.size() < 8 + 25 + 12 || d.compare(0, 8, sig) != 0) return S::BadFormat;
    if (be32(d, 8) != 13 || d.compare(12, 4, "IHDR") != 0) return S::BadFormat;
    const uint32_t w = be32(d, 16), h = be32(d, 20); const uint8_t ctype = uint8_t(d[25]);
    if (w == 0 || h == 0) return S::BadFormat;
    if (ctype != 0 && ctype != 2 && ctype != 3 && ctype != 4 && ctype != 6) return S::BadFormat;
    bool alpha = ctype == 4 || ctype == 6, sawIdat = false, sawEnd = false;
    for (size_t o = 33; o + 12 <= d.size();) {  // 청크: 길이(4) 종류(4) 데이터 CRC(4)
        const uint32_t len = be32(d, o);
        if (len > d.size() || o + 12 + len > d.size()) return S::BadFormat;  // 잘린 파일
        const std::string type = d.substr(o + 4, 4);
        if (type == "tRNS" && !sawIdat) alpha = true;
        if (type == "IDAT") sawIdat = true;
        if (type == "IEND") { sawEnd = true; break; }
        o += 12 + len;
    }
    if (!sawIdat || !sawEnd) return S::BadFormat;
    if (w > kMaxAvatarDim || h > kMaxAvatarDim) return S::DimTooLarge;
    return alpha ? S::Ok : S::NoAlpha;
}

// portrait.json 의 문자열 필드를 찾는다. shortcut: 최상위·중첩을 가리지 않는 단순 검색이라 같은 이름이 둘이면 앞의 것을 쓴다. 선택 파일이라 이 정도로 둔다.
inline std::string jsonStringField(const std::string& j, const std::string& key) {
    size_t p = j.find("\"" + key + "\""); if (p == std::string::npos) return {};
    p = j.find(':', p); if (p == std::string::npos) return {};
    p = j.find('"', p); if (p == std::string::npos) return {};
    std::string out;
    for (++p; p < j.size() && j[p] != '"'; ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) { ++p; out += (j[p] == 'n' ? '\n' : j[p]); } else out += j[p];
        if (out.size() > 200) break;
    }
    return out;
}

inline double jsonNumberField(const std::string& j, const std::string& key) {
    size_t p = j.find("\"" + key + "\""); if (p == std::string::npos) return 0;
    p = j.find(':', p); if (p == std::string::npos) return 0;
    try { double v = std::stod(j.substr(p + 1, 16)); if (!std::isfinite(v)) return 0; return v < 0 ? 0 : v > 0.5 ? 0.5 : v; } catch (...) { return 0; }  // nan·inf 는 0(JSON 이 깨지지 않게)
}

enum class JsonRead { None, Ok, Bad };
// 이름이 key 인 항목의 {…} 를 out 에 담는다. 값이 key 인 문자열은 건너뛴다.
inline JsonRead jsonObjectField(const std::string& j, const std::string& key, std::string& out) {
    const std::string quoted = "\"" + key + "\"";
    for (size_t p = j.find(quoted); p != std::string::npos; p = j.find(quoted, p + 1)) {
        const size_t open = j.find_first_not_of(" \t\r\n", p + quoted.size());
        if (open == std::string::npos || j[open] != ':') continue;
        const size_t brace = j.find_first_not_of(" \t\r\n", open + 1);
        if (brace == std::string::npos || j[brace] != '{') return JsonRead::Bad;
        const size_t close = j.find('}', brace);
        if (close == std::string::npos) return JsonRead::Bad;
        out = j.substr(brace, close - brace + 1);
        return JsonRead::Ok;
    }
    return JsonRead::None;
}
// o 안의 숫자 하나. 숫자가 아니거나 범위를 벗어나면 v 를 바꾸지 않고 Bad 다.
inline JsonRead jsonNumberIn(const std::string& o, const std::string& key, double& v, double lo, double hi) {
    size_t k = o.find("\"" + key + "\""); if (k == std::string::npos) return JsonRead::None;
    k = o.find_first_not_of(" \t\r\n", k + key.size() + 2); if (k == std::string::npos || o[k] != ':') return JsonRead::Bad;
    const char* s = o.c_str() + k + 1; char* end = nullptr; const double n = std::strtod(s, &end);
    if (end == s || !std::isfinite(n) || n < lo || n > hi) return JsonRead::Bad;
    v = n; return JsonRead::Ok;
}

// portrait.json 의 선택 항목 head. 없거나 숫자가 아니거나 범위를 벗어난 값은 그 항목만 기본값이다.
inline HeadBox parseHead(const std::string& j) {
    HeadBox h; std::string o;
    if (jsonObjectField(j, "head", o) != JsonRead::Ok) return h;
    jsonNumberIn(o, "x", h.x, 0, 1); jsonNumberIn(o, "y", h.y, 0, 1); jsonNumberIn(o, "rx", h.rx, 0.01, 0.5); jsonNumberIn(o, "ry", h.ry, 0.01, 0.5); jsonNumberIn(o, "cheek", h.cheek, -1, 1);
    return h;
}

// 입, 눈, 얼굴 자리의 기본값을 머리 자리에서 정한다. 뺨 높이가 눈과 입 사이라 둘의 기준이다.
// shortcut: 비율은 어림한 값이다. 그림마다 다르면 portrait.json 의 mouth, eyes, face 로 고친다(Issue #161 §10).
inline PartBox partBox(const HeadBox& h, const std::string& what) {
    if (what == "mouth") return {h.x, h.y + h.ry * (h.cheek + .2), h.rx * .36, h.ry * .2};
    if (what == "eyes") return {h.x, h.y + h.ry * (h.cheek - .32), h.rx * .85, h.ry * .3};
    return {h.x, h.y + h.ry * (h.cheek - .14), h.rx * .95, h.ry * .78};
}

// 괄호와 따옴표의 짝만 본다. shortcut: 쉼표나 값의 꼴은 보지 않는다. 읽는 항목의 값은 따로 검사한다.
inline bool jsonShaped(const std::string& j) {
    int depth = 0; bool quoted = false, any = false;
    for (size_t i = 0; i < j.size(); ++i) {
        const char c = j[i];
        if (quoted) { if (c == '\\') ++i; else if (c == '"') quoted = false; continue; }
        if (c == '"') quoted = true; else if (c == '{') { ++depth; any = true; } else if (c == '}' && --depth < 0) return false;
        else if (!any && !std::strchr(" \t\r\n\xEF\xBB\xBF", c)) return false;
    }
    return any && !quoted && depth == 0;
}

// 더 넣은 그림을 읽는다. 쓸 수 없는 것은 그것만 빼고 이유를 partsNote 에 적는다. json 은 portrait.json 의 내용(없으면 빈 글), jsonBad 는 읽지 못했는가.
inline void loadParts(AvatarInfo& a, const std::filesystem::path& folder, const std::string& json, bool jsonBad) {
    namespace fs = std::filesystem;
    const uint32_t w = be32(a.png, 16), h = be32(a.png, 20);
    size_t total = 0; bool found = false;
    auto note = [&a](const std::string& s) { a.partsNote += (a.partsNote.empty() ? "" : " · ") + s; };
    for (const char* key : kAvatarParts) {
        std::error_code ec; const fs::path f = folder / (std::string(key) + ".png");
        if (!fs::is_regular_file(f, ec)) continue;
        found = true;
        const std::string file = std::string(key) + ".png", box = std::string(key).rfind("face-", 0) == 0 ? "face" : key;
        const auto size = fs::file_size(f, ec);
        if (ec) { note(file + "를 읽지 못했어"); continue; }
        if (size > kMaxAvatarBytes) { note(file + "는 8MB를 넘어 쓰지 않았어"); continue; }
        if (total + size > kMaxPartBytes) { note(file + "까지 더하면 32MB를 넘어 쓰지 않았어"); continue; }
        std::ifstream in(f, std::ios::binary);
        std::string d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto state = checkPng(d);
        if (state == AvatarInfo::State::BadFormat) { note(file + "는 올바른 PNG가 아니야"); continue; }
        if (state == AvatarInfo::State::DimTooLarge) { note(file + "는 가로나 세로가 4096px를 넘어 쓰지 않았어"); continue; }
        if (be32(d, 16) != w || be32(d, 20) != h) {
            note(file + "는 크기가 달라 쓰지 않았어(" + std::to_string(be32(d, 16)) + "×" + std::to_string(be32(d, 20)) + ", portrait.png는 " + std::to_string(w) + "×" + std::to_string(h) + ")"); continue;
        }
        PartBox b = partBox(a.head, box); std::string o; JsonRead r = jsonBad ? JsonRead::None : jsonObjectField(json, box, o);
        if (r == JsonRead::Ok) for (const auto& [k, v, lo, hi] : {std::tuple<const char*, double*, double, double>{"x", &b.x, 0, 1}, {"y", &b.y, 0, 1}, {"rx", &b.rx, .002, .5}, {"ry", &b.ry, .002, .5}})
            if (jsonNumberIn(o, k, *v, lo, hi) == JsonRead::Bad) r = JsonRead::Bad;
        if (r == JsonRead::Bad) { note(file + "는 portrait.json의 " + box + " 값이 잘못되어 쓰지 않았어"); continue; }
        if (state == AvatarInfo::State::NoAlpha && a.state == AvatarInfo::State::Ok) note(file + "는 배경이 있는 그림 같아");
        total += d.size();
        a.parts.push_back({key, std::move(d), b});
    }
    if (found && jsonBad) note("portrait.json을 읽지 못해 기본 자리에 그려");
}

// dirs 를 차례로 찾아 <dir>/<name>/portrait.png 가 있는 첫 폴더를 쓴다. 파일이 없으면 State::None.
inline AvatarInfo loadAvatar(const std::vector<std::filesystem::path>& dirs, const std::string& name, const std::string& shownBase = "avatars") {
    namespace fs = std::filesystem;
    AvatarInfo a; a.name = name; a.relPath = shownBase + "/" + name + "/portrait.png";
    if (!validPersonaName(name)) { a.state = AvatarInfo::State::BadName; return a; }
    for (const auto& dir : dirs) {
        if (dir.empty()) continue;
        std::error_code ec; fs::path f = dir / fs::u8path(name) / "portrait.png";
        if (!fs::is_regular_file(f, ec)) continue;
        const auto size = fs::file_size(f, ec);
        if (ec) { a.state = AvatarInfo::State::BadFormat; return a; }
        if (size > kMaxAvatarBytes) { a.state = AvatarInfo::State::TooLarge; return a; }
        std::ifstream in(f, std::ios::binary);
        std::string d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        a.state = checkPng(d);
        if (a.servable()) a.png = std::move(d);
        std::ifstream jf(dir / fs::u8path(name) / "portrait.json", std::ios::binary);  // 선택 파일
        std::string j; bool bad = false;
        if (jf) {
            j.assign((std::istreambuf_iterator<char>(jf)), std::istreambuf_iterator<char>());
            bad = j.size() > 4096 || !jsonShaped(j);
            if (j.size() <= 4096) { a.label = jsonStringField(j, "label"); a.credit = jsonStringField(j, "credit"); a.bottom = jsonNumberField(j, "bottom"); a.head = parseHead(j);
            if (!validUtf8(a.label)) a.label.clear();    // UTF-8 이 아닌 글자가 섞이면 상태 응답(JSON)이 깨지므로 버린다
            if (!validUtf8(a.credit)) a.credit.clear(); }
        }
        if (a.servable()) loadParts(a, dir / fs::u8path(name), j, bad);
        return a;
    }
    a.state = AvatarInfo::State::None;
    return a;
}

// 아바타 이름: --avatar 가 있으면 그것, 없으면 --persona 값(기본 suzune). --mock 은 인격 파일을 읽지 않지만 이름 값은 같은 규칙으로 정해진다.
inline std::string avatarName(const std::string& avatarArg, const std::string& personaName) { return avatarArg.empty() ? personaName : avatarArg; }
