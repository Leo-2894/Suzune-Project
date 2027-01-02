// 지금 값을 알아야 셈할 수 있는 물음(Issue #175 바퀴 3): 외운 값으로 답하지 않고 먼저 찾는다. 가짜 모델과 가짜 실행기만 쓴다. 웹에 나가지 않는다
#include <winsock2.h>
#include <cstdio>
#include "../src/commands.hpp"
#include "../src/proactive.hpp"
static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
static bool has(const std::string& s, const std::string& k) { return s.find(k) != std::string::npos; }

struct Web : pc::Executor {
    std::vector<std::string> asked; bool fails = false; std::function<void()> during;
    bool supports(pc::Action a) const override { return a == pc::Action::Search; }
    pc::Found find(pc::Action, const std::string& w) override { return {pc::Failure::None, "", {{w, w, "", 0, 0}}}; }
    pc::Done run(pc::Action, const pc::Target& t) override { asked.push_back(t.path); if (during) during(); if (fails) return {pc::Failure::ExecFailed, "연결이 끊겼어."}; pc::Done d; d.material = "1달러는 1,500원 (오늘 오전)"; d.sources = {"https://rate.example/"}; return d; }
};
struct Model : ChatProvider {
    int chats = 0, plans = 0; std::vector<std::string> in, material;
    ChatResult reply(const std::string&) override { ++chats; return {true, "외운 답"}; }
    ChatResult decide(const std::string&, const std::string&) override { ++plans; return {true, "none|못 해|"}; }
    ChatResult replyWeb(const std::string& i, const std::string& m) override { in.push_back(i); material.push_back(m); return {true, "찾은 답"}; }
};
struct Ran { ChatResult r; std::shared_ptr<Web> web; Model m; std::string log; };
static Ran run(const std::string& in, bool fails = false, bool voice = false) {
    Ran x; CommandContext c; c.dub.on = false; x.web = std::make_shared<Web>(); x.web->fails = fails; c.tasks.use(x.web); VoiceNote v; v.on = voice;
    x.r = handleInput(x.m, c, in, v); x.log = debugMarkdown(c); return x;
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    for (const auto& [in, want] : std::vector<std::pair<const char*, const char*>>{
             {"100달러면 원화로 얼마야?", "미국 달러 원 환율"}, {"300유로 한국 돈으로 바꾸면 얼마 정도 해", "유로 원 환율"}, {"5천 엔은 몇 원이야", "일본 엔 원 환율"}, {"십만 원이면 몇 달러지", "미국 달러 원 환율"}, {"$45 원화로", "미국 달러 원 환율"}, {"45불 얼마야", "미국 달러 원 환율"},
             {"캐나다 달러 80 얼마예요", "캐나다 달러 원 환율"}, {"200유로는 몇 달러야", "미국 달러 유로 환율"}, {"요즘 위안 환율 어때?", "중국 위안 원 환율"}, {"오늘 환율 좀 알려 줘", "미국 달러 일본 엔 유로 원 환율"}, {"이모 병원비로 700달러 보내야 하는데 원화로 얼마야?", "미국 달러 원 환율"}, {"30만 동이면 얼마야", "베트남 동 원 환율"}, {"유로 많이 내렸어? 지금 1유로에 몇 원이야", "유로 원 환율"},
             {"금 세 돈이면 얼마야?", "오늘 금 한 돈 시세"}, {"비트코인 0.2개면 얼마야", "비트코인 원 시세"}, {"휘발유 35리터 넣으면 얼마 나와?", "오늘 전국 휘발유 평균 가격"}, {"이더리움 2개면 몇 원이지", "이더리움 원 시세"}, {"40만 원으로 유로 얼마나 살 수 있어?", "유로 원 환율"}, {"베트남 동 50만 동이면 원화로 얼마야", "베트남 동 원 환율"}})
        if (const std::string got = rates::asks(in); got != want) { ++failures; std::printf("찾을 말: %s → %s\n", in, got.c_str()); }
    for (const char* in : {"12킬로미터는 몇 마일이야?", "5파운드면 몇 킬로야?", "20파운드는 몇 온스야?", "화씨 90도는 섭씨로 몇 도야", "2,400원짜리 여섯 개면 얼마야", "3만 원에서 15% 할인하면 얼마야", "80달러를 넷이 나누면 얼마야?", "60유로에 팁 10%면 얼마야",        // 바뀌지 않는 셈
                           "1달러에 1400원이면 50달러는 얼마야?", "환율 1,380원으로 치면 200달러는 얼마야", "유로당 1600원 잡고 30유로 계산해 줘", "1유로가 1.2달러라면 40유로는 몇 달러야?", "호주 달러 920원 적용해서 60 호주 달러 얼마야", "9000엔 들고 가서 2500엔 썼으면 남은 돈 얼마야", "휘발유 리터당 1700원이면 20리터 얼마야?",                                                                // 값을 말해 줬다
                           "지난번에 100달러 얼마에 바꿨더라", "100달러 환전하다가 손해 봤어", "환율이 왜 올라?", "환율이 무슨 뜻이야?", "내년에 달러 얼마까지 갈까", "요즘 금 시세가 얼마나 올랐어?", "계산기 켜서 100달러 원화로 계산해 줘", "환율 사이트 열어 줘", "100달러 얼마냐고 영어로 번역해 줘", "10분 뒤에 환율 보라고 알림 줘",
                           "엔진 오일 얼마야?", "우리 동네 커피 얼마야", "지금 한 돈만 더 있으면 좋겠다", "금 한 돈은 몇 그램이야?", "기름 30리터는 몇 갤런이야?", "프랑스 가려면 얼마나 걸려?", "이 불 꺼 줘", "악보 폴더로 이동해 줄래?", "주말엔 3명이면 몇 명 더 와?", "평일엔 얼마나 걸려?", "지금 자유로 얼마나 막혀?", "서울 경유로 가면 지금 얼마나 걸려?", "지금 프랑크푸르트 몇 시야?", "php 8 설치 방법 알려 줘", "audio 2 채널 알려 줘", "백엔드 공부 얼마나 걸려?", "그 사람이 루피 친구면 몇 살이야?", "3일만 동생 집에 있으면 얼마 들까?", "지금 그림을 그리라고 하면 어떻게 해?", "안녕", ""})
        if (const std::string got = rates::asks(in); !got.empty()) { ++failures; std::printf("찾으면 안 되는 말: %s → %s\n", in, got.c_str()); }
    // 돈이 나오지만 다른 것을 물은 말, 사용자가 값을 말해 준 셈, 바뀌지 않는 셈
    for (const char* in : {"90유로 넘게 사면 세금 돌려받을 수 있어?", "40달러로 살 만한 선물 추천해 줘", "300달러 송금하는 방법 알려 줘", "100달러 보내면 수수료가 얼마야?", "20유로 지폐에 누가 그려져 있어?", "500달러 들고 가도 괜찮아?", "80달러짜리 상품권 사용 기간이 얼마나 돼?",
                           "1달러를 1450원으로 보고 60달러 계산해 줘", "유로가 1600원이라고 치면 25유로는 얼마야", "금 한 돈을 60만 원으로 잡으면 네 돈은 얼마야?", "비트코인 하나가 1억 원이라고 하면 0.3개는 얼마야", "휘발유 1리터에 1700원이면 30리터는 얼마야?", "엔당 9원으로 4천 엔 계산해 줘",
                           "1달러는 몇 센트야?", "15달러랑 20달러 더하면 몇 달러야?", "60유로의 20%는 얼마야?", "한 병에 12달러짜리 시럽 다섯 병 사면 얼마야?"})
        if (const std::string got = rates::asks(in); !got.empty()) { ++failures; std::printf("값을 물은 말이 아님: %s → %s\n", in, got.c_str()); }
    for (const char* in : {"숙소가 하루 90유로라는데 우리 돈으로 얼마쯤이야?", "70달러는 원으로 얼마", "대만 달러 800을 원화로 환산해 줘", "80유로를 엔으로 바꾸면?", "이 신발 120달러인데 얼마 정도 하는 거야?"}) if (rates::asks(in).empty()) { ++failures; std::printf("놓친 말: %s\n", in); }
    const std::string q = "이모 병원비로 700달러 보내야 하는데 원화로 얼마야?";
    for (const bool dot : {false, true}) {
        { const Ran x = run((dot ? "." : "") + q); CHECK(x.r.ok && x.r.text == "찾은 답" && x.m.chats == 0 && x.m.plans == 0 && x.web->asked == std::vector<std::string>{"미국 달러 원 환율"});  // 사정과 금액은 웹에 나가지 않는다
          CHECK(x.m.in.size() == 1 && has(x.m.in[0], q) && has(x.m.in[0], "외운 값을 쓰지 말고") && has(x.m.material[0], "1,500원") && has(x.r.notice, "웹 검색") && x.r.sources.size() == 1 && !has(x.log, "외운 값을 쓰지 말고") && has(x.log, "700달러")); }
        { const Ran x = run((dot ? "." : "") + q, true); CHECK(x.r.text == kNoRate && x.m.chats == 0 && x.m.in.empty() && has(x.r.notice, "연결이 끊겼어")); }  // 못 찾으면 외운 값으로 답하지 않는다
        { const Ran x = run(std::string(dot ? "." : "") + "5파운드면 몇 킬로야?"); CHECK(x.web->asked.empty() && x.m.chats + x.m.plans > 0); }
    }
    for (const char* in : {"60유로 원화로 얼마야?", ".60유로 원화로 얼마야?"}) for (const bool fails : {false, true}) {  // 찾는 동안 멈추면 답하지 않는다
        CommandContext c; c.dub.on = false; auto w = std::make_shared<Web>(); w->fails = fails; w->during = [&] { c.dub.cancel(); }; c.tasks.use(w); Model m; const ChatResult r = handleInput(m, c, in, VoiceNote{});
        CHECK(w->asked.size() == 1 && m.in.empty() && m.chats == 0 && r.text != kNoRate && r.text != "찾은 답");
    }
    { const Ran x = run(q, false, true); CHECK(x.r.text == "찾은 답" && x.web->asked.size() == 1); }
    { const Ran x = run("/" + std::string("/") + q.substr(0)); CHECK(x.m.chats == 1 && x.web->asked.empty()); }  // 첫 글자가 / 인 말은 그대로 보낸다
    // 때를 정해 알려 달라는 말, 값이 아닌 것을 물은 말, 창이나 복사한 글을 읽으라는 말은 먼저 찾지 않고 모델이 정한다(R1-1). 지금 값을 물은 말은 그대로 먼저 찾는다
    for (const char* in : {"내일 아침 아홉 시에 환율 보라고 알려 줘", "내일 오전 열 시에 금 시세 보라고 알려 줘", "세 시에 엔화 환율 체크해야 한다고 알려 줘", "이따 다섯 시에 금 시세 볼 거니까 알려 줘", "내일 아침 아홉 시에 100달러 얼마인지 볼 거니까 알려 줘", "매일 아침 9시에 환율 알려 줘", "두 시간 있다가 환율 알려 줘", "환율 떨어지면 알려 줘", "내일 점심때 100달러 환전하라고 알려 줘",
                           "환율 우대 잘해 주는 은행 알려 줘", "환율 계산하는 방법 알려 줘", "오늘 환율 관련 기사 알려 줘", "금 시세 확인하는 앱 알려 줘", "비트코인 시세 차트 읽는 법 알려 줘", "달러 환율 좋은 카드 알려 줘", "환율 고시는 몇 시에 나오는지 알려 줘",
                           "이 창에 있는 환율 읽어서 알려 줘", "복사한 글에서 환율 부분만 알려 줘", "환율 보라고 맞춘 알림 열 시로 바꿔 줘"})
        CHECK(rates::asks(in).empty());
    for (const char* in : {"지금 환율 알려 줘", "오늘 금 시세 얼마야?", "내일 출국하는데 지금 환율 알려 줘", "아홉 시 비행기인데 달러 환율 얼마야?", "오늘 아침 환율 알려 줘", "환율 좀 알려 줄래?", "유로 환율 지금 어떻게 돼?", "월급 250만 원이면 오늘 환율로 몇 달러인지 계산해 줘", "순금 세 돈 시세로 계산해 줘", "비트코인 시세 어때?"})
        CHECK(!rates::asks(in).empty());
    // 시키는 끝말이 "알려 줘"가 아니어도, 때를 정했거나 "하라고"로 시켰으면 먼저 찾지 않는다(R1-1 라운드 3)
    for (const char* in : {"내일 아홉 시에 금값 얼마인지 보라고 해 줘", "내일 아홉 시에 환율 얼마인지 까먹지 않게 해 줘", "저녁 일곱 시에 달러 환율 얼마인지 체크하라고 부탁해", "모레 오전 열 시에 비트코인 시세 얼마인지 보게 해 줘", "내일 아침에 환율 얼마인지 리마인드 해 줘", "매일 밤 아홉 시에 금 시세 얼마인지 챙겨 줘",
                           "세 시에 유로 환율 얼마인지 확인 부탁해", "내일 출국인데 환율 얼마인지 잊지 않게 해 줘", "이따 여섯 시에 100달러 얼마인지 봐 줘", "내일 아홉 시에 환율 얼마인지 봐야 돼", "금값 얼마인지 보라고 해 줘"})
        CHECK(rates::asks(in).empty());
    for (const char* in : {"혹시 오늘 환율 알아?", "주말에 여행이라 엔화 환율 얼마인지 말해 줘", "내일 출국인데 오늘 달러 환율 얼마인지 정확히 알려 줘", "100달러 원화로 얼마인지 계산해 줘", "300유로면 얼마 정도 해?", "내일 여행 가는데 300유로면 얼마 정도 해?", "환율 얼마인지 봐 줘"})
        CHECK(!rates::asks(in).empty());
    struct Remind : Model {  // 모델이 알림을 골랐으면 알림이 맞춰진다
        ChatResult reply(const std::string&) override { ++chats; ChatResult r{true, "그때 알려 줄게."}; r.taskName = "remind.add"; r.taskWords = "d+1 am 9:00 > 환율 보기"; return r; }
        ChatResult decide(const std::string&, const std::string&) override { ++plans; return {true, "remind.add|d+1 am 9:00 > 환율 보기"}; }
    };
    for (const int how : {0, 1, 2}) {  // 타자, 점, 음성
        CommandContext c; c.dub.on = false; auto w = std::make_shared<Web>(); c.tasks.use(std::make_shared<alarms::Executor>(w, c.reminders, [] { return 1797319800LL; }, nullptr)); c.clock = [] { return proactive::Clock{1797319800, 59400}; }; Remind m; VoiceNote v; v.on = how == 2;
        handleInput(m, c, std::string(how == 1 ? "." : "") + "내일 아침 아홉 시에 환율 보라고 알려 줘", v); CHECK(c.reminders.list().size() == 1 && w->asked.empty() && m.in.empty());
    }
    std::printf(failures ? "%d failures\n" : "all tests passed\n", failures); return failures ? 1 : 0;
}
