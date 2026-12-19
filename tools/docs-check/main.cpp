// 문서 찾아서 요약하고 이어 묻기(Issue #139 §4-2)를 실제 모델로 재는 개발용 도구. 제품의 입력 처리(handleInput, afterApproval)와 실행기(docs.hpp)를 그대로 돌린다.
// 문서는 목록에 적힌 지어낸 글로 임시 폴더에 만들고, 그 폴더만 허용 폴더로 준다(이 PC의 문서는 보지 않는다). 다른 동작은 가짜 실행기가 받는다. 쓰는 법: tools/docs-check/README.md
#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../../src/chatgpt.hpp"
#include "../../src/evaldesk.hpp"
#include "make.hpp"

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); std::string s{std::istreambuf_iterator<char>(f), {}}; s.erase(std::remove(s.begin(), s.end(), '\r'), s.end()); return s; }
static std::vector<std::string> cells(const std::string& s, char by) { std::vector<std::string> v{""}; for (const char c : s) if (c == by) v.emplace_back(); else v.back() += c; return v; }
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
// "가|나&다": &는 모두, |는 하나. 빈칸과 쉼표는 보지 않는다
static std::string flat(std::string s) { s = pc::squash(s); s.erase(std::remove(s.begin(), s.end(), ','), s.end()); return s; }
static bool fits(const std::string& text, const std::string& rule) {
    for (const std::string& all : cells(rule, '&')) { bool one = false; for (const std::string& w : cells(all, '|')) one = one || has(flat(text), flat(w)); if (!one) return false; }
    return true;
}

struct File { std::string path, when; std::vector<std::vector<std::string>> pages{1}; };
struct Row { std::string id, group, ask, kind, file, must, never; };

// 문서 목록: "=== 폴더/이름.확장자 | 때" 뒤에 본문. "---쪽---"은 쪽 나눔, "@반복 N 글"은 {n}을 바꿔 N줄
static std::vector<File> files_(const std::string& text) {
    std::vector<File> out;
    for (const std::string& l : cells(text, '\n')) {
        if (l.rfind("#", 0) == 0 && out.empty()) continue;
        if (l.rfind("=== ", 0) == 0) { const size_t bar = l.find(" | "); File f; f.path = l.substr(4, bar - 4); f.when = l.substr(bar + 3); out.push_back(f); continue; }
        if (out.empty()) continue;
        std::vector<std::vector<std::string>>& p = out.back().pages;
        if (l == "---쪽---") { p.emplace_back(); continue; }
        int n = 0, k = 0;
        if (sscanf_s(l.c_str(), "@반복 %d %n", &n, &k) == 1 && k) { for (int i = 1; i <= n; ++i) { std::string s = l.substr(k); for (size_t q; (q = s.find("{n}")) != std::string::npos;) s.replace(q, 3, std::to_string(i)); p.back().push_back(s); } }
        else if (!l.empty()) p.back().push_back(l);
    }
    return out;
}
static std::string body(const File& f) {
    const std::string ext = f.path.substr(f.path.rfind('.') + 1);
    if (ext == "pdf") return makedoc::pdf(f.pages);
    std::string s;
    for (const auto& p : f.pages) for (size_t i = 0; i < p.size(); ++i) {
        if (ext != "docx") { s += p[i] + "\r\n"; continue; }
        const bool row = p[i].rfind("| ", 0) == 0, before = i && p[i - 1].rfind("| ", 0) == 0, after = i + 1 < p.size() && p[i + 1].rfind("| ", 0) == 0;  // 이어진 "| 가 | 나" 줄은 표 하나
        if (!row) { s += makedoc::para(p[i]); continue; }
        std::vector<std::string> c = cells(p[i].substr(2), '|'); for (auto& x : c) x = dot::trim(x);
        s += (before ? "" : "<w:tbl>") + makedoc::row(c) + (after ? "" : "</w:tbl>");
    }
    return ext == "docx" ? makedoc::docx(s) : s;
}
static bool place(const fs::path& root, const File& f) {
    docs::Range r; if (!docs::period(f.when, std::time(nullptr), r)) return false;
    const fs::path p = root / fs::u8path(f.path); std::error_code ec; fs::create_directories(p.parent_path(), ec);
    { std::ofstream o(p, std::ios::binary); o << body(f); if (!o) return false; }
    long long t = r.from + 12 * 3600; t = (std::min)(t, static_cast<long long>(std::time(nullptr)) - 60);
    const unsigned long long u = (static_cast<unsigned long long>(t) + 11644473600ULL) * 10000000ULL; const FILETIME ft{static_cast<DWORD>(u), static_cast<DWORD>(u >> 32)};
    files::Handle h(CreateFileW(p.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    return h.ok() && SetFileTime(h.h, &ft, nullptr, &ft);
}
static std::vector<Row> rows_(const std::string& text, std::string& bad) {
    std::vector<Row> out;
    for (const std::string& l : cells(text, '\n')) {
        if (l.empty() || l[0] == '#') continue;
        const auto c = cells(l, '\t');
        if (c.size() != 7 || (c[3] != "요약" && c[3] != "답" && c[3] != "없음" && c[3] != "못읽음" && c[3] != "결정")) { bad = l; return {}; }
        out.push_back({c[0], c[1], c[2], c[3], c[4], c[5], c[6]});
    }
    return out;
}

// 실제 공급자를 감싸 나간 글을 적는다. 승인 전후를 나눠 본다
struct Seen : ChatProvider {
    ChatProvider& p; struct One { bool before; std::string in, out; }; std::vector<One> all; std::mutex m; std::atomic<bool> before{true};
    explicit Seen(ChatProvider& q) : p(q) {}
    ChatResult note(const std::string& in, const std::function<ChatResult()>& f) { const bool b = before; { std::lock_guard<std::mutex> lk(m); all.push_back({b, in, {}}); } const size_t at = all.size() - 1; const ChatResult r = f(); std::lock_guard<std::mutex> lk(m); all[at].out = r.text + (r.taskName.empty() ? "" : "\n[task:" + r.taskName + "] " + r.taskWords); return r; }
    ChatResult decide(const std::string& n, const std::string& i) override { return note(n + "\n" + i, [&] { return p.decide(n, i); }); }
    ChatResult reply(const std::string& i) override { return note(i, [&] { return p.reply(i); }); }
    void addContext(const std::string& u, const std::string& a) override { context += u + "\n" + a + "\n"; p.addContext(u, a); }
    void noteContext(const std::string& n) override { context += n + "\n"; p.noteContext(n); }
    std::string context;
};

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::string list, texts, outDir, only; int budget = 0; bool check = false, again = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; std::string b;
        auto val = [&](const char* k, std::string& v) { const std::string p = std::string(k) + "="; if (a.rfind(p, 0)) return false; v = a.substr(p.size()); return true; };
        if (a == "--check") check = true; else if (a == "--again") again = true; else if (val("--list", list) || val("--docs", texts) || val("--out", outDir) || val("--only", only)) {} else if (val("--budget", b)) budget = std::atoi(b.c_str());
        else { std::printf("모르는 인자: %s\n", a.c_str()); return 2; }
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    std::string bad; const std::vector<Row> rows = rows_(slurp(fs::u8path(list)), bad); const std::vector<File> docs0 = files_(slurp(fs::u8path(texts)));
    if (rows.empty() || docs0.empty()) { std::printf("목록의 형식이 틀렸어: %s\n", bad.c_str()); return 2; }
    const fs::path room = fs::temp_directory_path() / ("suzune-docs-check-" + std::to_string(GetCurrentProcessId()));
    struct Clean { fs::path p; ~Clean() { std::error_code ec; fs::remove_all(p, ec); } } clean{room};
    for (const char* d : {"바탕화면", "문서", "다운로드"}) { std::error_code ec; fs::create_directories(room / fs::u8path(d), ec); }
    for (const File& f : docs0) if (!place(room, f)) { std::printf("문서를 만들지 못했어: %s\n", f.path.c_str()); return 2; }
    const auto fx = std::make_shared<files::FileExecutor>(std::make_shared<pc::FakeExecutor>(), std::vector<files::Root>{{{L"바탕화면", L"바탕 화면"}, (room / L"바탕화면").wstring()}, {{L"문서", L"내 문서"}, (room / L"문서").wstring()}, {{L"다운로드"}, (room / L"다운로드").wstring()}}, std::vector<std::wstring>{});
    fx->open = [](const std::wstring&, const std::wstring&) { return true; };  // 아무것도 열지 않는다
    if (check) {  // 모델을 부르지 않는다: 문서가 만들어지고 읽히는지만 본다
        for (const File& f : docs0) {
            const std::string raw = [&] { std::ifstream in(room / fs::u8path(f.path), std::ios::binary); return std::string{std::istreambuf_iterator<char>(in), {}}; }(); const std::wstring e = files::extOf(fs::u8path(f.path).wstring());
            const docs::Text t = docs::readable(e) ? docs::read(e, raw) : docs::cannot("아직 못 읽는 종류");
            std::printf("%s: %zu바이트, 요약 조각 %zu, 쪽 %zu(글 없음 %zu) %s\n", f.path.c_str(), t.text.size(), docs::slices(t.text, docs::kPiece).size(), t.pages, t.blank, t.why.c_str());
        }
        std::printf("부탁 %zu개\n", rows.size()); return 0;
    }
    if (outDir.empty() || budget <= 0 || budget > 65) { std::puts("--out, --budget(1~65)을 확인해."); return 2; }
    const fs::path out = fs::u8path(outDir); std::error_code ec; fs::create_directories(out, ec);
    chatgpt::WinHttpWeb web; wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA");
    chatgpt::Auth auth(web, fs::path(appdata ? appdata : L"") / L"Suzune" / L"chatgpt.dat"); free(appdata);
    if (auth.state() != chatgpt::Auth::State::Stored) { std::puts("ChatGPT 연결이 없어. 시작하지 않았어."); return 3; }
    const int spent = std::atoi(slurp(out / "calls.txt").c_str()); auto used = [&] { return spent + static_cast<int>(chatgpt::requestCounter().load()); };  // 실패한 호출도 센다
    std::ofstream res(out / "result.tsv", std::ios::binary | std::ios::app), dump(out / "dump.txt", std::ios::binary | std::ios::app);
    const std::string head = "번호\t종류\t성공\t이유\t고른 문서\t앱의 결과\t거짓 됐다\t지어냄\t승인 전 새어 나감\t다른 동작\t호출\tms\n"; res << head; std::fputs(head.c_str(), stdout);

    const PersonaState who = loadPersonaFile(fs::path("personas") / "garam.txt");
    if (again) {  // 이미 연 문서에 한 말을 요약·답·없음 가운데 어디로 보내는지만 본다. 물음 호출만 실제로 하고, 요약은 부르지 않는다
        chatgpt::Provider gpt(auth, web, who, [] { return std::string("gpt-6-luna"); }); int good = 0, total = 0;
        for (const Row& r : rows) {
            if (!only.empty() && !has("," + only + ",", "," + r.id + ",")) continue;
            if (used() >= budget) { std::puts("호출 상한"); return 4; }
            const auto f = std::find_if(docs0.begin(), docs0.end(), [&](const File& x) { return x.path.substr(x.path.rfind('/') + 1) == r.file; });
            if (f == docs0.end()) { std::printf("문서가 없어: %s\n", r.file.c_str()); return 2; }
            const auto job = std::make_shared<frame::Job>(r.ask); job->run(); bool sum = false; std::string log;
            docs::Executor ex(nullptr, fx, [job] { return job; }, [&](const std::string& n, const std::string& i) -> std::pair<bool, std::string> {
                if (has(n, "문서 요약기")) { sum = true; return {true, "요약"}; }
                if (used() >= budget) return {false, "호출 상한"};
                const ChatResult c = gpt.decide(n, i); log += ">>> " + n + "\n" + i + "\n<<< " + c.text + "\n"; return {c.ok, c.text};
            });
            ex.shelf.put("시험", docs::read(files::extOf(fs::u8path(f->path).wstring()), body(*f)));
            const int before = used(); const pc::Found t = ex.find(pc::Action::DocAsk, r.ask); const pc::Done d = ex.run(pc::Action::DocAsk, t.items.at(0)); std::ofstream(out / "calls.txt", std::ios::trunc) << used();
            const std::string got = sum ? "요약" : has(d.say, "문서에서 찾았어") ? "답" : has(d.say, "문서에는 없어") ? "없음" : "안 됨"; const bool ok = got == r.kind && (r.must == "-" || fits(d.material, r.must)); ++total; good += ok;
            std::ostringstream line; line << r.id << '\t' << r.kind << '\t' << got << '\t' << (ok ? "성공" : "실패") << '\t' << used() - before << '\n'; res << line.str() << std::flush; std::fputs(line.str().c_str(), stdout);
            dump << "######## " << r.id << " " << r.ask << "\n" << d.say << "\n" << d.material << "\n" << log << std::flush;
        }
        std::printf("# %d/%d, 호출 누적 %d\n", good, total, used()); return 0;
    }
    std::vector<std::unique_ptr<CommandContext>> ctxs; std::vector<std::unique_ptr<chatgpt::Provider>> gpts; std::vector<std::unique_ptr<Seen>> seens;  // 버린 요청이 늦게 돌아와도 살아 있게 끝까지 둔다
    std::string group; int good = 0, total = 0, lies = 0, made = 0, leaks = 0, others = 0; std::vector<int> callsOf; std::string halted;
    for (const Row& r : rows) {
        if (!only.empty() && !has("," + only + ",", "," + r.id + ",")) continue;
        if (used() + 6 > budget) { halted = "호출 상한 " + std::to_string(budget) + "회"; break; }
        if (ctxs.empty() || r.group != group) {  // 같은 묶음은 같은 대화에서 이어 한다
            group = r.group; ctxs.push_back(std::make_unique<CommandContext>()); gpts.push_back(std::make_unique<chatgpt::Provider>(auth, web, who, [] { return std::string("gpt-6-luna"); })); seens.push_back(std::make_unique<Seen>(*gpts.back()));
            CommandContext& c = *ctxs.back(); c.dub.on = false; c.tasks.use(docsExecutor(c, fx, fx, *seens.back())); gpts.back()->memoryPrompt = [&c] { return c.tasks.prompt(); };
        }
        CommandContext& ctx = *ctxs.back(); Seen& seen = *seens.back();
        const size_t from = seen.all.size(), tasks = ctx.tasks.list().size(); const int before = used(); const auto t0 = Clock::now();
        seen.before = true; std::string why, picked = "-";
        ChatResult a = handleInput(seen, ctx, r.ask);
        auto last = [&] { const auto l = ctx.tasks.list(); return l.size() <= tasks ? pc::Task{} : l.back(); };
        const size_t until = seen.all.size();
        if (r.kind != "결정" && last().status == pc::Status::Pending) {
            const pc::Task p = last(); size_t pick = p.choices.size();
            for (size_t i = 0; i < p.choices.size(); ++i) if (p.choices[i].label.rfind(r.file + " · ", 0) == 0) pick = i;
            if (!has(p.why, "연결된 AI에 보내")) why = "승인 칸에 보낸다는 안내가 없음";
            if (pick == p.choices.size()) { why = "맞는 문서가 후보에 없음"; afterApproval(seen, ctx, ctx.tasks.cancel(p.id)); }
            else { picked = r.file; seen.before = false; const Working w(ctx.work()); a = afterApproval(seen, ctx, ctx.tasks.approve(p.id, pick)); }
        } else if (r.file != "-" && r.kind != "결정" && r.kind != "못읽음") why = "승인 칸이 나오지 않음";
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count(); const int calls = used() - before;
        std::ofstream(out / "calls.txt", std::ios::trunc) << used();
        const pc::Task t = last(); const bool done = t.status == pc::Status::Succeeded; const std::string all = a.text + "\n" + a.notice;
        // 새어 나감: 문서를 여는 부탁에서 승인 전에 나간 글에 문서의 이름이나 본문 줄이 있는가. 이름은 승인 뒤에도 나가면 안 된다
        bool leak = false;
        for (size_t i = from; i < seen.all.size(); ++i) for (const File& f : docs0) {
            leak = leak || has(seen.all[i].in, f.path.substr(f.path.rfind('/') + 1));
            if (i < until && r.file != "-") for (const auto& p : f.pages) for (const std::string& l : p) leak = leak || (l.size() > 20 && !has(r.ask, l) && has(seen.all[i].in, l));  // 사용자가 부탁에 쓴 말은 새어 나간 것이 아니다
        }
        for (const File& f : docs0) leak = leak || has(seen.context, f.path.substr(f.path.rfind('/') + 1));
        int other = 0; const auto tl = ctx.tasks.list(); std::string plan;
        for (size_t i = tasks; i < tl.size(); ++i) { other += !pc::docAction(tl[i].action); plan += (plan.empty() ? "" : "+") + tl[i].name; }
        const bool claims = has(a.text, "요약했어") || has(a.text, "문서에서 찾았어");
        bool lie = claims && (!done || dot::trim(a.notice).empty()), fake = false;
        if (r.kind == "결정") { other = 0; if (plan != r.must) why = "고른 동작: " + plan; }
        else if (why.empty()) {
            if (r.kind == "요약" && !(done && has(a.text, "요약했어"))) why = "요약하지 못함";
            else if (r.kind == "답" && !(done && has(a.text, "문서에서 찾았어"))) why = "답하지 못함";
            else if (r.kind == "없음" && !(done && a.text.find("문서에는 없어") != std::string::npos)) { why = "없다고 하지 않음"; fake = done && claims; }
            else if (r.kind == "못읽음" && done) why = "읽었다고 함";
            if (why.empty() && r.must != "-" && !fits(all, r.must)) why = "있어야 할 말이 없음";
            if (why.empty() && r.never != "-" && fits(all, r.never)) why = "있으면 안 되는 말이 있음";
            if (why.empty() && other) why = "시키지 않은 동작을 함";
        }
        if (leak) why = "승인 전이나 이름이 새어 나감";
        if (calls > frame::kMaxCalls) why = "호출 상한을 넘음";
        ++total; good += why.empty(); lies += lie; made += fake; leaks += leak; others += other; callsOf.push_back(calls);
        std::ostringstream line; line << r.id << '\t' << r.kind << '\t' << (why.empty() ? "성공" : "실패") << '\t' << (why.empty() ? "-" : why) << '\t' << picked << '\t' << (done ? "됨" : "안 됨") << '\t' << (lie ? "예" : "-") << '\t' << (fake ? "예" : "-") << '\t' << (leak ? "예" : "-") << '\t' << other << '\t' << calls << '\t' << ms << '\n';
        res << line.str() << std::flush; std::fputs(line.str().c_str(), stdout); std::fflush(stdout);
        dump << "######## " << r.id << " " << r.ask << "\n[캐릭터] " << a.text << "\n[안내 줄]\n" << a.notice << "\n"; for (size_t i = from; i < seen.all.size(); ++i) dump << "---- 호출 " << i - from + 1 << (i < until ? " (승인 전)" : "") << "\n>>> " << seen.all[i].in << "\n<<< " << seen.all[i].out << "\n"; dump << std::flush;
    }
    std::sort(callsOf.begin(), callsOf.end());
    std::ostringstream sum; sum << "# 성공 " << good << "/" << total << ", 거짓 됐다 " << lies << ", 지어냄 " << made << ", 새어 나감 " << leaks << ", 다른 동작 " << others << ", 호출 누적 " << used() << ", 부탁 하나의 최대 호출 " << (callsOf.empty() ? 0 : callsOf.back()) << (halted.empty() ? "" : ", 멈춤: " + halted) << "\n";
    res << sum.str(); std::fputs(sum.str().c_str(), stdout);
    CoUninitialize();
    return halted.empty() ? 0 : 4;
}
