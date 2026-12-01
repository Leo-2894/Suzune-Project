#pragma once
// 2D 아바타 그림(정지 PNG) 읽기와 검사. 그림은 사용자가 avatars/<이름>/portrait.png(추가한 캐릭터는 그 캐릭터 폴더)에 직접 넣는다(저장소에는 올리지 않는다).
// 서버는 시작할 때 한 번 읽고, 요청에서는 파일 이름이나 경로를 받지 않는다.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "persona.hpp"  // validPersonaName: 이름은 폴더 밖을 가리킬 수 없다

constexpr size_t kMaxAvatarBytes = 8u * 1024 * 1024;  // 파일 크기 상한 8MB
constexpr uint32_t kMaxAvatarDim = 4096;              // 가로·세로 상한(px)

// 머리 자리(그림 크기에 대한 비율): 감정 기호의 기준. 중심 x·y, 반지름 rx·ry, 뺨 높이 cheek(ry 의 배수). 기본값은 이전 구현(CPP_A portrait.json)에서 잰 값이다.
struct HeadBox { double x = .458, y = .084, rx = .172, ry = .087, cheek = .54; };

struct AvatarInfo {
    enum class State { Ok, NoAlpha, None, BadName, BadFormat, TooLarge, DimTooLarge } state = State::None;
    std::string name, label, credit, relPath;  // relPath: 화면에 보일 상대 경로(avatars/<이름>/portrait.png). 캐릭터를 고르기 전이면 비어 있다
    double bottom = 0;                         // portrait.json framing.bottom (하단 여백 비율 0~0.5)
    HeadBox head;                              // portrait.json head (선택)
    std::string png;                           // 읽은 파일 내용(Ok, NoAlpha 일 때만)
    bool servable() const { return state == State::Ok || state == State::NoAlpha; }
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

// portrait.json 의 선택 항목 head. 없거나 숫자가 아니거나 범위를 벗어난 값은 그 항목만 기본값이다.
inline HeadBox parseHead(const std::string& j) {
    HeadBox h;
    for (size_t p = j.find("\"head\""); p != std::string::npos; p = j.find("\"head\"", p + 1)) {
        const size_t open = j.find_first_not_of(" \t\r\n", p + 6);
        if (open == std::string::npos || j[open] != ':') continue;  // 값이 "head" 인 문자열은 건너뛴다
        const size_t brace = j.find_first_not_of(" \t\r\n", open + 1);
        if (brace == std::string::npos || j[brace] != '{') return h;
        const size_t close = j.find('}', brace);
        if (close == std::string::npos) return h;
        const std::string o = j.substr(brace, close - brace + 1);
        auto read = [&o](const std::string& key, double& v, double lo, double hi) {
            size_t k = o.find("\"" + key + "\""); if (k == std::string::npos) return;
            k = o.find_first_not_of(" \t\r\n", k + key.size() + 2); if (k == std::string::npos || o[k] != ':') return;
            const char* s = o.c_str() + k + 1; char* end = nullptr; const double n = std::strtod(s, &end);
            if (end != s && std::isfinite(n) && n >= lo && n <= hi) v = n;
        };
        read("x", h.x, 0, 1); read("y", h.y, 0, 1); read("rx", h.rx, 0.01, 0.5); read("ry", h.ry, 0.01, 0.5); read("cheek", h.cheek, -1, 1);
        return h;
    }
    return h;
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
        if (jf) {
            std::string j((std::istreambuf_iterator<char>(jf)), std::istreambuf_iterator<char>());
            if (j.size() <= 4096) { a.label = jsonStringField(j, "label"); a.credit = jsonStringField(j, "credit"); a.bottom = jsonNumberField(j, "bottom"); a.head = parseHead(j);
            if (!validUtf8(a.label)) a.label.clear();    // UTF-8 이 아닌 글자가 섞이면 상태 응답(JSON)이 깨지므로 버린다
            if (!validUtf8(a.credit)) a.credit.clear(); }
        }
        return a;
    }
    a.state = AvatarInfo::State::None;
    return a;
}

// 아바타 이름: --avatar 가 있으면 그것, 없으면 --persona 값(기본 suzune). --mock 은 인격 파일을 읽지 않지만 이름 값은 같은 규칙으로 정해진다.
inline std::string avatarName(const std::string& avatarArg, const std::string& personaName) { return avatarArg.empty() ? personaName : avatarArg; }
