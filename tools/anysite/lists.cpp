// 저장된 화면 파일에서 목록을 읽어 한 칸에 한 줄(JSON)로 적는 개발용 도구(Issue #144 순서 0-1). 창, 네트워크, 모델 호출이 없다.
// 쓰는 법: anysite_lists <오늘 YYYY-MM-DD> <화면 폴더> <결과 파일> [<후보 파일>] < 화면 파일 이름들
// 후보 파일(v8 0-1c): 화면마다 한 줄 {"screen","pick":[목록 번호 최대 3개],"unsure"}. 부탁 없이 고른다(모델 0회). 목록 번호는 결과 파일의 "list"와 같다
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <fstream>
#include <iostream>
#include "list.hpp"

static bool load(const std::string& path, site::Page& p) {
    std::ifstream f(path, std::ios::binary); std::string l; bool in = false; if (!f || !std::getline(f, p.url) || !std::getline(f, p.title)) return false;
    while (std::getline(f, l)) {
        if (!in) { in = l.rfind("[요소]", 0) == 0; continue; }
        std::vector<std::string> c(1); for (char x : l) if (x == '\t') c.emplace_back(); else c.back() += x;
        if (c.size() < 8) continue;
        site::Node n; n.parent = std::atoi(c[1].c_str()); n.kind = static_cast<site::Kind>(std::atoi(c[2].c_str())); n.role = c[3]; n.name = c[4]; (n.kind == site::Kind::Link ? n.url : n.value) = c[5];
        n.enabled = c[6][0] == '1'; n.on = c[6][1] == '1'; n.shown = c[6][2] == '1'; n.click = c[6].size() > 3 && c[6][3] == '1'; n.y = std::atoi(c[7].c_str()); p.nodes.push_back(n);
    }
    return in;
}
static std::string quote(const std::string& s) { std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if (static_cast<unsigned char>(c) >= 32) o += c; } return o + "\""; }

int main(int n, char** a) {
    site::Today t; if ((n != 4 && n != 5) || std::sscanf(a[1], "%d-%d-%d", &t.y, &t.m, &t.d) != 3) return 2;
    std::ofstream out(a[3], std::ios::binary), pick; if (n == 5) pick.open(a[4], std::ios::binary); int bad = 0;
    for (std::string name; std::getline(std::cin, name);) {
        while (!name.empty() && name.back() == '\r') name.pop_back();
        site::Page p; if (!load(std::string(a[2]) + "/" + name, p)) { std::fprintf(stderr, "%s\n", name.c_str()); ++bad; continue; }
        const auto lists = site::readLists(p, t);
        if (pick.is_open()) { const site::Candidates c = site::candidates(lists, site::Want{}, {}); pick << "{\"screen\":" << quote(name) << ",\"pick\":["; for (size_t k = 0; k < c.lists.size(); ++k) pick << (k ? "," : "") << c.lists[k]; pick << "],\"unsure\":" << (c.unsure ? "true" : "false") << "}\n"; }
        for (size_t i = 0; i < lists.size(); ++i) for (const site::Cell& c : lists[i].cells) {
            out << "{\"screen\":" << quote(name) << ",\"list\":" << i << ",\"node\":" << c.node << ",\"name\":" << quote(c.name) << ",\"url\":" << quote(c.url) << ",\"ad\":" << (c.ad ? "true" : "false") << ",\"values\":[";
            for (size_t k = 0; k < c.values.size(); ++k) out << (k ? "," : "") << "{\"what\":\"" << site::whatName(c.values[k].what) << "\",\"text\":" << quote(c.values[k].text) << ",\"num\":" << std::to_string(c.values[k].num) << "}";
            out << "]}\n";
        }
    }
    return bad ? 1 : 0;
}
