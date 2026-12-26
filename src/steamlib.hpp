#pragma once
// 이 PC에 설치된 스팀 게임 목록(Issue #144 v18 §6-4). 스팀이 디스크에 적어 둔 목록 파일만 읽는다. 계정도 인터넷도 쓰지 않는다.
//   <스팀>\steamapps\libraryfolders.vdf            : 게임을 설치한 폴더들
//   <폴더>\steamapps\appmanifest_<번호>.acf        : 번호, 이름, 설치 상태, 설치한 자리
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace steamlib {

struct Game { std::string id, name; std::filesystem::path dir; };

// "키" "값" 줄의 값들. 묶음(중괄호)의 깊이는 보지 않는다: 쓰는 키(path, appid, name, StateFlags, installdir)는 한 뜻으로만 나온다
inline std::vector<std::string> values(const std::string& text, const std::string& key) {
    std::vector<std::string> out, line;
    std::string cur; bool in = false;
    const auto flush = [&] { if (line.size() == 2 && line[0] == key) out.push_back(line[1]); line.clear(); };
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (in && c == '\\' && i + 1 < text.size()) { cur += text[++i]; continue; }
        if (c == '"') { if (in) { line.push_back(cur); cur.clear(); } in = !in; continue; }
        if (in) cur += c; else if (c == '\n' || c == '{' || c == '}') flush();
    }
    flush();
    return out;
}
inline std::string read(const std::filesystem::path& p) {
    std::error_code ec; const auto n = std::filesystem::file_size(p, ec); if (ec || n > (1u << 20)) return {};
    std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {});
}
inline bool digits(const std::string& s) { return !s.empty() && s.size() <= 10 && s.find_first_not_of("0123456789") == std::string::npos; }

inline std::filesystem::path pathOf(const std::string& s) { try { return std::filesystem::u8path(s); } catch (const std::exception&) { return {}; } }  // UTF-8 이 아닌 글이면 빈 경로

// 스팀이 없으면 false. 내려받는 중인 게임과 여러 게임이 함께 쓰는 부품(228980)은 뺀다
inline bool installed(const std::filesystem::path& steam, std::vector<Game>& out) {
    namespace fs = std::filesystem; out.clear(); std::error_code ec;
    if (steam.empty() || !fs::exists(steam / "steam.exe", ec)) return false;
    std::vector<fs::path> roots = {steam}; for (const std::string& p : values(read(steam / "steamapps" / "libraryfolders.vdf"), "path")) if (const fs::path r = pathOf(p); !r.empty()) roots.push_back(r);
    std::set<std::string> seen;
    for (const fs::path& root : roots) for (fs::directory_iterator it(root / "steamapps", fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string file = it->path().filename().u8string(); if (file.rfind("appmanifest_", 0) != 0 || it->path().extension() != ".acf") continue;
        const std::string text = read(it->path()); const auto id = values(text, "appid"), name = values(text, "name"), flags = values(text, "StateFlags"), dir = values(text, "installdir");
        if (id.empty() || name.empty() || flags.empty() || dir.empty() || !digits(id[0]) || !digits(flags[0]) || name[0].empty() || dir[0].empty() || dir[0].find("..") != std::string::npos) continue;
        if (!(std::stoull(flags[0]) & 4) || id[0] == "228980" || !seen.insert(id[0]).second) continue;
        if (const fs::path d = pathOf(dir[0]); !d.empty() && !d.has_root_path()) out.push_back({id[0], name[0], root / "steamapps" / "common" / d});
    }
    return true;
}

}  // namespace steamlib
