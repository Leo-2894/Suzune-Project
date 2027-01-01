#pragma once
// 최저가 찾기를 앱에 잇는 쪽(Issue #177 §4): 부르는 말, 사적인 말은 먼저 묻기, 어느 모델인지 한 번 묻기, 답을 화면·기록·더빙에 넣기. 찾는 차례는 bestprice.hpp 다. commands.hpp 의 맨 끝에서만 넣는다.
#include "commands.hpp"
constexpr const char* kBestName = "최저가 찾기";  // 승인 칸의 이름

// 긴 숫자를 비밀로 보는 규칙(privateTalk)이 다섯, 여섯 자리 모델 번호에 걸리지 않게 그 숫자만 줄여서 본다. 비밀번호라고 적은 말과 일곱 자리부터는 그대로 걸린다
inline bool bestPrivate(const std::string& ask, const std::string& who) {
    static const std::regex code("(^|[^0-9-])([0-9]{4})[0-9]{1,2}(?![0-9-]| ?[0-9])");
    return pc::privateTalk(std::regex_replace(ask, code, "$1$2"), who);
}
inline ChatResult bestRun(ChatProvider& provider, CommandContext& ctx, best::Trip trip, const std::string& ask, unsigned ticket, const VoiceNote& voice, bool pressed) {
    {
        std::lock_guard<std::mutex> lk(ctx.mu);
        if (ctx.restarting) return sys("다시 시작하는 중이라 보내지 않았어.", false);
        ++ctx.waiting;
    }
    struct Done { CommandContext& c; ~Done() { std::lock_guard<std::mutex> lk(c.mu); --c.waiting; } } done{ctx};
    const std::shared_ptr<frame::Job> job = ctx.work(); std::mutex one;
    best::Report d; try { d = best::run(provider, *job, trip, ctx.memory.today(), [&] { std::lock_guard<std::mutex> lk(one); const std::string s = ctx.now(); return s.size() >= 16 ? s.substr(5, 11) : s; }); } catch (const std::exception&) { d = {}; d.calls = job->calls(); d.text = "찾은 것을 정리하다가 오류가 나서 멈췄어."; }
    const std::string used = "이번에 " + std::to_string(d.calls) + "번 불렀어";
    if (!d.choose.empty() && !ctx.latest(job)) {  // 그사이 다른 말을 했다. 뒤늦게 뜬 칸이 그다음 말을 가로채지 않게 띄우지 않는다
        ChatResult r = tell(provider, ctx, ticket, pressed ? kPressed : voice.on ? std::string("[음성 입력]") : ask, "맞는 상품이 여럿이라 물어보려고 했는데, 그사이 다른 말을 해서 멈췄어. 모델이나 용량까지 넣어서 다시 말해 줘.", {}, {}, {}, pressed);
        r.callNote = used; return r;
    }
    if (!d.choose.empty()) {
        std::vector<pc::Target> list; for (const best::Item& i : d.choose) list.push_back(pc::Target{i.label(), "", "", 0, 0});
        const pc::Task g = ctx.tasks.hold(kBestName, "맞는 상품이 여럿이라 하나를 골라 줘. 여기 없으면 모델이나 용량을 직접 적어 줘.", list, trip.ask.item);
        { std::lock_guard<std::mutex> lk(ctx.mu); trip.asked = true; ctx.best.trip = trip; ctx.best.options = d.choose; ctx.best.gate = g.id; ctx.best.fresh = true; ctx.best.last = d; }
        ChatResult r = tell(provider, ctx, ticket, pressed ? kPressed : voice.on ? std::string("[음성 입력]") : ask, "맞는 상품이 여럿이야. 어느 걸로 찾을까? 아래에서 골라 줘. 없으면 직접 적어 줘.", {}, {}, pendingJson(g), pressed);
        r.callNote = used; return r;
    }
    ChatResult r{d.ok, d.text};
    if (d.calls) r.callNote = used;
    if (d.ok) r.board = best::json(d);
    const std::string board = best::boardText(d, true), whole = d.text + (board.empty() ? "" : "\n" + board + "\n" + d.note);
    r.meta.contentLen = r.text.size(); r.meta.time = ctx.now();
    if (d.ok && !d.remark.empty()) {
        if (dubtext::hasKana(d.ja) && !dubtext::hasHangul(d.ja)) ctx.dub.offer(ticket, d.remark, r.dub, r.dubNote, {}, dubtext::withoutAddresses(d.ja));  // 한마디만 읽는다
        else if (ctx.dub.ready()) r.dubNote = "음성 없음: 한마디의 일본어가 함께 오지 않아서 읽지 않았어.";  // 따로 번역하면 호출이 하나 는다
    }
    provider.addContext((pressed ? std::string(kPressed) : ask) + (d.ok ? materialMark(whole, true) : std::string()), d.ok ? d.text : "최저가 찾기를 끝내지 못했어.");
    if (!pressed) rememberUser(ctx, voice.on ? std::string() : ask);
    rememberResult(ctx, d.ok ? "상품의 값을 웹에서 찾아 보여 줬어." : "최저가 찾기를 끝내지 못했어.");
    Turn turn{ask + " [최저가 찾기: 호출 " + std::to_string(d.calls) + "회]", d.ok, whole, r.meta, r.meta.time};
    turn.voice = voice; turn.dub = r.dub;
    std::lock_guard<std::mutex> lk(ctx.mu);
    ctx.best.last = d;
    const auto open = [&](const std::string& u) { if (std::find(ctx.sources.begin(), ctx.sources.end(), u) == ctx.sources.end()) ctx.sources.push_back(u); };  // 화면에 보인 링크와 단추만 열 수 있다
    if (d.ok) { for (const best::Section& s : d.sections) for (const auto* v : {&s.rows, &s.cheaper, &s.weird, &s.unsure}) for (size_t i = 0; i < v->size() && i < (v == &s.rows ? best::kMaxTable : best::kMaxOther); ++i) open((*v)[i].url); for (const best::Button& b : d.buttons) open(b.url); }
    if (ctx.sources.size() > kMaxKeptSources) ctx.sources.erase(ctx.sources.begin(), ctx.sources.end() - static_cast<std::ptrdiff_t>(kMaxKeptSources));
    r.turn = logTurn(ctx, std::move(turn));
    ctx.lastChat = ctx.clock().now;
    return stopped(r);
}
// 최저가를 묻는 말이거나, 고르기 칸 바로 뒤에 직접 적은 답(waiting)이면 찾는다. 아니면 빈 값이고 전과 같은 길로 간다. busy(true)는 찾기를 시작하기 직전에 부른다
inline std::optional<ChatResult> bestReply(ChatProvider& provider, CommandContext& ctx, const std::string& ask, unsigned ticket, const VoiceNote& voice, bool waiting, const std::function<void(bool)>& busy) {
    std::optional<best::Ask> a = best::asks(ask);
    if (waiting && !a) {
        best::Trip trip; std::vector<best::Item> options;
        { std::lock_guard<std::mutex> lk(ctx.mu); trip = ctx.best.trip; options = ctx.best.options; }
        const best::Typed t = best::answers(ask, options, trip.ask.item);
        if (t.mine && !bestPrivate(ask, ctx.info.persona) && provider.noDeep().empty()) {
            if (t.pick >= 0) best::choose(trip, options, static_cast<size_t>(t.pick)); else trip.typed = deep::cut(deep::clean(ask), pc::kMaxWordsBytes);
            busy(true); return bestRun(provider, ctx, trip, ask, ticket, voice, false);
        }
    }
    if (!a) return std::nullopt;
    const std::string heard = voice.on ? std::string("[음성 입력]") : ask;
    if (!provider.noDeep().empty()) return tell(provider, ctx, ticket, heard, "최저가 찾기는 ChatGPT 연결에서만 할 수 있어. 설정에서 연결을 확인해 줘.");
    if (!places::neverKind(ask).empty()) return tell(provider, ctx, ticket, heard, "그런 물건은 찾지 않아.");
    best::Trip trip; trip.ask = *a;
    if (!a->story && !bestPrivate(ask, ctx.info.persona)) { busy(true); return bestRun(provider, ctx, trip, ask, ticket, voice, false); }
    const pc::Task g = ctx.tasks.hold(kBestName, "사적인 말이 섞인 것 같아서 승인이 필요해.", {pc::Target{"'" + a->item + "' 최저가 찾기", "", "", 0, 0}}, ask);
    { std::lock_guard<std::mutex> lk(ctx.mu); ctx.best.trip = trip; ctx.best.options.clear(); ctx.best.gate = g.id; }
    return tell(provider, ctx, ticket, heard, "이 말을 웹에 보내서 찾아볼까? 괜찮으면 아래 단추를 눌러 줘.", pc::resultText(g), pc::resultText(say::redacted(g)), pendingJson(g));
}
inline std::optional<ChatResult> bestAfter(ChatProvider& provider, CommandContext& ctx, const pc::Task& t) {
    best::Trip trip; std::vector<best::Item> options; bool gone = false;  // gone: 연결을 바꿨거나 새로 찾아서 지난 칸이다
    {
        std::lock_guard<std::mutex> lk(ctx.mu);
        if (t.already || t.status == pc::Status::Pending || !t.gate || t.name != kBestName) return std::nullopt;
        gone = ctx.best.gate != t.id; if (!gone) { ctx.best.gate = 0; ctx.best.fresh = false; trip = ctx.best.trip; options.swap(ctx.best.options); }
    }
    const unsigned ticket = ctx.dub.cancel();
    if (t.status != pc::Status::Succeeded) return tell(provider, ctx, ticket, t.status == pc::Status::Cancelled ? kCancelled : kPressed, t.status == pc::Status::Expired ? "고르는 시간이 지나서 찾지 않았어." : "알겠어, 찾지 않았어.", {}, {}, {}, true);
    if (gone) return tell(provider, ctx, ticket, kPressed, "지나간 칸이라 찾지 않았어. 최저가를 다시 물어봐 줘.", {}, {}, {}, true);
    if (!options.empty()) { const auto i = std::find_if(options.begin(), options.end(), [&](const best::Item& x) { return x.label() == t.target.label; }); if (i == options.end()) return tell(provider, ctx, ticket, kPressed, "고른 상품을 알 수 없어서 찾지 않았어.", {}, {}, {}, true); best::choose(trip, options, static_cast<size_t>(i - options.begin())); }
    return bestRun(provider, ctx, trip, trip.ask.item, ticket, {}, true);
}
