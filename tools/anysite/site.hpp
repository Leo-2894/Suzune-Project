#pragma once
// 어느 사이트든 다루기 시제품(Issue #144 순서 0)의 글, 주소, 화면 구조. 제품에 들어가지 않고 머지하지 않는다.
// 앞 시제품(PR #145)에서 순서 0-1이 쓰는 것만 가져왔다. 탭 읽기와 안전 판정은 순서 0-2에서 가져온다.
#include <algorithm>
#include <cctype>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace site {

// ---- 글 ----
inline std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return s; }
inline std::string clean(const std::string& s) {  // 줄바꿈·제어 문자는 빈칸 하나로. 화면의 글이 새 줄을 만들지 못하게 한다
    std::string o;
    for (unsigned char c : s) { if (c <= 32 || c == 127) { if (!o.empty() && o.back() != ' ') o += ' '; } else o += static_cast<char>(c); }
    if (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}
inline bool hit(const std::string& s, const std::regex& r) { return std::regex_search(s, r); }
inline bool whole(const std::string& s, const std::regex& r) { return std::regex_match(s, r); }

// ---- 주소 ----
struct Url { std::string scheme, host, path; int port = 0; bool ok = false; };  // path 는 ? 뒤까지. # 뒤는 버린다
inline std::string noFragment(const std::string& u) { return u.substr(0, u.find('#')); }
inline Url parse(const std::string& raw) {
    Url x; const std::string u = noFragment(raw); const size_t s = u.find("://");
    if (s == std::string::npos) return x;
    x.scheme = lower(u.substr(0, s)); if (x.scheme != "http" && x.scheme != "https") return x;
    const size_t e = (std::min)(u.size(), u.find_first_of("/?", s + 3)); std::string a = u.substr(s + 3, e - s - 3);
    if (a.find('@') != std::string::npos) return x;  // 이름이 든 주소는 사칭에 쓰인다
    x.port = x.scheme == "https" ? 443 : 80;
    if (const size_t c = a.rfind(':'); c != std::string::npos && a.back() != ']') {
        const std::string p = a.substr(c + 1);
        if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return x;
        x.port = std::atoi(p.c_str()); a.resize(c);
    }
    x.host = lower(a); while (!x.host.empty() && x.host.back() == '.') x.host.pop_back();
    x.path = u.substr(e); if (x.path.empty() || x.path[0] != '/') x.path = "/" + x.path;
    x.ok = !x.host.empty(); return x;
}

// ---- 화면 ----
enum class Kind { Other, Link, Button, Edit, Password, Combo, Check, Radio, Tab, Text, Item, Row, Heading, Doc, Option };
struct Node {  // 문서 순서. parent 는 같은 배열의 앞 번호(-1 은 문서)
    int parent = -1; Kind kind = Kind::Other; std::string name, url, value, role;  // role: search, navigation 같은 이름표. 암호 칸은 이름과 값을 읽지 않는다
    bool enabled = true, on = false, shown = true;  // on: 골라짐·켜짐. shown: 크기가 있음(스크롤해야 보이는 것도 true)
    int y = 0;
    bool click = false; std::string label;  // click: 브라우저가 눌린다고 표시함. label: 링크나 단추가 아닌 그런 칸의 안쪽 글
};
struct Page { std::string url, title; std::vector<Node> nodes; const Node& at(int i) const { return nodes[static_cast<size_t>(i)]; } };

inline bool adText(const std::string& s) { static const std::set<std::string> k = {"광고", "ad", "ads", "sponsored", "스폰서", "협찬", "파워링크"}; return k.count(lower(clean(s))) != 0; }
inline bool noticeText(const std::string& s) { static const std::regex edge("^[\\[(<]+|[\\])>]+$"); static const std::set<std::string> k = {"공지", "공지사항", "전체공지", "필독", "notice"}; return k.count(clean(std::regex_replace(lower(clean(s)), edge, ""))) != 0; }
inline bool readable(const std::string& s) { for (unsigned char c : s) if (std::isalnum(c) || (c >= 0xC3 && c <= 0xED && c != 0xE2)) return true; return false; }

}  // namespace site
