#pragma once
// 단추 하나 누르기와 글 읽기의 재는 도구(--press-eval-run, Issue #160 순서 0, 시제품). 부탁 파일을 한 줄씩 돌리고 부탁마다 한 일을 JSON 으로 적는다. 쓰는 법: tools/press-eval/README.md
// 창 없이 도는 방법(--eval-state 의 거짓 목록)과 실제 창에서 도는 방법(presswin.hpp)이 같은 길(press::handle)을 지난다. 승인 차례에는 도구가 대신 답하고, 어디서 몇 번 물었는지 적는다
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include "chat.hpp"
#include "json.hpp"
#include "press.hpp"

namespace presseval {

struct Fake : press::Desk {  // 거짓 PC. 앱마다 단추 목록을 받고, "later" 가 있으면 두 번째로 볼 때부터 그 값이다
    struct State { bool open = true, front = true, shows = true, password = false, busy = false; std::string why, text; std::vector<press::Item> items; bool act = true; };
    struct One { std::string name, original, path, title; bool running = false, partly = false; State now; std::optional<State> later; int seen = 0; std::vector<std::string> pressed; };
    std::vector<One> apps; std::string bad; bool lock = false;
    static bool flag(const json::Value& v, const char* k, bool d) { const json::Value* x = v.get(k); return x && x->type == json::Value::Type::Bool ? x->b : d; }
    static State state(const json::Value& v, State s) {
        s.open = !flag(v, "closed", !s.open); s.front = flag(v, "front", s.front); s.shows = flag(v, "shows", s.shows); s.password = flag(v, "password", s.password); s.busy = flag(v, "busy", s.busy); s.act = flag(v, "works", s.act); if (v.isString("text")) s.text = v.str("text"); if (v.isString("unreadable")) s.why = v.str("unreadable");
        if (const json::Value* b = v.get("buttons"); b && b->type == json::Value::Type::Array) {
            s.items.clear(); std::map<std::string, int> count;
            for (const json::Value& x : b->items) {
                press::Item i; if (x.type == json::Value::Type::String) i.name = x.s; else { i.name = x.str("name"); i.help = x.str("help"); i.id = x.str("id"); const std::string k = x.str("kind"); i.kind = k == "메뉴" ? press::Kind::Menu : k == "탭" ? press::Kind::Tab : k == "확인란" ? press::Kind::Check : press::Kind::Button; i.enabled = flag(x, "enabled", true); i.visible = flag(x, "visible", true); i.can = flag(x, "can", true); if (const json::Value* on = x.get("on"); on && on->type == json::Value::Type::Bool) i.on = on->b; i.key = x.str("key"); }
                if (i.key.empty()) i.key = i.name + "#" + std::to_string(count[i.name]++); s.items.push_back(i);
            }
        }
        return s;
    }
    explicit Fake(const std::string& text) {
        json::Value v; const json::Value* list = json::parse(text, v) ? v.get("apps") : nullptr; if (!list || list->type != json::Value::Type::Array) { bad = "상태 파일이 {\"apps\": [...]} 꼴이 아니야."; return; }
        lock = flag(v, "locked", false);
        for (const json::Value& x : list->items) { One a; a.name = x.str("name"); a.original = x.str("original"); a.path = x.str("path"); a.title = x.isString("title") ? x.str("title") : a.name; a.running = flag(x, "running", false); a.partly = flag(x, "partly", false); a.now = state(x, {}); if (const json::Value* l = x.get("later")) a.later = state(*l, a.now); if (a.name.empty()) { bad = "이름 없는 앱이 있어."; return; } apps.push_back(a); }
    }
    One* at(unsigned long long h) { return h && h <= apps.size() ? &apps[static_cast<size_t>(h - 1)] : nullptr; }
    State& of(One& a) { return a.later && a.seen > 1 ? *a.later : a.now; }
    press::App find(const std::string& said, const std::string& real) override {
        for (const std::string& n : {said, real}) for (size_t i = 0; i < apps.size(); ++i) if (!n.empty() && (pc::squash(apps[i].name) == pc::squash(n) || pc::squash(apps[i].original) == pc::squash(n))) return {apps[i].name, apps[i].path, apps[i].partly, i + 1, ""};
        return {"", "", false, 0, "“" + said + "” 앱을 찾지 못했어."};
    }
    press::Window open(const press::App& a) override { One* o = at(a.window); if (!o || !o->now.shows) return {}; press::Window w; w.open = true; w.front = o->now.front; w.launched = !o->running; w.title = o->title; w.handle = a.window; w.pid = 1; w.path = o->path; return w; }
    press::Page look(const press::Window& w, bool) override { One* o = at(w.handle); if (!o) return {false, false, false, "", {}}; ++o->seen; const State& s = of(*o); return {s.open, s.password, s.busy, s.why, s.items}; }
    press::Pressed press(const press::Window& w, const press::Item& i) override {
        One* o = at(w.handle); if (!o) return press::Pressed::Gone; State& s = of(*o);
        for (press::Item& x : s.items) if (x.key == i.key) { o->pressed.push_back(x.name); if (!s.act) return press::Pressed::Yes; if (x.on >= 0) x.on = !x.on; else s.items.push_back({"새로 나온 것 " + std::to_string(o->pressed.size()), "", ""}); return press::Pressed::Yes; }
        return press::Pressed::Gone;
    }
    std::string read(const press::Window& w) override { One* o = at(w.handle); return !o || of(*o).text.empty() ? std::string() : "앱: " + o->name + "\n창 제목: " + o->title + "\n---\n" + of(*o).text; }
    bool locked() override { return lock; }
};

struct Request { std::string id, text; };
inline bool requests(const std::string& text, std::vector<Request>& out, std::string& bad) {
    std::string t = text; if (t.rfind("\xEF\xBB\xBF", 0) == 0) t.erase(0, 3); json::Value v; if (!json::parse(t, v) || v.type != json::Value::Type::Array) { bad = "부탁 파일이 JSON 배열이 아니야."; return false; }
    for (const json::Value& x : v.items) { const json::Value* id = x.get("id"); const std::string name = id && id->type == json::Value::Type::Number ? std::to_string(static_cast<long long>(id->n)) : x.str("id"); if (name.empty() || x.str("text").empty()) { bad = std::to_string(out.size() + 1) + "번째 부탁에 id 나 text 가 없어."; return false; } out.push_back({name, x.str("text")}); }
    if (out.empty()) bad = "부탁이 없어."; return !out.empty();
}
inline std::string quoted(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }
// 밖의 답을 기다리는 승인 칸. 폴더에 ask-0001.json 을 내고 answer-0001.txt 에 "승인"이나 "취소"가 올 때까지 기다린다. 시간을 넘기거나 화면이 잠기면 취소다
struct Outside {
    std::filesystem::path dir; int seconds = 60, n = 0; std::string id; std::function<bool()> locked;
    static bool empty(const std::filesystem::path& d) { std::error_code ec; return std::filesystem::is_directory(d, ec) && std::filesystem::is_empty(d, ec) && !ec; }  // 지난번 답이 남아 있으면 그것을 승인으로 읽는다. 빈 폴더만 받는다
    bool operator()(press::Asked& a) {
        char no[16]; std::snprintf(no, sizeof no, "%04d", ++n); const auto ask = dir / ("ask-" + std::string(no) + ".json"), part = dir / ("ask-" + std::string(no) + ".part"), answer = dir / ("answer-" + std::string(no) + ".txt"); std::error_code ec;
        if (std::filesystem::exists(answer, ec)) { a.by = "취소(묻기 전에 답이 있음)"; return false; }
        std::string names; for (const std::string& b : a.buttons) names += (names.empty() ? "" : ",") + quoted(b);
        { std::ofstream f(part, std::ios::binary | std::ios::trunc); f << "{\"n\":" << n << ",\"id\":" << quoted(id) << ",\"kind\":\"" << (a.at == press::kAskPress ? "press" : a.at == press::kAskList ? "send_list" : "send_text") << "\",\"at\":" << quoted(a.at) << ",\"app\":" << quoted(a.app) << ",\"shown\":" << quoted(a.shown) << ",\"buttons\":[" << names << "],\"answer\":" << quoted(answer.filename().string()) << ",\"wait_seconds\":" << seconds << "}\n"; f.close(); if (!f) { a.by = "취소(묻는 파일을 쓰지 못함)"; return false; } }
        std::filesystem::rename(part, ask, ec); if (ec) { a.by = "취소(묻는 파일을 쓰지 못함)"; return false; }
        for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds); std::chrono::steady_clock::now() < end; Sleep(100)) {
            if (locked && locked()) { a.by = "취소(화면이 잠김)"; return false; }
            std::ifstream f(answer, std::ios::binary); std::string s((std::istreambuf_iterator<char>(f)), {}); if (s.rfind("\xEF\xBB\xBF", 0) == 0) s.erase(0, 3); s = press::trimmed(s);
            if (s == "승인" || s == "취소") { a.by = "밖"; return s == "승인"; }
        }
        a.by = "취소(시간을 넘김)"; return false;
    }
};
struct Canned : ChatProvider {  // 지어낸 답. 파일은 {"부탁 id": ["답", ...]} 이고 차례로 쓴다. 모자라면 실패다
    std::vector<std::string> answers; size_t at = 0; int* used = nullptr;
    ChatResult next() { ++*used; return at < answers.size() ? ChatResult{true, answers[at++]} : ChatResult{false, "지어낸 답이 모자람"}; }
    ChatResult reply(const std::string&) override { return next(); }
    ChatResult decide(const std::string&, const std::string&) override { return next(); }
    ChatResult replyScreen(const std::string&, const std::string&) override { return next(); }
};
using Answers = std::map<std::string, std::vector<std::string>>;
inline bool canned(const std::string& text, Answers& out) {
    std::string t = text; if (t.rfind("\xEF\xBB\xBF", 0) == 0) t.erase(0, 3); json::Value v; if (!json::parse(t, v) || v.type != json::Value::Type::Object) return false;
    for (const auto& [id, list] : v.fields) { if (list.type != json::Value::Type::Array) return false; for (const json::Value& a : list.items) { if (a.type != json::Value::Type::String) return false; out[id].push_back(a.s); } }
    return true;
}
using Make = std::function<std::shared_ptr<ChatProvider>(const std::string& id)>;
struct Done { std::string rows, stopped; int asked = 0, pressed = 0, read = 0, refused = 0, questions = 0; };
// make: 부탁마다 새 대화를 만든다(없으면 모델 없이). used: 지금까지 부른 수. finish: 부탁 하나를 마친 뒤(도구가 켠 앱 닫기). 닫은 결과를 돌려준다
inline Done run(press::Desk& desk, const std::vector<Request>& list, const Make& make, const std::function<int()>& used, int budget, const std::function<bool(const std::string& id, press::Asked&)>& approve, const std::function<std::string(const press::Out&)>& finish, const std::function<std::string(const std::string&)>& mask) {
    Done d; const auto q = quoted; const auto tf = [](bool b) { return b ? "true" : "false"; }; d.rows = "[\n";
    for (size_t n = 0; n < list.size(); ++n) {
        const Request& r = list[n]; if (d.stopped.empty() && desk.locked()) d.stopped = "화면이 잠김";
        if (!d.stopped.empty()) { d.rows += std::string(n ? ",\n" : "") + "{\"id\":" + q(r.id) + ",\"text\":" + q(r.text) + ",\"stop\":" + q("하지 않음: " + d.stopped) + "}"; continue; }
        const int before = used(); std::shared_ptr<ChatProvider> one; bool cut = false; std::string failed, sent;
        const auto call = [&](const std::string& what, const std::string& note, const std::string& in, std::string& answer, const std::function<ChatResult(ChatProvider&)>& f) {
            if (used() >= budget) { cut = true; return false; } if (!one && make) one = make(r.id); if (!one) { failed = "연결 없음"; return false; }
            const ChatResult c = f(*one); sent += (sent.empty() ? "" : ",") + ("{\"what\":" + q(what) + ",\"note\":" + q(note) + ",\"input\":" + q(in) + ",\"ok\":" + tf(c.ok) + ",\"answer\":" + q(c.text) + "}"); if (!c.ok) { failed = c.text; return false; } answer = c.text; return true;
        };
        press::Model m;
        m.decide = [&](const std::string& note, const std::string& in, std::string& answer) { const std::string safe = mask(in); return call(note == press::kPickNote ? "단추 고르기" : "부탁의 뜻", note, safe, answer, [&](ChatProvider& p) { return p.decide(note, safe); }); };
        m.screen = [&](const std::string& in, const std::string& screen, std::string& answer) { const std::string safe = mask(screen); return call("창의 글로 답하기", "(대화 지시와 화면 자료 표시)", in + "\n---- 화면 자료\n" + safe, answer, [&](ChatProvider& p) { return p.replyScreen(in, safe); }); };
        long long waited = 0; const auto t0 = std::chrono::steady_clock::now();
        const press::Out o = press::handle(desk, m, [&](press::Asked& a) { const auto w0 = std::chrono::steady_clock::now(); const bool yes = approve(r.id, a); waited += std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - w0).count(); return yes; }, r.text);
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        const std::string closed = finish ? finish(o) : std::string(); std::string asks; for (const press::Asked& a : o.asks) { std::string names; for (const std::string& b : a.buttons) names += (names.empty() ? "" : ",") + q(b); asks += (asks.empty() ? "" : ",") + ("{\"at\":" + q(a.at) + ",\"shown\":" + q(a.shown) + ",\"buttons\":[" + names + "],\"yes\":" + tf(a.yes) + ",\"answered_by\":" + q(a.by) + "}"); }
        d.rows += std::string(n ? ",\n" : "") + "{\"id\":" + q(r.id) + ",\"text\":" + q(r.text) + ",\"app\":" + q(o.app) + ",\"window\":" + q(o.title) + ",\"window_shown\":" + tf(o.shown) + ",\"window_front\":" + tf(o.front) + ",\"launched_by_tool\":" + tf(o.launched) + ",\"candidates\":" + std::to_string(o.candidates) + ",\"chosen_by\":" + q(o.by) + ",\"pressed\":" + q(o.pressed) + ",\"presses\":" + std::to_string(o.presses) + ",\"read\":" + q(o.read) + ",\"confirmed\":" + q(o.confirmed) + ",\"said\":" + q(o.said) + ",\"asked\":" + std::to_string(o.asks.size()) + ",\"asks\":[" + asks + "],\"calls\":" + std::to_string(used() - before) + ",\"sent\":[" + sent + "],\"ms\":" + std::to_string(ms) + ",\"ms_waiting_approval\":" + std::to_string(waited) + ",\"stop\":" + q(cut ? "호출 상한에 닿음" : o.stop) + ",\"call_error\":" + q(failed) + ",\"closed\":" + q(closed) + "}";
        ++d.asked; d.pressed += !o.pressed.empty(); d.read += !o.read.empty(); d.refused += !o.stop.empty(); d.questions += static_cast<int>(o.asks.size());
        if (cut) d.stopped = "호출 상한에 닿음"; else if (o.stop == "화면이 잠김") d.stopped = o.stop;
    }
    d.rows += "\n]\n"; return d;
}

}  // namespace presseval
