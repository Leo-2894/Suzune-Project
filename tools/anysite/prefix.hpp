#pragma once
// 1겹 앞부분 일치를 저장 화면으로 잰다(Issue #144 v8 W-16). 받은 페이지의 JSON-LD 를 저장 화면의 글(markShown)과 목록 칸(markPrefix)에 견준다.
// 망·창·모델이 없다. 판정 규칙은 meta.hpp, 목록 읽기는 list.hpp 그대로 쓴다
#include <cstdlib>
#include <istream>
#include "list.hpp"
#include "meta.hpp"

namespace prefix {

// 저장 화면 파일(PR #145 의 pages/*.txt): 주소, 제목, "[요소]" 뒤에 한 줄에 한 칸. lists.cpp 의 load 와 같은 꼴이다(그 파일은 0-1c 동안 고치지 않아 여기 따로 둔다)
inline bool load(std::istream& f, site::Page& p) {
    std::string l; bool in = false; if (!std::getline(f, p.url) || !std::getline(f, p.title)) return false;
    while (std::getline(f, l)) {
        if (!in) { in = l.rfind("[요소]", 0) == 0; continue; }
        std::vector<std::string> c(1); for (char x : l) if (x == '\t') c.emplace_back(); else c.back() += x;
        if (c.size() < 8) continue;
        site::Node n; n.parent = std::atoi(c[1].c_str()); n.kind = static_cast<site::Kind>(std::atoi(c[2].c_str())); n.role = c[3]; n.name = c[4]; (n.kind == site::Kind::Link ? n.url : n.value) = c[5];
        n.enabled = c[6][0] == '1'; n.on = c[6][1] == '1'; n.shown = c[6][2] == '1'; n.click = c[6].size() > 3 && c[6][3] == '1'; n.y = std::atoi(c[7].c_str()); p.nodes.push_back(n);
    }
    return in;
}
inline bool said(const site::Node& n) { return n.shown && !n.name.empty() && (n.kind == site::Kind::Text || n.kind == site::Kind::Link); }
// 화면에 보이는 글 전부(글과 링크 이름)
inline std::string shownText(const site::Page& p) { std::string o; for (const site::Node& n : p.nodes) if (said(n)) o += n.name + "\n"; return o; }
// 목록 칸마다 이름과 그 칸 안의 보이는 글 전부
inline std::vector<meta::ScreenCell> cells(const site::Page& p, const std::vector<site::List>& lists) {
    std::vector<meta::ScreenCell> o;
    for (const site::List& l : lists) for (const site::Cell& c : l.cells) {
        meta::ScreenCell s{c.name, ""};
        for (size_t i = static_cast<size_t>(c.node < 0 ? 0 : c.node); c.node >= 0 && i < p.nodes.size(); ++i) {  // 문서 순서라 아래 칸은 뒤에 있다
            bool inside = false; for (int a = static_cast<int>(i); a >= 0 && !inside; a = p.at(a).parent) inside = a == c.node;
            if (!inside) break;  // 칸 아래는 이어져 있다
            if (said(p.nodes[i])) s.text += (s.text.empty() ? "" : " ") + p.nodes[i].name;
        }
        o.push_back(s);
    }
    return o;
}
inline meta::Found match(const std::string& html, const site::Page& screen, const site::Today& t) {
    meta::Found f = meta::read(html);
    meta::markShown(f.items, shownText(screen));
    meta::markPrefix(f.items, cells(screen, site::readLists(screen, t)));
    return f;
}

}  // namespace prefix
