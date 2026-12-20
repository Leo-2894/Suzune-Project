// 저장 화면으로 2겹 읽는 법을 만드는 개발용 도구(Issue #144 v9 순서 0-2 앞). 망·창·모델이 없다. 화면과 읽는 법은 저장소 밖에만 둔다
// 쓰는 법: anysite_recipes <오늘 YYYY-MM-DD> <저장 화면 폴더> <고르기.tsv> <읽는 법.txt> <읽는 법.dat>
//   고르기.tsv 한 줄: 배울 화면 파일 \t 화면 종류 \t 목록 번호(readLists 차례) \t 확인할 화면 파일 \t 그 화면의 같은 목록 번호
//   배울 화면의 목록에서 learn 하고, 확인할 화면을 그 읽는 법으로만(readWith) 읽어 본다. 칸이 나오고 이름이 그 목록과 반 넘게 같을 때만 넣는다
//   읽는 법.txt 는 recipe::write 꼴(구조 경로·자리·이름표만), 읽는 법.dat 는 시험 도구가 읽는 암호화 파일(Book)이다
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include "prefix.hpp"
#include "recipe.hpp"
#include "safe.hpp"  // siteOf. list.hpp 를 먼저 읽는다

static bool page(const std::string& dir, const std::string& f, site::Page& p) { std::ifstream in(std::filesystem::u8path(dir + "/" + f), std::ios::binary); return in && prefix::load(in, p); }

int main(int n, char** a) {
    site::Today t; if (n != 6 || std::sscanf(a[1], "%d-%d-%d", &t.y, &t.m, &t.d) != 3) { std::fputs("anysite_recipes <오늘> <저장 화면 폴더> <고르기.tsv> <읽는 법.txt> <읽는 법.dat>\n", stderr); return 2; }
    std::ifstream rows(std::filesystem::u8path(a[3]), std::ios::binary); if (!rows) { std::fputs("고르기 파일이 없음\n", stderr); return 2; }
    site::Book book{std::filesystem::u8path(a[5])}; std::vector<site::Recipe> all; int made = 0, rejected = 0;
    std::printf("화면\t사이트\t화면 종류\t칸\t값 자리\t확인 칸\t이름 같음\t값 찬 칸\t결과\n");
    for (std::string l; std::getline(rows, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> c(1); for (char x : l) if (x == '\t') c.emplace_back(); else c.back() += x;
        if (c.size() != 5) { std::printf("틀린 줄: %s\n", l.c_str()); return 2; }
        site::Page p, q; if (!page(a[2], c[0], p) || !page(a[2], c[3], q)) { std::printf("%s\t화면을 읽지 못함\n", c[0].c_str()); ++rejected; continue; }
        const auto lp = site::readLists(p, t), lq = site::readLists(q, t); const size_t i = std::strtoul(c[2].c_str(), nullptr, 10), k = std::strtoul(c[4].c_str(), nullptr, 10);
        if (i >= lp.size() || k >= lq.size()) { std::printf("%s\t목록 번호가 없음\n", c[0].c_str()); ++rejected; continue; }
        const std::string host = site::siteOf(site::parse(p.url).host);
        const site::Recipe r = site::learn(p, lp[i], host, c[1]);
        const site::Read2 got = r.path.empty() || r.name.empty() ? site::Read2{{}, true} : site::readWith(q, r, t);
        std::set<std::string> want; for (const site::Cell& x : lq[k].cells) want.insert(x.name);
        size_t same = 0, full = 0; for (const site::Cell& x : got.list.cells) { same += want.count(x.name); full += x.values.size() == r.values.size(); }
        std::string slots; for (const site::Slot& s : r.values) slots += (slots.empty() ? "" : ",") + std::string(site::whatName(s.what));
        const char* why = r.path.empty() ? "칸 경로가 반 넘게 같지 않음" : r.name.empty() ? "이름 자리가 반 넘게 같지 않음" : got.changed ? "확인 화면에서 칸 0" : same * 2 <= want.size() ? "확인 화면에서 이름이 반 넘게 다름" : "";
        std::printf("%s\t%s\t%s\t%zu\t%s\t%zu\t%zu/%zu\t%zu\t%s\n", c[0].c_str(), host.c_str(), c[1].c_str(), lp[i].cells.size(), slots.empty() ? "-" : slots.c_str(), got.list.cells.size(), same, want.size(), full, *why ? why : "넣음");
        if (*why) { ++rejected; continue; }
        if (!book.put(r)) { std::printf("%s\t한 호스트에 화면 종류 %d개를 넘음\n", c[0].c_str(), site::Book::kPerSite); ++rejected; continue; }
        all.push_back(r); ++made;
    }
    { std::ofstream out(std::filesystem::u8path(a[4]), std::ios::binary); out << site::write(all); }
    if (!book.save()) { std::fputs("읽는 법 파일을 쓰지 못함\n", stderr); return 1; }
    std::printf("넣음 %d, 못 만듦 %d\n", made, rejected);
    return 0;
}
