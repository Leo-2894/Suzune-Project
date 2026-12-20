// 사이트가 적어 둔 정보(1겹)를 재는 개발용 도구(Issue #144 v6 순서 0-1b ②). 창과 모델 호출이 없다. 페이지와 결과는 저장소 밖(debug/)에만 둔다.
// 받기: anysite_meta --fetch <주소 목록> <폴더>   목록은 한 줄에 "이름<탭>주소[<탭>허락]". 폴더에 <이름>.html 과 fetch.tsv 를 쓴다
//   받기 전에 주소마다(넘겨받는 곳도) §5-2 가는 곳을 본다(v9). 처음 한 번 묻는 곳은 셋째 칸이 "예"일 때만 받고, 아니면 받기 전에 멈춘다
// 로봇: anysite_meta --robots <주소 목록>   주소마다 robots.txt 만 받아 1겹 받기(suzune·* 그룹, 사용자가 시킨 AI 이름 그룹)와 가는 곳(§5-2: 열기만·처음 한 번 묻기·그냥 됨)을 함께 판정한다. 페이지는 받지 않는다
// 재기: anysite_meta --read <폴더> <결과.jsonl>   받아 둔 페이지만 읽는다(망을 쓰지 않는다). 화면 글은 같은 페이지의 그려지는 글로 갈음한다
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include "robotsplace.hpp"

static std::string quote(const std::string& s) {
    std::string o = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (static_cast<unsigned char>(c) < 32) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}
static std::vector<std::vector<std::string>> rows(const std::string& path) {
    std::ifstream f(path, std::ios::binary); std::vector<std::vector<std::string>> out;
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> c(1); for (const char x : l) if (x == '\t') c.emplace_back(); else c.back() += x;
        out.push_back(c);
    }
    return out;
}
static std::string clean(std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; }

static int fetchAll(const std::string& list, const std::string& dir) {
    std::ofstream log(dir + "/fetch.tsv", std::ios::binary);
    log << "이름\t주소\t넘겨준 뒤\t상태\t이유\t바이트\tms\n";
    web::RobotsBoth both{web::Policy()}; int got = 0, all = 0;
    for (const auto& r : rows(list)) {
        if (r.size() < 2) continue;
        ++all;
        const web::Fetched f = both.fetch(r[1], r.size() > 2 && r[2] == "예");  // 한 번에 한 곳씩(§5-4)
        if (f.why.empty()) { std::ofstream(dir + "/" + r[0] + ".html", std::ios::binary) << f.html; ++got; }
        log << r[0] << '\t' << r[1] << '\t' << clean(f.at) << '\t' << f.status << '\t' << (f.why.empty() ? "받음" : f.why) << '\t' << f.html.size() << '\t' << f.ms << '\n';
        std::printf("%s\t%s\t%lld ms\n", r[0].c_str(), f.why.empty() ? "받음" : f.why.c_str(), f.ms);
    }
    std::printf("받음 %d/%d\n", got, all);
    return 0;
}

static int readAll(const std::string& dir, const std::string& outPath) {
    std::ofstream out(outPath, std::ios::binary);
    std::printf("이름\tJSON-LD\t못읽음\tmicrodata\t쓰는칸\t화면에있음\t이름없음\t그밖의종류\n");
    int pages = 0, withInfo = 0, withItems = 0, items = 0, shown = 0;
    for (const auto& r : rows(dir + "/fetch.tsv")) {
        if (r.size() < 5 || r[4] != "받음") continue;
        std::ifstream f(dir + "/" + r[0] + ".html", std::ios::binary); std::stringstream b; b << f.rdbuf(); const std::string html = b.str();
        meta::Found m = meta::read(html); meta::markShown(m.items, meta::screenText(html));
        int s = 0, other = 0; for (const meta::Item& it : m.items) s += it.shown; for (const auto& t : m.otherTypes) other += t.second;
        ++pages; withInfo += m.blocks > m.badBlocks || m.mdItems > 0; withItems += !m.items.empty(); items += static_cast<int>(m.items.size()); shown += s;
        std::printf("%s\t%d\t%d\t%d\t%zu\t%d\t%d\t%d\n", r[0].c_str(), m.blocks, m.badBlocks, m.mdItems, m.items.size(), s, m.unnamed, other);
        for (const meta::Item& it : m.items) {
            out << "{\"page\":" << quote(r[0]) << ",\"from\":" << quote(it.from) << ",\"kind\":" << quote(it.kind) << ",\"name\":" << quote(it.name) << ",\"url\":" << quote(it.url) << ",\"values\":[";
            for (size_t k = 0; k < it.values.size(); ++k) out << (k ? "," : "") << "{\"what\":" << quote(it.values[k].what) << ",\"text\":" << quote(it.values[k].text) << "}";
            // 뺀 까닭은 markShown 의 두 조건 그대로
            const char* why = it.shown ? "" : meta::chars(meta::key(it.name)) < 2 ? "이름이 2글자 미만" : "화면 글에 이름이 없음";
            out << "],\"shown\":" << (it.shown ? "true" : "false") << ",\"dropped\":" << quote(why) << "}\n";
        }
    }
    std::printf("페이지 %d, 정보가 있는 곳 %d, 쓰는 칸이 있는 곳 %d, 쓰는 칸 %d, 그중 화면에 있음 %d\n", pages, withInfo, withItems, items, shown);
    return 0;
}

// 1겹 받기와 가는 곳(§5-2) 판정을 함께 낸다(robotsplace.hpp). 받기 "허용"이 가는 곳 "그냥 됨"을 뜻하지 않는다
static int robotsAll(const std::string& list) {
    web::RobotsBoth both{web::Policy()};
    std::printf("이름\t주소\t받기\t가는 곳\t까닭\n");
    for (const auto& r : rows(list)) {
        if (r.size() < 2) continue;
        const web::Both b = both.judge(r[1]);
        std::printf("%s\t%s\t%s\t%s\t%s\n", r[0].c_str(), r[1].c_str(), b.fetch.empty() ? "허용" : b.fetch.c_str(), web::placeWord(b.place.place), b.place.why.empty() ? "-" : b.place.why.c_str());
    }
    return 0;
}

int main(int n, char** a) {
    if (n == 4 && std::string(a[1]) == "--fetch") return fetchAll(a[2], a[3]);
    if (n == 4 && std::string(a[1]) == "--read") return readAll(a[2], a[3]);
    if (n == 3 && std::string(a[1]) == "--robots") return robotsAll(a[2]);
    std::fputs("anysite_meta --fetch <주소 목록> <폴더> | --read <폴더> <결과.jsonl> | --robots <주소 목록>\n", stderr);
    return 2;
}
