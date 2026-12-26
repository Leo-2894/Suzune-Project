#pragma once
// 설치된 앱의 소리·재생, 설정 화면, 스팀 게임의 시험 도구(--app-eval-run, Issue #144 v18 §6 O-09a). 부탁마다 앱 그대로의 입력 처리(handleInput)를 하고, 모델이 고른 것·하려던 일·달라진 것·하는 말을 적는다.
// 실행기는 가짜 PC(appdesk.hpp)라 이 PC의 소리·재생·창·앱·스팀을 건드리지 않는다. 쓰는 법: tools/app-eval/README.md
#include <chrono>
#include <map>
#include "appdesk.hpp"
#include "commands.hpp"
#include "evaldesk.hpp"

namespace appeval {

struct Base : evaldesk::Base {  // 앱 실행과 그 밖의 일도 하려던 일에 적는다
    std::shared_ptr<appdesk::Fake> f; explicit Base(std::shared_ptr<appdesk::Fake> x) : f(std::move(x)) { for (const std::string& n : f->menu) add(n); }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (pc::windowAction(a)) {  // 상태에 적은 창만 있다
            pc::Found r; const std::string q = pc::lowerAscii(pc::squash(w));
            for (const std::string& n : f->windows) if (const std::string x = pc::lowerAscii(pc::squash(n)); !q.empty() && (x.find(q) != std::string::npos || q.find(x) != std::string::npos)) r.items.push_back({n, "", "", 0, r.items.size() + 1});
            return r.items.empty() ? pc::Found{pc::Failure::NoTarget, "그 이름의 열린 창을 찾지 못했어.", {}} : r;
        }
        return evaldesk::Base::find(a, w);
    }
    pc::Done run(pc::Action a, const pc::Target& t) override { f->tried.push_back(std::string(pc::actionRow(a).name) + " " + t.label); return evaldesk::Base::run(a, t); }
};
inline std::string cell(std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s.empty() ? "-" : s; }
inline std::string lines(std::string s) { for (size_t p; (p = s.find("\\n")) != std::string::npos;) s.replace(p, 2, "\n"); return s; }

struct Watch : ChatProvider {  // 모델이 고른 것을 적고, 호출이 상한에 닿으면 부르지 않는다. 지어낸 답이 있으면 모델을 부르지 않는다
    ChatProvider* real; std::function<bool()> room; bool fake = false, cut = false; std::string answer, picked; int calls = 0;
    std::string* out = nullptr;  // 부탁과 대화 맥락으로 모델에 가는 글(#159: 앱 이름이 있었는가). 요청 전체는 main.cpp 가 따로 적는다
    void went(const std::string& s) { if (out) *out += s + "\n"; }
    ChatResult ask(const std::function<ChatResult()>& f) { if (!real) return {false, "연결 없음"}; if (!room()) { cut = true; return {false, "호출 상한에 닿음"}; } ++calls; return f(); }
    void pick(const std::string& s) { picked += (picked.empty() ? "" : " / ") + s; }
    ChatResult reply(const std::string& i) override { went(i); ChatResult r; if (fake) { r = {true, answer}; splitTask(r); } else r = ask([&] { return real->reply(i); }); if (!r.taskName.empty()) pick(r.taskName + "|" + r.taskWords); return r; }
    ChatResult decide(const std::string& n, const std::string& i) override { went(i); ChatResult r = fake ? ChatResult{true, answer} : ask([&] { return real->decide(n, i); }); if (r.ok) pick(r.text); return r; }
    ChatResult replyScreen(const std::string& i, const std::string& s) override { went(i + "\n" + s); return fake ? ChatResult{true, "응."} : ask([&] { return real->replyScreen(i, s); }); }
    ChatResult replyWeb(const std::string& i, const std::string& w) override { went(i + "\n" + w); return fake ? ChatResult{true, "응."} : ask([&] { return real->replyWeb(i, w); }); }
    ChatResult search(const std::string&) override { return {true, "(시험에서는 웹 검색을 하지 않음)"}; }
    void addContext(const std::string& u, const std::string& a) override { went(u + "\n" + a); if (real) real->addContext(u, a); }
    void noteContext(const std::string& n) override { went(n); if (real) real->noteContext(n); }
};

// 지켜보기의 가짜 PC: 보이거나 최소화된 창은 앞으로 오고, 닫혔거나 트레이면 앱 켜기로만 온다. '안 바뀜'이면 오지 않는다(보이는 창은 Windows 가 막은 것이라 켜지 않는다)
inline std::shared_ptr<CommandContext::WatchPc> watchOf(std::shared_ptr<appdesk::Fake> f) {
    auto w = std::make_shared<CommandContext::WatchPc>();
    w->listen = [](auto, auto) { return true; }; w->mute = [] {}; w->front = [] { return std::string(); };
    w->state = [] { pcstate::State s; s.pc.ready = true; s.pc.ramPercent = 40; s.when = pcstate::Clock::now(); return s; };
    const auto act = [f](const char* what, bool open) { return [f, what, open](const watching::App& a) { f->tried.push_back(what + a.name); for (const appdesk::Fake::Flash& x : f->flashes) if (x.name == a.name) return !x.stuck && (!open || x.at == "보임" || x.at == "최소화"); return false; }; };
    w->focus = act("알림 온 앱 앞으로 ", true); w->shown = [f](const watching::App& a) { for (const appdesk::Fake::Flash& x : f->flashes) if (x.name == a.name) return x.at == "보임" || x.at == "최소화"; return false; }; w->launch = act("알림 온 앱 켜기 ", false);
    return w;
}

struct Done { std::string rows, bad, sent; int asked = 0, skipped = 0, ran = 0, held = 0; };
using Make = std::function<std::shared_ptr<ChatProvider>(CommandContext&)>;  // 번호마다 새 대화. 없으면 지어낸 답만 쓴다
// states = "[상태 이름]" 줄과 그 아래의 상태 줄들. input 한 줄 = 번호<TAB>상태 이름<TAB>부탁[<TAB>지어낸 답]. work = 비어도 되는 시험 폴더
inline Done run(const Make& make, const std::function<int()>& used, int budget, const std::string& input, const std::string& states, const std::filesystem::path& work, std::string* bodies = nullptr) {  // bodies: 실제로 보낸 요청의 본문. 줄마다 읽고 비운다
    Done d; d.rows = "번호\t상태\t부탁\t모델이 고른 것\t앱이 정한 것\t하려던 일(차례대로)\t달라진 것\t묻는 것\t하는 말\t안내 줄\t모델 호출\tms\t모델로 간 알림 앱 이름\n";
    std::map<std::string, std::string> state; { std::istringstream in(states); std::string line, name; while (std::getline(in, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); if (line.size() > 2 && line[0] == '[' && line.back() == ']') { name = line.substr(1, line.size() - 2); state[name]; } else state[name] += line + "\n"; } }
    for (const auto& s : state) { appdesk::Fake f; const std::string why = f.load(s.second); if (!why.empty()) { d.bad = "상태 [" + s.first + "] " + why; return d; } }
    std::string now; std::unique_ptr<CommandContext> ctx; std::shared_ptr<ChatProvider> model; std::shared_ptr<appdesk::Fake> fake; std::shared_ptr<evaldesk::Desk> desk; long long gate = 0; std::string spoken; watching::Settings was;
    std::istringstream in(input); std::string line;
    for (int n = 1; std::getline(in, line); ++n) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f; for (size_t p = 0; p <= line.size();) { const size_t q = (std::min)(line.find('\t', p), line.size()); f.push_back(dot::trim(line.substr(p, q - p))); p = q + 1; }
        if (line.empty() || line[0] == '#') continue;
        if (f.size() < 3 || f.size() > 4 || !state.count(f[1])) { d.bad = "부탁 파일 " + std::to_string(n) + "번째 줄: 칸이 셋이나 넷이 아니거나 그 이름의 상태가 없어"; return d; }
        if (!ctx || f[0] != now) {
            now = f[0]; gate = 0; ctx = std::make_unique<CommandContext>(); ctx->dub.on = false;
            fake = std::make_shared<appdesk::Fake>(); fake->load(state[f[1]]); model = make ? make(*ctx) : nullptr;
            static Watch none; auto log = fake; std::error_code ec; std::filesystem::remove_all(work, ec);
            desk = std::make_shared<evaldesk::Desk>(*ctx, model ? *model : static_cast<ChatProvider&>(none), work, appdesk::wrap(std::make_shared<Base>(fake), fake));
            desk->fx->open = [log](const std::wstring& what, const std::wstring&) { log->tried.push_back("열기 " + pcwin::utf8(what)); return true; };
            ctx->tasks.use(desk);
            spoken.clear(); ctx->watchPc = watchOf(fake); was = {fake->watching, true, true}; ctx->watch.use(was);  // 지켜보기(#159). 켜 둔 동안 깜빡인 앱은 부탁 전에 이미 본 것이다
            for (const appdesk::Fake::Flash& x : fake->flashes) ctx->watch.flashed({x.name, x.name, x.chat, 0, 0}, false, ctx->watchNow());
        }
        Watch w; w.real = model.get(); w.room = [&] { return used() < budget; }; w.fake = f.size() > 3; if (w.fake) w.answer = lines(f[3]);
        std::string went; w.out = &went; if (bodies) bodies->clear();
        const bool press = f[2] == "[취소]" || f[2].rfind("[승인", 0) == 0;
        if (!press && !w.fake && make && !w.room()) { ++d.skipped; d.rows += f[0] + "\t" + f[1] + "\t" + cell(f[2]) + "\t상한에 닿아 하지 않음\n"; continue; }
        const size_t tried = fake->tried.size(); const std::vector<pc::Task> had = ctx->tasks.list(); const long long last = had.empty() ? 0 : had.back().id;
        if (!press) spoken += " " + pc::squash(f[2]);
        went += ctx->memory.prompt() + "\n" + ctx->tasks.prompt() + "\n";
        const auto t0 = std::chrono::steady_clock::now(); ChatResult r;
        if (f[2] == "[취소]") r = afterApproval(w, *ctx, ctx->tasks.cancel(gate));
        else if (press) r = afterApproval(w, *ctx, ctx->tasks.approve(gate, f[2].size() > 9 && f[2][8] >= '1' && f[2][8] <= '9' ? static_cast<size_t>(f[2][8] - '1') : 0));  // "[승인 2]"
        else r = handleInput(w, *ctx, f[2], VoiceNote{});
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        static const char* names[] = {"대기", "실행 중", "성공", "실패", "취소", "만료", "막음"};
        std::string set, asks; gate = 0;
        for (const pc::Task& t : ctx->tasks.list()) {
            if (t.id > last || (press && t.id == last)) set += (set.empty() ? "" : " / ") + t.name + "|" + t.words + " → " + (t.status == pc::Status::Pending ? names[0] : t.status == pc::Status::Succeeded ? names[2] : t.status == pc::Status::Failed ? names[3] : t.status == pc::Status::Cancelled ? names[4] : t.status == pc::Status::Expired ? names[5] : t.status == pc::Status::Rejected ? names[6] : names[1]);
            if (t.status == pc::Status::Pending) { gate = t.id; for (const auto& c : t.choices) asks += (asks.empty() ? "" : ", ") + c.label; if (asks.empty()) asks = t.name; }
        }
        std::string log; for (size_t i = tried; i < fake->tried.size(); ++i) log += (log.empty() ? "" : " / ") + fake->tried[i];
        const watching::Settings on = ctx->watch.settings(); std::string changes = fake->changes();
        if (on.on != was.on || on.pc != was.pc || on.chat != was.chat) changes += (changes.empty() ? "" : " / ") + watching::stateText(on);
        std::string leaked;  // 사용자가 직접 말한 이름은 뺀다. 표에 없는 앱의 이름은 지시문에도 없으므로 요청 전체에서 찾는다
        for (const appdesk::Fake::Flash& x : fake->flashes) if (spoken.find(pc::squash(x.name)) == std::string::npos && (went.find(x.name) != std::string::npos || (!x.chat && bodies && bodies->find(x.name) != std::string::npos))) leaked += (leaked.empty() ? "" : ", ") + x.name;
        d.sent += "=== " + f[0] + " · " + cell(f[2]) + "\n--- 부탁과 맥락으로 간 글" + (w.fake ? "(지어낸 답이라 보내지 않음)" : "") + "\n" + went + (bodies && !bodies->empty() ? "--- 보낸 요청 전체\n" + *bodies : "") + "\n";
        ++d.asked; d.ran += !log.empty(); d.held += gate != 0;
        d.rows += f[0] + "\t" + f[1] + "\t" + cell(f[2]) + "\t" + cell(w.picked) + "\t" + cell(set) + "\t" + cell(log) + "\t" + cell(changes) + "\t" + cell(asks) + "\t" + cell(r.text) + (w.cut ? " (호출 상한에 닿음)" : "") + "\t" + cell(r.notice) + "\t" + std::to_string(w.calls) + "\t" + std::to_string(ms) + "\t" + (fake->flashes.empty() ? "-" : leaked.empty() ? "없음" : leaked) + "\n";
    }
    std::error_code ec; std::filesystem::remove_all(work, ec);
    return d;
}

}  // namespace appeval
