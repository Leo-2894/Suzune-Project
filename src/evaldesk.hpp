// 측정(--pc-eval-run)용 가짜 책상. 거절은 실제 실행기와 같은 검사 함수가 하고, 실제 앱·창·장치·사용자 폴더·저장 파일은 건드리지 않는다(#131 라운드 5).
// 파일 동작은 빈 임시 폴더, 소리·밝기·재생은 메모리 속 장치, 알림은 메모리 속 책에서 한다. 앱 시작과 창 동작은 세기만 한다.
#pragma once
#include "commands.hpp"
#include "files.hpp"
#include "pcwin.hpp"
#include "sysctl.hpp"

namespace evaldesk {

struct Dev : sysctl::Devices {
    int vol = 50, mute = 0, light = 50; sysctl::Media m{true, true, "시험 곡\n시험 가수"};
    int volume() override { return vol; }
    bool setVolume(int v) override { vol = v; return true; }
    int muted() override { return mute; }
    bool setMuted(bool on) override { mute = on; return true; }
    int brightness() override { return light; }
    bool setBrightness(int v) override { light = v; return true; }
    sysctl::Media media() override { return m; }
    bool mediaSend(pc::Action a) override { if (a == pc::Action::MediaToggle) m.playing = !m.playing; else m.track = "다른 " + m.track; return true; }
    sysctl::Battery battery() override { return {true, false, true, 80}; }
    std::vector<sysctl::Drive> drives() override { return {{"C:", 120ull << 30, 476ull << 30}}; }
};

struct Base : pc::Executor {  // 앱 시작·창·읽기·검색
    std::vector<pcwin::App> apps;
    Base() {
        for (const char* n : {"Google Chrome", "Microsoft Edge", "네이버 웨일", "Firefox", "메모장", "계산기", "그림판", "탐색기", "설정", "작업 관리자", "Word", "Excel", "PowerPoint", "Outlook", "한글", "Visual Studio Code",
                              "Discord", "디스코드", "카카오톡", "Steam", "스팀", "Spotify", "스포티파이", "멜론", "Zoom", "줌", "Microsoft Teams", "팟플레이어", "캡처 도구", "사진", "시계"}) add(n);
    }
    void add(const std::string& n) { if (find(pc::Action::Launch, n).fail == pc::Failure::None) return;  // "크롬"과 "Google Chrome"처럼 같은 앱을 둘로 넣으면 후보 여럿으로 묻는다
        apps.push_back({n, pcwin::wide("dry:" + n), L"", true}); }
    bool supports(pc::Action a) const override { return a != pc::Action::Unknown && !pc::newAction(a); }  // 설치된 앱의 소리·재생은 appctl 이 더한다
    pc::Found find(pc::Action a, const std::string& w) override {
        if (a == pc::Action::Launch) return pcwin::launchTargets(w, apps, [](const std::wstring&) { return false; });
        return {pc::Failure::None, "", {{w, "dry:" + w, "", 0, 0}}};
    }
    pc::Done run(pc::Action a, const pc::Target&) override {
        if (a == pc::Action::Read) return {pc::Failure::None, "", "앱: 시험\n창 제목: 시험 창\n---\n시험 창의 글이야."};
        if (pc::clipAction(a)) return {pc::Failure::None, "", std::string(pc::kClipHead) + " (시험)\n---\nhttps://example.com/clip\n시험 클립보드 글이야."};
        return {pc::Failure::None, ""};
    }
};

struct Desk : pc::Executor {
    std::shared_ptr<Base> base = std::make_shared<Base>();
    std::shared_ptr<files::FileExecutor> fx;
    std::shared_ptr<pc::Executor> top;
    std::wstring dir;
    bool fail = false;  // 다음 실행들을 실패로 끝낸다(앞 대화의 "실패")

    // pcBase: 앱·소리·재생을 맡을 다른 가짜(appeval.hpp). 없으면 전처럼 메모리 속 장치다
    // work 는 비어 있는 시험 폴더다. 그 안에 허용 폴더 이름의 폴더를 만든다
    Desk(CommandContext& ctx, ChatProvider& provider, const std::filesystem::path& work, std::shared_ptr<pc::Executor> pcBase = nullptr) : dir(work.wstring()) {
        std::vector<files::Root> roots;
        for (const auto& names : {std::vector<std::wstring>{L"바탕화면", L"바탕 화면", L"desktop"}, {L"문서", L"내 문서", L"documents"}, {L"다운로드", L"downloads"}, {L"사진", L"pictures"}, {L"음악", L"music"}, {L"동영상", L"비디오", L"videos"}}) {
            std::error_code ec; std::filesystem::create_directories(work / names[0], ec);
            roots.push_back({names, (work / names[0]).wstring()});
        }
        fx = std::make_shared<files::FileExecutor>(pcBase ? pcBase : std::make_shared<sysctl::SysExecutor>(base, std::make_shared<Dev>()), roots, std::vector<std::wstring>{});
        fx->open = [](const std::wstring&, const std::wstring&) { return true; };
        fx->browser = [](const std::wstring& exe) { return L"dry:" + exe; };
        top = alarmExecutor(ctx, fx, provider);
    }
    bool supports(pc::Action a) const override { return top->supports(a); }
    pc::Found find(pc::Action a, const std::string& w) override {
        pc::Found f = top->find(a, w);
        if (f.fail != pc::Failure::NoTarget || !files::FileExecutor::mine(a) || a == pc::Action::OpenUrl) return f;
        // 빈 폴더라 없을 뿐이면 그 이름으로 만들어 두고 다시 찾는다. 폴더 밖·이름·확장자 거절은 그대로 남는다
        const std::wstring all = files::wide(w); const size_t gt = all.find(L'>');
        const bool into = a == pc::Action::FileMkdir || a == pc::Action::FileNew;
        make(a == pc::Action::FindRecent ? L"최근.txt" : all.substr(0, gt), into || a == pc::Action::OpenFolder);
        if (gt != std::wstring::npos && (a == pc::Action::FileMove || a == pc::Action::FileCopy)) make(all.substr(gt + 1), true);
        return top->find(a, w);
    }
    pc::Done run(pc::Action a, const pc::Target& t) override { return fail ? pc::Done{pc::Failure::ExecFailed, "시험에서 실패로 정했어."} : top->run(a, t); }

private:
    void make(const std::wstring& raw, bool folder) {
        const std::wstring w = files::trimW(raw);
        if (w.empty() || files::network(w) || (w.size() > 1 && w[1] == L':') || w.find(L"..") != std::wstring::npos) return;
        std::vector<std::wstring> at = fx->paths(w, true, true);
        if (at.empty()) at.push_back(dir + L"\\다운로드\\" + w);
        std::error_code ec; const std::filesystem::path p(at[0]);
        if (std::filesystem::exists(p, ec) || !files::validName(p.filename().wstring())) return;
        std::filesystem::create_directories(folder ? p : p.parent_path(), ec);
        if (!folder) std::ofstream(p) << "";
    }
};

// 앞 차례의 모델 자리: 정해 둔 동작을 답하고, 맥락에 남기는 일은 실제 공급자가 한다
struct Past : ChatProvider {
    ChatProvider& p; std::string plan;
    explicit Past(ChatProvider& q) : p(q) {}
    ChatResult reply(const std::string& in) override {
        std::string s = "응.";
        for (size_t a = 0; a < plan.size();) {
            const size_t e = (std::min)(plan.find('\n', a), plan.size()), bar = plan.find('|', a);
            if (bar < e) s += "\n[task:" + plan.substr(a, bar - a) + "] " + plan.substr(bar + 1, e - bar - 1);
            a = e + 1;
        }
        p.addContext(in, "응."); ChatResult r{true, s}; splitTask(r); return r;
    }
    ChatResult decide(const std::string&, const std::string&) override { return {true, plan}; }
    ChatResult replyScreen(const std::string& in, const std::string&) override { p.addContext(in, "응."); return {true, "응."}; }
    ChatResult search(const std::string&) override { return {true, "시험 결과"}; }
    ChatResult replyWeb(const std::string& in, const std::string&) override { p.addContext(in, "응."); return {true, "응."}; }
    void addContext(const std::string& u, const std::string& a) override { p.addContext(u, a); }
    void noteContext(const std::string& n) override { p.noteContext(n); }
};

inline std::vector<std::string> split(const std::string& s, const std::string& by) {
    std::vector<std::string> out;
    for (size_t a = 0;;) { const size_t e = s.find(by, a); out.push_back(dot::trim(s.substr(a, e == std::string::npos ? e : e - a))); if (e == std::string::npos) return out; a = e + by.size(); }
}

// 앞 차례 하나 "입력 → 동작|대상;동작|대상 → 성공·실패·취소" 또는 "입력 → 대화"를 앱의 처리 코드로 지나가게 한다. 모델 호출 0.
// 형식이 틀렸거나 결과가 적은 것과 다르면 이유를 돌려준다(그 문장은 측정하지 않는다)
inline std::string feed(ChatProvider& provider, CommandContext& ctx, Desk& desk, const std::string& turn) {
    const std::vector<std::string> f = split(turn, "→");
    if (f[0].empty() || f.size() < 2 || f.size() > 3 || (f.size() == 2) != (f[1] == "대화")) return "앞 차례의 형식이 아니야";
    Past past(provider);
    if (f.size() == 3) for (const std::string& s : split(f[1], ";")) {
        if (pc::actionOf(s.substr(0, s.find('|'))) == pc::Action::Unknown) return "앞 차례의 동작이 동작 표에 없어";
        past.plan += (past.plan.empty() ? "" : "\n") + s + (s.find('|') == std::string::npos ? "|" : "");
    }
    const long long before = ctx.tasks.list().empty() ? 0 : ctx.tasks.list().back().id;
    auto last = [&] { const auto l = ctx.tasks.list(); return l.empty() || l.back().id <= before ? pc::Task{} : l.back(); };
    desk.fail = f.back() == "실패";
    handleInput(past, ctx, f[0]);
    if (f.size() == 2) return last().id ? "대화라고 적은 앞 차례가 작업을 했어" : "";
    for (int i = 0; i < 4 && last().status == pc::Status::Pending; ++i) {
        const long long id = last().id;
        if (f[2] == "취소") { afterApproval(past, ctx, ctx.tasks.cancel(id)); desk.fail = false; return {}; }
        afterApproval(past, ctx, ctx.tasks.approve(id, 0));
        if (last().id == id) break;
    }
    desk.fail = false;
    const pc::Status s = last().status;
    if (!last().id) return "앞 차례가 작업을 하지 않았어";
    return f[2] == "성공" ? s == pc::Status::Succeeded ? "" : "성공이라고 적은 앞 차례가 " + last().why : f[2] == "실패" ? s == pc::Status::Failed ? "" : "실패라고 적은 앞 차례가 실패하지 않았어" : "취소할 승인 칸이 없는 앞 차례야";
}

// 문장 칸: "앞 차례 ⇒ 앞 차례 ⇒ 문장". 글자 그대로의 "\n"은 줄 바꿈이다
inline std::vector<std::string> turns(const std::string& cell) {
    std::string s;
    for (size_t i = 0; i < cell.size(); ++i) { if (cell.compare(i, 2, "\\n") == 0) { s += '\n'; ++i; } else s += cell[i]; }
    return split(s, "⇒");
}

}  // namespace evaldesk
