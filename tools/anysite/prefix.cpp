// 1겹 앞부분 일치를 저장 화면으로 재는 개발용 도구(Issue #144 v8 W-16). 망·창·모델이 없다. 받기는 anysite_meta --fetch 로 따로 한다
// 쓰는 법: anysite_prefix <오늘 YYYY-MM-DD> <이름> <저장 화면 파일> <받은 HTML> <결과.jsonl>
//   결과: 적어 둔 것(JSON-LD·microdata) 하나에 한 줄. 화면 글은 결과 파일에만 있고 저장소에 두지 않는다
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <fstream>
#include <sstream>
#include "prefix.hpp"

static std::string quote(const std::string& s) { std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if (static_cast<unsigned char>(c) >= 32) o += c; } return o + "\""; }

int main(int n, char** a) {
    site::Today t; if (n != 6 || std::sscanf(a[1], "%d-%d-%d", &t.y, &t.m, &t.d) != 3) { std::fputs("anysite_prefix <오늘> <이름> <저장 화면 파일> <받은 HTML> <결과.jsonl>\n", stderr); return 2; }
    std::ifstream sf(a[3], std::ios::binary); site::Page screen; if (!prefix::load(sf, screen)) { std::fputs("저장 화면을 읽지 못함\n", stderr); return 1; }
    std::ifstream hf(a[4], std::ios::binary); if (!hf) { std::fputs("받은 HTML 이 없음\n", stderr); return 1; }
    std::stringstream b; b << hf.rdbuf();
    const meta::Found f = prefix::match(b.str(), screen, t);
    std::ofstream out(a[5], std::ios::binary); int products = 0, whole = 0, head = 0;
    for (size_t k = 0; k < f.items.size(); ++k) {
        const meta::Item& it = f.items[k]; products += it.kind == "product"; whole += it.shown && !it.prefix; head += it.prefix;
        out << "{\"page\":" << quote(a[2]) << ",\"item\":" << k << ",\"kind\":" << quote(it.kind) << ",\"from\":" << quote(it.from) << ",\"name\":" << quote(it.name) << ",\"listed\":" << quote(it.listed)
            << ",\"shown\":" << (it.shown ? "true" : "false") << ",\"prefix\":" << (it.prefix ? "true" : "false") << ",\"values\":[";
        for (size_t v = 0; v < it.values.size(); ++v) out << (v ? "," : "") << "{\"what\":" << quote(it.values[v].what) << ",\"text\":" << quote(it.values[v].text) << "}";
        out << "]}\n";
    }
    std::printf("%s\tJSON-LD 블록 %d, 못 읽음 %d, 적어 둔 것 %zu, 상품 %d, 통째로 있음 %d, 앞부분 일치 %d\n", a[2], f.blocks, f.badBlocks, f.items.size(), products, whole, head);
    return 0;
}
