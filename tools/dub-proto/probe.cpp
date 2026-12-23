// 저장해 둔 답을 이 PC의 가짜 서버로 다시 흘려 보내 두 커밋의 시제품을 견주는 도구(Issue #158 순서 0, 머지하지 않음). 실제 모델과 음성 엔진을 부르지 않는다.
// 같은 이 파일과 fake.hpp 를 두 커밋의 onecall.hpp, measure.hpp 로 각각 짓는다(compare.cmd). 콘솔에는 id 와 수만 낸다.
#include "fake.hpp"
#include <cstdio>
#include <map>

namespace fs = std::filesystem;
static std::string slurp(const std::string& p) { std::ifstream f(fs::u8path(p), std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static double median(std::vector<double> v) { if (v.empty()) return -1; std::sort(v.begin(), v.end()); return v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2; }

static int run(const std::string& list, const std::string& rawFile, const std::string& persona, const std::string& out) {
    std::vector<measure::Item> items; json::Value raw; const PersonaState who = loadPersonaFile(fs::u8path(persona));
    if (!measure::parseItems(slurp(list), items).empty() || !json::parse(slurp(rawFile), raw) || raw.items.empty() || !who.ok()) { std::puts("말 목록, 저장한 답, 캐릭터 파일 가운데 읽지 못한 것이 있어."); return 2; }
    std::error_code ec; const fs::path dir = fs::temp_directory_path() / ("suzune-probe-" + std::to_string(GetCurrentProcessId())); fs::create_directories(dir / "wav", ec);
    chatgpt::writeSaved(dir / "chatgpt.dat", {"urn:uuid:00000000-0000-0000-0000-000000000000", "oaiapp_FAKECLIENT0123456789", "FAKEREFRESH-1"});
    std::string rows; int n = 0;
    {
        Server server; onecall::Stream stream(server.url("/responses"));
        chatgpt::Auth auth(stream, dir / "chatgpt.dat", chatgpt::Endpoints{server.url(""), "", server.url("/token"), "", "", server.url("/responses")});
        std::vector<std::pair<std::string, std::string>> said;
        const measure::Setup s{auth, stream, [] { return std::string("fake-model"); }, who, nameread::parseAnswer("綾森 香澄 / アヤモリ カスミ / 香澄"), "-",
                               [&](const std::string& t, const std::string& e) { said.emplace_back(t, e); SynthResult r; r.wav = "RIFF"; return r; }, nullptr, dir, 0};
        measure::Runner runner(s);
        for (const json::Value& a : raw.items) {
            const auto it = std::find_if(items.begin(), items.end(), [&](const measure::Item& x) { return x.id == a.str("id"); }); std::string sys;
            if (it == items.end() || !measure::notes(*it, sys)) { std::puts("저장한 답의 id 가 말 목록에 없어."); return 2; }
            Play p{a.str("답"), 3}; p.cut = a.str("끝난 까닭") != "완료 신호"; server.play = [&](const std::string&) { return p; };
            std::string body, korean, pieces; bool same = true, before = true; std::vector<double> late;
            const bool marked = p.text.find("[ja]\n") != std::string::npos;
            for (int k = 0; k < 9; ++k) {  // 앞의 다섯은 시간(가짜 서버는 쉬지 않고 쏟아 내므로 긴 답은 그 밀린 것을 읽는 시간까지 들어간다), 뒤의 넷은 다르게 나눠 보내기
                static const std::pair<size_t, size_t> splits[] = {{0, 0}, {1, 0}, {5, 7}, {0, 1}};
                p.pauseMs = k < 5 ? 100 : 0; p.step = k < 5 ? 3 : splits[k - 5].first; p.bytes = k < 5 ? 0 : splits[k - 5].second;
                said.clear(); server.bodies.clear(); const measure::Side d = runner.fresh(*it, sys);
                std::string now; for (const auto& x : said) now += (now.empty() ? "" : ",") + ("[" + measure::q(x.first) + "," + measure::q(x.second) + "]");
                const std::string lines = measure::shown(d, false), sent = server.bodies.size() == 1 ? server.bodies[0] : "요청이 하나가 아님";
                if (!k) { body = sent; korean = lines; pieces = now; } else same = same && body == sent && korean == lines && pieces == now;
                if (k < 5 && marked) {  // 서버가 `[ja]`를 보낸 때부터 한국어 답이 제품에 돌아온 때까지
                    const double ms = std::chrono::duration<double, std::milli>(stream.first->mark - server.marked).count() + stream.first->sent + d.checked; late.push_back(ms); before = before && ms < p.pauseMs;
                }
            }
            rows += (rows.empty() ? "" : ",\n") + ("{\"id\":" + measure::q(it->id) + ",\"요청\":" + measure::q(measure::shaOf(body)) + ",\"한국어\":" + measure::q(korean) + ",\"조각\":[" + pieces + "],\"늦음\":" + measure::num(marked ? (std::max)(0.0, median(late)) : -1) +
                    ",\"같음\":" + (same ? "true" : "false") + ",\"일본어보다 먼저\":" + (before ? "true" : "false") + "}");
            ++n;
        }
    }
    fs::remove_all(dir, ec);
    std::ofstream(fs::u8path(out), std::ios::binary | std::ios::trunc) << "[\n" << rows << "\n]\n";
    std::printf("답 %d개를 아홉 번씩 다시 흘려 보냈어.\n", n); return 0;
}

static bool yes(const json::Value& v, const char* k) { const json::Value* b = v.get(k); return b && b->type == json::Value::Type::Bool && b->b; }
static int compare(const std::string& a, const std::string& b) {
    json::Value x, y; if (!json::parse(slurp(a), x) || !json::parse(slurp(b), y) || x.items.empty() || x.items.size() != y.items.size()) { std::puts("두 결과의 수가 달라."); return 2; }
    int requests = 0, korean = 0, split = 0, before = 0, timed = 0; std::string changed, cuts, other, left; std::vector<double> was, is, more;
    for (size_t i = 0; i < x.items.size(); ++i) {
        const json::Value &o = x.items[i], &n = y.items[i]; const std::string id = " " + n.str("id"); if (o.str("id") != n.str("id")) return 2;
        requests += o.str("요청") == n.str("요청"); korean += o.str("한국어") == n.str("한국어"); split += yes(n, "같음"); before += yes(n, "일본어보다 먼저");
        const auto read = [](const json::Value& v, std::string& text, std::string& voiced, std::string& core) {  // 이은 글, 글자마다 감정을 붙인 글, 기호와 빈칸을 뺀 글
            std::string pieces;
            for (const auto& p : v.get("조각")->items) {
                const std::string& t = p.items[0].s; text += t; pieces += t + "|";
                for (size_t k = 0; k < t.size();) { const size_t e = charEnd(t, k); const std::string ch = t.substr(k, e - k); voiced += ch + p.items[1].s; if (ch != "*" && ch != "`" && ch != "#" && ch != "-" && ch != " " && ch != "\n" && ch != "　") core += ch; k = e; }
            }
            return pieces;
        };
        std::string t1, v1, c1, t2, v2, c2; const std::string p1 = read(o, t1, v1, c1), p2 = read(n, t2, v2, c2);
        if (v1 != v2) (c1 == c2 ? changed : other) += id; else if (p1 != p2) cuts += id;
        if (t2.find("**") != std::string::npos || t2.find('`') != std::string::npos || ("\n" + t2).find("\n#") != std::string::npos || ("\n" + t2).find("\n- ") != std::string::npos) left += id;
        const json::Value *w = o.get("늦음"), *z = n.get("늦음"); if (w && z && w->type == json::Value::Type::Number && z->type == json::Value::Type::Number) { ++timed; was.push_back(w->n); is.push_back(z->n); more.push_back(z->n - w->n); }
    }
    const int all = static_cast<int>(x.items.size()); const auto ids = [](const std::string& s) { return s.empty() ? std::string(" 없음") : s; };
    const double top = more.empty() ? 0 : *std::max_element(more.begin(), more.end()), gap = median(is) - median(was);
    std::printf("(가) 모델에 보내는 글이 바이트까지 같은 답: %d/%d\n(나) 한국어 대사와 떼어 낸 줄이 같은 답: %d/%d\n", requests, all, korean, all);
    std::printf("(다) `[ja]`를 보낸 뒤 한국어가 나가기까지(답 %d개, 다섯 번의 가운데값): 앞 커밋 %.2fms, 새 커밋 %.2fms, 답마다의 차이 가운데값 %+.2fms, 가장 큰 차이 %+.2fms\n    일본어가 더 오기 전에 한국어가 나간 답: %d/%d\n", timed, median(was), median(is), median(more), top, before, all);
    std::printf("음성으로 가는 글: 기호와 빈칸만 빠진 답%s / 그 밖에 글이나 감정이 달라진 답%s / 자른 자리만 달라진 답%s / 기호가 남은 답%s\n어디서 나눠 보내도 결과가 같은 답: %d/%d\n", ids(changed).c_str(), ids(other).c_str(), ids(cuts).c_str(), ids(left).c_str(), split, all);
    const bool ok = requests == all && korean == all && before == all && gap <= 1.0 && other.empty() && left.empty() && split == all;
    std::puts(ok ? "모두 맞음" : "맞지 않는 것이 있음"); return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "run" && argc == 6) return run(argv[2], argv[3], argv[4], argv[5]);
    if (mode == "compare" && argc == 4) return compare(argv[2], argv[3]);
    std::puts("dub_probe run <말 목록> <raw.json> <캐릭터 파일> <결과 파일> | dub_probe compare <앞 결과> <새 결과>"); return 2;
}
