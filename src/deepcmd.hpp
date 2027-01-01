#pragma once
// 딥 서치를 앱에 잇는 쪽(Issue #177 §2): 켜고 끄기, 사적인 말은 먼저 묻기, 답을 화면·기록·더빙에 넣기. 찾는 차례는 deepsearch.hpp 다. commands.hpp 의 맨 끝에서만 넣는다.
#include "commands.hpp"

inline ChatResult deepSwitch(ChatProvider& provider, CommandContext& ctx, bool on) {
    if (on) if (const std::string why = provider.noDeep(); !why.empty()) return sys(why + " 한 번만 찾으려면 검색어를 같이 써 줘. 예: `/search 오늘 서울 날씨`");
    std::lock_guard<std::mutex> lk(ctx.mu);
    const bool was = ctx.deep.on.exchange(on); ctx.deep.last = {};
    if (!on) return sys(was ? "딥 서치를 껐어." : "딥 서치는 이미 꺼져 있어.");
    return sys(std::string(was ? "딥 서치는 이미 켜져 있어." : "딥 서치를 켰어.") + " 묻는 말이나 찾아 달라는 말은 여러 번 찾아 맞춰 보고 답할게(한 번에 최대 9회 호출, 5분). 끄려면 `/search`나 \"딥 서치 꺼 줘\". 한 번만 빠르게 찾으려면 `/search` 뒤에 검색어를 같이 써 줘.");
}
// 빈 값: 나누기가 웹에서 찾을 말이 아니라고 했다. 아무것도 남기지 않았으니 부르는 쪽이 평소 대화로 보낸다
inline std::optional<ChatResult> deepRun(ChatProvider& provider, CommandContext& ctx, const std::string& ask, unsigned ticket, const VoiceNote& voice, bool pressed) {
    {
        std::lock_guard<std::mutex> lk(ctx.mu);
        if (ctx.restarting) return sys("다시 시작하는 중이라 보내지 않았어.", false);
        ++ctx.waiting;
    }
    struct Done { CommandContext& c; ~Done() { std::lock_guard<std::mutex> lk(c.mu); --c.waiting; } } done{ctx};
    deep::Past past;
    { std::lock_guard<std::mutex> lk(ctx.mu); if (ctx.deep.since <= 1 && deep::follows(ask)) past = ctx.deep.last; }  // 새 물음이면 앞 딥 서치의 것을 보내지 않는다
    const std::shared_ptr<frame::Job> job = ctx.work();
    deep::Report d; try { d = deep::run(provider, *job, ask, past, ctx.memory.today()); } catch (const std::exception&) { d.text = "찾는 중 오류가 나서 멈췄어."; d.calls = job->calls(); }
    if (d.declined) { std::lock_guard<std::mutex> lk(ctx.mu); ++ctx.deep.since; return std::nullopt; }
    ChatResult r{d.ok, d.text};
    r.queries = d.queries; r.sources = d.sources;
    if (d.calls) r.callNote = "이번에 " + std::to_string(d.calls) + "번 불렀어";
    r.meta.contentLen = r.text.size(); r.meta.time = ctx.now();
    if (d.ok) {
        if (!d.conclusion.empty()) {
            if (dubtext::hasKana(d.ja) && !dubtext::hasHangul(d.ja)) ctx.dub.offer(ticket, d.conclusion, r.dub, r.dubNote, {}, dubtext::withoutAddresses(d.ja));  // 결론만 읽는다
            else if (ctx.dub.ready()) r.dubNote = "음성 없음: 결론의 일본어가 함께 오지 않아서 읽지 않았어.";  // 따로 번역하면 호출이 하나 는다
        }
        provider.addContext((pressed ? std::string(kPressed) : ask) + materialMark(d.text, true), d.conclusion.empty() ? d.text : d.conclusion);
    } else provider.addContext(pressed ? std::string(kPressed) : ask, "딥 서치를 끝내지 못해서 답하지 않았어.");
    if (!pressed) rememberUser(ctx, voice.on ? std::string() : ask);
    rememberResult(ctx, d.ok ? "웹에서 찾아 답했어." : "딥 서치를 끝내지 못했어.");
    Turn turn{ask + " [딥 서치: 출처 " + std::to_string(d.sources.size()) + "곳, 호출 " + std::to_string(d.calls) + "회]", d.ok, d.text, r.meta, r.meta.time};
    turn.voice = voice; turn.dub = r.dub;
    std::lock_guard<std::mutex> lk(ctx.mu);
    if (d.ok) { ctx.deep.last = {ask, d.conclusion}; ctx.deep.since = 0; }
    for (const auto& u : d.sources) if (std::find(ctx.sources.begin(), ctx.sources.end(), u) == ctx.sources.end()) ctx.sources.push_back(u);
    if (ctx.sources.size() > kMaxKeptSources) ctx.sources.erase(ctx.sources.begin(), ctx.sources.end() - static_cast<std::ptrdiff_t>(kMaxKeptSources));
    r.turn = logTurn(ctx, std::move(turn));
    ctx.lastChat = ctx.clock().now;
    return stopped(r);
}
// 켜진 동안의 말 하나. 딥 서치로 갈 말이 아니면 빈 값이고 평소 대화로 간다. busy(true)는 나누기를 시작하기 직전에(화면에 진행 줄을 켠다), busy(false)는 평소 대화로 넘기기 직전에 부른다
inline std::optional<ChatResult> deepReply(ChatProvider& provider, CommandContext& ctx, const std::string& ask, unsigned ticket, const VoiceNote& voice, const std::function<void(bool)>& busy) {
    if (!ctx.deep.on) return std::nullopt;
    if (!provider.noDeep().empty()) { ctx.deep.on = false; return std::nullopt; }  // 연결이 바뀌었다
    bool after = false;
    { std::lock_guard<std::mutex> lk(ctx.mu); after = ctx.deep.since == 0 && !ctx.deep.last.question.empty(); }
    // 열어 둔 문서(#139)가 있으면 그 문서에 묻는 말일 수 있다. 찾아 달라거나 세상의 지식을 묻는 말일 때만 웹으로 보낸다
    const bool doc = ctx.tasks.supports(pc::Action::DocAsk) && ctx.tasks.look(pc::Action::DocAsk, ask).fail == pc::Failure::None;
    const deep::Way way = deep::way(ask, ctx.info.persona, after);
    if (way == deep::Way::No || (doc && !deep::worldly(ask))) { std::lock_guard<std::mutex> lk(ctx.mu); ++ctx.deep.since; return std::nullopt; }
    if (way == deep::Way::Go) { busy(true); auto r = deepRun(provider, ctx, ask, ticket, voice, false); if (!r) busy(false); return r; }
    const pc::Task g = ctx.tasks.hold("딥 서치", "사적인 말이 섞인 것 같아서 승인이 필요해.", {pc::Target{"'" + deep::cut(ask, pc::kMaxWordsBytes) + "' 딥 서치", "", "", 0, 0}}, ask);
    { std::lock_guard<std::mutex> lk(ctx.mu); ctx.deep.gate = g.id; ctx.deep.ask = ask; ctx.deep.voice = voice; }
    return tell(provider, ctx, ticket, voice.on ? std::string("[음성 입력]") : ask, "이 말을 웹에 보내서 찾아볼까? 괜찮으면 아래 단추를 눌러 줘.", pc::resultText(g), pc::resultText(say::redacted(g)), pendingJson(g));
}
inline std::optional<ChatResult> deepAfter(ChatProvider& provider, CommandContext& ctx, const pc::Task& t) {
    std::string ask; VoiceNote voice;
    {
        std::lock_guard<std::mutex> lk(ctx.mu);
        if (!ctx.deep.gate || ctx.deep.gate != t.id || t.already || t.status == pc::Status::Pending) return std::nullopt;
        ctx.deep.gate = 0; ask.swap(ctx.deep.ask); voice = ctx.deep.voice;
    }
    const unsigned ticket = ctx.dub.cancel();
    if (t.status == pc::Status::Succeeded) {
        const std::shared_ptr<frame::Job> job = ctx.work();
        if (auto r = deepRun(provider, ctx, ask, ticket, {}, true)) return r;
        if (!ctx.latest(job)) return ChatResult{false, kStoppedAnswer};  // 나누는 동안 다른 말을 했다. 그 말의 답과 승인 칸을 건드리지 않는다
        const std::string asked = voice.on ? std::string("[음성 입력]") : ask;  // 묻는 칸과 함께 남긴 말. 평소 대화가 다시 적으므로 뺀다
        provider.dropContext(asked);
        { std::lock_guard<std::mutex> lk(ctx.mu); for (size_t i = ctx.earlier.size(); i--;) if (ctx.earlier[i].user == earlierText(asked)) { ctx.earlier.erase(ctx.earlier.begin() + static_cast<std::ptrdiff_t>(i)); break; } }
        return handleInput(provider, ctx, ask, voice, {}, true);
    }
    return tell(provider, ctx, ticket, t.status == pc::Status::Cancelled ? kCancelled : kPressed, t.status == pc::Status::Expired ? "승인 시간이 지나서 찾지 않았어." : "알겠어, 찾지 않았어.", {}, {}, {}, true);
}
