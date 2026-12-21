#pragma once
// 화면 열어 주기의 시험 도구(--open-eval-run, Issue #144 v17). 부탁마다 앱 그대로의 입력 처리(handleInput)를 하고, 고른 길·열 주소·하는 말·모델 호출 수를 적는다.
// 실행기는 가짜라 브라우저·앱·파일을 열지 않고, 저장은 메모리에만 한다. 넘긴 부탁의 웹 검색과 자료 답은 부르지 않고 센다. 쓰는 법: tools/open-eval/README.md
#include <chrono>
#include "commands.hpp"
#include "evaldesk.hpp"

namespace placeeval {

struct Shut : evaldesk::Base {  // 연 주소를 적기만 한다. 앱은 흔한 이름만 있고 창·파일·폴더는 없다
    std::vector<std::string> opened;
    pc::Found find(pc::Action a, const std::string& w) override {
        if (a == pc::Action::OpenUrl) { const std::string u = files::normalUrl(pc::urlOf(w)); return u.empty() ? pc::Found{pc::Failure::Unsupported, "http·https 주소만 열어.", {}} : pc::Found{pc::Failure::None, "", {{u, u, "", 0, 0}}}; }
        if (pc::windowAction(a) || files::FileExecutor::mine(a)) return {pc::Failure::NoTarget, "그런 대상을 찾지 못했어.", {}};
        return Base::find(a, w);
    }
    pc::Done run(pc::Action a, const pc::Target& t) override { if (a == pc::Action::OpenUrl) opened.push_back(t.path); return Base::run(a, t); }
};
struct Watch : ChatProvider {  // 호출을 센다. 지어낸 답이 있으면 모델을 부르지 않는다
    ChatProvider* real; int calls = 0; bool fake = false; std::string split, answer; std::vector<std::string> sources;
    explicit Watch(ChatProvider* p) : real(p) {}
    ChatResult none() { ++calls; return {true, "(시험에서는 부르지 않음)"}; }
    ChatResult reply(const std::string&) override { return none(); }
    ChatResult replyWeb(const std::string&, const std::string&) override { return none(); }
    ChatResult replyScreen(const std::string&, const std::string&) override { return none(); }
    ChatResult search(const std::string&) override { return none(); }
    ChatResult decide(const std::string& n, const std::string& i) override { ++calls; if (fake) return {true, n == places::splitNote() ? split : std::string("none|시험의 지어낸 답")}; return real ? real->decide(n, i) : ChatResult{false, "연결 없음"}; }
    ChatResult find(const std::string& n, const std::string& i) override { ++calls; if (fake) { ChatResult r{true, answer}; r.sources = sources; return r; } return real ? real->find(n, i) : ChatResult{false, "연결 없음"}; }
};
inline std::string lines(std::string s) { for (size_t p; (p = s.find("\\n")) != std::string::npos;) s.replace(p, 2, "\n"); return s; }
inline std::string cell(std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; }

struct Done { std::string rows; int asked = 0, opened = 0, held = 0, skipped = 0, calls = 0; };
// 한 줄 = 번호<TAB>부탁[<TAB>지어낸 나누기 답<TAB>지어낸 찾기 답<TAB>지어낸 검색 결과 주소들(빈칸으로 나눔)]. 답 속의 줄바꿈은 \n 으로 적는다.
// 이어진 줄의 번호가 같으면 한 앱에서 이어서 한다. 부탁 자리의 [승인], [승인 2], [취소]는 바로 앞의 승인 칸에 답한다
inline Done run(ChatProvider* real, const std::string& input, int budget, const std::function<bool(const std::string&)>& inner) {
    Done d; d.rows = "번호\t부탁\t길\t연 주소\t승인하면 열거나 저장할 주소\t하는 말\t모델 호출\tms\t웹 검색 답\n";
    std::string now; std::unique_ptr<CommandContext> ctx; std::shared_ptr<Shut> desk; long long gate = 0;
    std::istringstream in(input); std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto f = places::split(line, "\t");
        if (line.empty() || line[0] == '#' || f.size() < 2) continue;
        if (!ctx || f[0] != now) {
            now = f[0]; gate = 0; ctx = std::make_unique<CommandContext>(); desk = std::make_shared<Shut>();
            ctx->tasks.use(desk); ctx->dub.on = false;
            ctx->placePc = std::make_shared<CommandContext::PlacePc>(CommandContext::PlacePc{inner});
            ctx->bundlePc = std::make_shared<CommandContext::BundlePc>();
        }
        Watch w(real); w.fake = f.size() > 2;
        if (w.fake) { w.split = lines(f[2]); if (f.size() > 3) w.answer = lines(f[3]); if (f.size() > 4) w.sources = bundles::words(f[4]); }
        else if (d.calls + 2 > budget) { ++d.skipped; d.rows += f[0] + "\t" + cell(f[1]) + "\t예산이 모자라 하지 않음\n"; continue; }
        const size_t before = desk->opened.size();
        ctx->placeWay = places::Choice::Pass; ctx->placeLook.clear();
        const auto t0 = std::chrono::steady_clock::now();
        ChatResult r;
        if (f[1].rfind("[승인", 0) == 0) r = afterApproval(w, *ctx, ctx->tasks.approve(gate, f[1].size() > 9 ? static_cast<size_t>(f[1][8] - '1') : 0));
        else if (f[1] == "[취소]") r = afterApproval(w, *ctx, ctx->tasks.cancel(gate));
        else r = handleInput(w, *ctx, f[1], VoiceNote{});
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        std::string held; gate = 0;
        for (const pc::Task& t : ctx->tasks.list()) if (t.status == pc::Status::Pending) { gate = t.id; for (const auto& c : t.choices) held += (held.empty() ? "" : ", ") + (c.path.empty() ? c.label : c.path); }
        std::string url; for (size_t i = before; i < desk->opened.size(); ++i) url += (url.empty() ? "" : " ") + desk->opened[i];
        ++d.asked; d.opened += !url.empty(); d.held += gate != 0; if (!w.fake) d.calls += w.calls;
        d.rows += f[0] + "\t" + cell(f[1]) + "\t" + places::wayName(ctx->placeWay) + "\t" + (url.empty() ? "-" : url) + "\t" + (held.empty() ? "-" : cell(held)) + "\t" + cell(r.text) + "\t" + std::to_string(w.calls) + "\t" + std::to_string(ms) + "\t" + (ctx->placeLook.empty() ? "-" : cell(ctx->placeLook)) + "\n";
    }
    return d;
}
}  // namespace placeeval
