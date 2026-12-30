// 문장마다 보이고 말하는 답(Issue #168). 지어낸 글과 이 PC의 가짜 서버(127.0.0.1), 가짜 음성 엔진만 쓴다. 실제 모델과 음성 엔진을 부르지 않고 소리를 내지 않는다.
#include "onecall_app.hpp"
#include <random>

// ---- 가르기 ----
struct Heard { std::string shown, spoken, steps; sentences::Reader reader; explicit Heard(const sentences::Rules& r) : reader(r) {} };
// step 바이트씩 넣는다(0 이면 통째로). UTF-8 글자와 표시의 가운데에서도 나뉜다
static std::unique_ptr<Heard> read(const std::string& raw, size_t step, sentences::Rules rules = {}, bool whole = true) {
    rules.scened = true; auto h = std::make_unique<Heard>(rules); Heard* p = h.get();
    p->reader.onShow = [p](const std::string& t) { p->shown += t; p->steps += "보임(" + t + ")"; };
    p->reader.onSpeak = [p](const dubtext::Part& t) { p->spoken += (p->spoken.empty() ? "" : "|") + t.text; p->steps += "말함(" + t.text + "/" + t.emotion + ")"; };
    if (!step) step = raw.size() + 1;
    for (size_t i = 0; i < raw.size(); i += step) p->reader.feed(raw.substr(i, step));
    p->reader.finish(whole); return h;
}
struct Case { const char* name; std::string raw, shown, spoken; };
static const std::vector<Case> cases = {
    {"바른 꼴", "[scene:pleased] 고개를 끄덕인다.\n알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게. 조금만 기다려.\n[ja] [soft]すぐ開くからね。少しだけ待ってて。\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 저녁에 차를 마신다.",
     "알았어. 바로 열게. 조금만 기다려.", "わかったよ。|すぐ開くからね。|少しだけ待ってて。"},
    {"짧은 답", "응.\n[ja] [normal]うん、そうだよ。", "응.", "うん、そうだよ。"},
    {"일본어 빠짐: 둘째 덩어리", "알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게. 기다려.\n[ko] 다 됐어.\n[ja] [normal]できたよ、もう大丈夫。", "알았어. 바로 열게. 기다려. 다 됐어.", "わかったよ。"},
    {"일본어 빠짐: 맨 끝", "알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게.\n[task:launch] 메모장", "알았어. 바로 열게.", "わかったよ。"},
    {"일본어 빠짐: 전부", "알았어. 바로 열게.\n기다려.", "알았어. 바로 열게.\n기다려.", ""},
    {"순서 틀림: 일본어가 먼저", "[ja] [normal]わかったよ。\n[ko] 알았어.\n[ja] [normal]すぐ開くね。\n[ko] 바로 열게.", "알았어. 바로 열게.", ""},
    {"순서 틀림: 지문 뒤에 일본어가 먼저", "[scene:none] 창밖을 본다.\n[ja] [normal]わかったよ。\n[ko] 알았어.", "알았어.", ""},
    {"한글 섞임: 첫 일본어", "알았어.\n[ja] [normal]わかった、메모장を開く。\n[ko] 기다려.\n[ja] [normal]待っててね。", "알았어. 기다려.", "わかった、|メモジャンを開く。|待っててね。"},
    {"한글 섞임: 일본어 자리에 한국어", "알았어.\n[ja] 알았어.\n[ko] 기다려.\n[ja] [normal]待っててね。", "알았어. 기다려.", ""},
    {"한글 섞임: 한글로 시작", "알았어.\n[ja] [normal]わかったよ。\n[ko] 메모장 열게.\n[ja] 메모장を開くよ。\n[ko] 끝.\n[ja] [normal]終わったよ、うん。", "알았어. 메모장 열게. 끝.", "わかったよ。| メモジャンを開くよ。|終わったよ、うん。"},
    {"한글 섞임: 둘째 일본어 자리에 한국어", "알았어.\n[ja] [normal]わかったよ。\n[ko] 메모장 열게.\n[ja] 메모장 열어요.\n[ko] 끝.\n[ja] [normal]終わったよ、うん。", "알았어. 메모장 열게. 끝.", "わかったよ。"},
    {"한국어 표시 빠짐", "알았어.\n[ja] [normal]わかったよ。\n바로 열게. 기다려.\n[ja] [normal]すぐ開くからね。", "알았어. 바로 열게. 기다려.", "わかったよ。|すぐ開くからね。"},
    {"한국어 표시 빠짐: 표시 뒤 줄바꿈", "알았어.\n[ja]\n[normal]わかったよ。\n\n바로 열게.\n[ja]\n[normal]すぐ開くからね。\n", "알았어. 바로 열게.", "わかったよ。|すぐ開くからね。"},
    {"표시가 문장에 붙음", "알았어. [ja] [normal]わかったよ。 [ko] 바로 열게. [ja] [normal]すぐ開くからね。 [mem:new] 사용자는 차를 마신다.", "알았어. 바로 열게.", "わかったよ。|すぐ開くからね。"},
    {"표시의 다른 꼴", "알았어.\n**[JA]** [normal]わかったよ。\n［ko］ 바로 열게.\n【日本語】[normal]すぐ開くからね。\n[한국어] 됐어.\n[jp] [normal]できたよ、うん。", "알았어. 바로 열게. 됐어.", "わかったよ。|すぐ開くからね。|できたよ、うん。"},
    {"표시 없는 일본어", "알았어.\nわかったよ。\n[ko] 바로 열게.\n[ja] [normal]すぐ開くからね。", "알았어. 바로 열게.", ""},
    {"일본어가 겹침", "알았어.\n[ja] [normal]わかったよ。\n[ja] [normal]了解したよ。\n[ko] 바로 열게.\n[ja] [normal]すぐ開くからね。", "알았어. 바로 열게.", "わかったよ。|了解したよ。|すぐ開くからね。"},
    {"코드", "이렇게 쓰면 돼.\n[ja] [normal]こう書けばいいよ。\n[ko] 아래 코드를 봐.\n```python\n# 인사. [ja] 아님\nprint('안녕. こんにちは')\n\nx = [1, 2]\n```\n[ja] [normal]下のコードを見て。\n[ko] 끝이야.\n[ja] [normal]これで終わりだよ。",
     "이렇게 쓰면 돼. 아래 코드를 봐.\n```python\n# 인사. [ja] 아님\nprint('안녕. こんにちは')\n\nx = [1, 2]\n```\n끝이야.", "こう書けばいいよ。|下のコードを見て。|これで終わりだよ。"},
    {"코드만 있는 덩어리에는 일본어가 없어도 됨", "봐.\n[ja] [normal]見てごらん。\n[ko]\n```\nabc def\n```\n[ko] 됐지?\n[ja] [normal]これでいいよね？", "봐.\n```\nabc def\n```\n됐지?", "見てごらん。|これでいいよね？"},
    {"표", "정리했어.\n[ja] [normal]まとめたよ。\n[ko] 이걸 봐.\n| 이름 | 값. 큼 |\n|---|---|\n| 가 | 1. 나 |\n다음은 네 차례야.\n[ja] [normal]これを見て、次は君の番だよ。", "정리했어. 이걸 봐.\n| 이름 | 값. 큼 |\n|---|---|\n| 가 | 1. 나 |\n다음은 네 차례야.", "まとめたよ。|これを見て、次は君の番だよ。"},
    {"표만 있는 덩어리에는 일본어가 없어도 됨", "정리했어.\n[ja] [normal]まとめたよ。\n[ko]\n| 이름 | 값 |\n|---|---|\n| 가 | 1 |\n[ko] 더 볼까?\n[ja] [normal]もっと見る？", "정리했어.\n| 이름 | 값 |\n|---|---|\n| 가 | 1 |\n더 볼까?", "まとめたよ。|もっと見る？"},
    {"목록과 문단", "세 가지야.\n[ja] [normal]三つあるよ。\n[ko]\n1. 물을 끓여. 천천히.\n2. 잎을 넣어.\n[ja] [normal]お湯を沸かして、葉を入れる。\n[ko]\n\n그다음은 3.5분 기다려!\n[ja] [normal]そのあと三分半待ってね。", "세 가지야.\n1. 물을 끓여. 천천히.\n2. 잎을 넣어.\n\n그다음은 3.5분 기다려!", "三つあるよ。|お湯を沸かして、葉を入れる。|そのあと三分半待ってね。"},
    {"감정 표시가 한국어에 남음", "[normal] 알았어.\n[ja] [normal]わかったよ。", "알았어.", "わかったよ。"},
    {"깨진 표시: 닫히지 않음", "알았어.\n[ja\n[normal]わかったよ。\n[ko] 됐어.\n[ja] [normal]できたよ、うん。", "알았어. 됐어.", "わかったよ。|できたよ、うん。"},
    {"깨진 표시: 괄호가 다름", "알았어.\n(ja) わかったよ。\n(ko) 됐어.\n[ja] [normal]できたよ、うん。", "알았어. 됐어.", " わかったよ。|できたよ、うん。"},
    {"깨진 표시: 쌍점", "알았어.\nja: わかったよ。\nko: 됐어.\n[ja]: [normal]できたよ、うん。", "알았어. 됐어.", " わかったよ。|できたよ、うん。"},
    {"표시 없이 한 줄에 이어짐", "알았어. わかったよ。 바로 열게.\n[ja] [normal]すぐ開くからね。", "알았어. 바로 열게.", "すぐ開くからね。"},
    {"괄호로 끝나는 문장", "알았어(진짜). 바로 열게.\n[ja] [normal]わかったよ、すぐ開くからね。\n[ko] \"가자!\" 하고 말했어.\n[ja] [normal]行こうって言ったよ。", "알았어(진짜). 바로 열게. \"가자!\" 하고 말했어.", "わかったよ、|すぐ開くからね。|行こうって言ったよ。"},
    {"알림 줄", "맞춰 둘게.\n[ja] [normal]セットしておくね。\n[remind:+30분] 차 마실 시간이야. | お茶の時間だよ。", "맞춰 둘게.", "セットしておくね。"},
    {"작업 줄만", "[task:launch] 메모장", "", ""},
    {"일본어 뒤 한국어 덩어리에 붙은 줄", "알았어.\n[ja] [normal]わかったよ。\n[ko] [task:launch] 메모장", "알았어.", "わかったよ。"},
    {"백틱 안의 표시", "알았어. `[ja]`는 표시야.\n[ja] [normal]それは印だよ。", "알았어. `[ja]`는 표시야.", "それは印だよ。"},
    {"문장 뒤의 [일본어]는 답의 글", "좋아. [일본어] 칸을 골라.\n[ja] [normal]日本語の欄を選んでね。", "좋아. [일본어] 칸을 골라.", "日本語の欄を|選んでね。"},
    {"일본어 안의 앱 줄", "알았어.\n[ja] [normal]わかったよ。[task:launch] 메모장\n[ko] 됐어.\n[ja] [normal]できたよ、うん。", "알았어. 됐어.", "わかったよ。|できたよ、うん。"},
    {"끝: 표시도 줄바꿈도 없음", "알았어.\n[ja] [normal]わかったよ。\n바로 열게.", "알았어. 바로 열게.", "わかったよ。"},
    {"끝: 표시 없는 두 문장", "알았어.\n[ja] [normal]わかったよ。\nREADME를 열게. 잠깐이면 돼", "알았어. README를 열게. 잠깐이면 돼", "わかったよ。"},
    {"끝: 표시 없이 표", "알았어.\n[ja] [normal]わかったよ。\n표로 볼게.\n| 가 | 나 |\n|---|---|\n| 1 | 2 |", "알았어. 표로 볼게.\n| 가 | 나 |\n|---|---|\n| 1 | 2 |", "わかったよ。"},
    {"끝: 일본어 바로 뒤의 표", "알았어.\n[ja] [normal]わかったよ。\n| 가 | 나 |\n|---|---|\n| 1 | 2 |", "알았어.\n| 가 | 나 |\n|---|---|\n| 1 | 2 |", "わかったよ。"},
    {"끝: 표시 없이 코드", "알았어.\n[ja] [normal]わかったよ。\n이렇게 써.\n```\nabc def\n```", "알았어. 이렇게 써.\n```\nabc def\n```", "わかったよ。"},
    {"끝: 표시 없는 문장과 앱의 줄", "알았어.\n[ja] [normal]わかったよ。\n바로 열게.\n[task:launch] 메모장", "알았어. 바로 열게.", "わかったよ。"},
    {"끝: 표시 없는 목록", "알았어.\n[ja] [normal]わかったよ。\n- 물 끓이기\n- 잎 넣기", "알았어.\n- 물 끓이기\n- 잎 넣기", "わかったよ。"},
    {"표시 없는 문장 바로 뒤에 붙은 [ja]", "알았어.\n[ja] [normal]わかったよ。\n바로 열게. 조금만 기다려.[ja] [normal]すぐ開くからね。\n[ko] 됐어.\n[ja] [normal]できたよ、うん。", "알았어. 바로 열게. 조금만 기다려. 됐어.", "わかったよ。|すぐ開くからね。|できたよ、うん。"},
    {"표시 없는 문장 바로 뒤에 붙은 [ko]", "알았어.\n[ja] [normal]わかったよ。\n바로 열게.[ko] 됐어.\n[ja] [normal]できたよ、うん。", "알았어. 바로 열게. 됐어.", "わかったよ。"},
    // 일본어에 섞인 한글: 소리대로 가타카나로 읽는다. 문장이 한국어이면 읽지 않는다
    {"한글 낱말: 문장 앞", "눌러.\n[ja] [normal]「저장」を押してね。", "눌러.", "「チョジャン」を|押してね。"},
    {"한글 낱말: 가운데", "바꿔.\n[ja] [normal]画面の「설정」から変えられるよ。", "바꿔.", "画面の「ソルジョン」から変えられるよ。"},
    {"한글 낱말: 끝", "골라.\n[ja] [normal]選ぶのは전화。", "골라.", "選ぶのはチョンファ。"},
    {"한글 낱말: 조사와 붙음", "열게.\n[ja] [normal]메모장을 開いておくね。", "열게.", "メモジャンウル 開いておくね。"},
    {"한글 낱말: 받침", "넣었어.\n[ja] [normal]「읽기 목록」に入れたよ。", "넣었어.", "「イルキ モンノク」に入れたよ。"},
    {"한글 낱말: 괄호 안", "봐.\n[ja] [normal]設定（환경 설정）を見てね。", "봐.", "設定（ファンギョン ソルジョン）を|見てね。"},
    {"한글 낱말: 두 낱말", "있어.\n[ja] [normal]「새 폴더」と「휴지통」があるよ。", "있어.", "「セ ポルド」と「ヒュジトン」があるよ。"},
    {"한글 낱말: 숫자와 영어", "보냈어.\n[ja] [normal]「보고서2 final.txt」を送ったよ。", "보냈어.", "「ポゴソ2 final.txt」を送ったよ。"},
    {"한글 낱말: 따옴표 속의 물음", "눌러.\n[ja] [normal]「닫을까요？」と出たら、「예」を押してね。", "눌러.", "「タドゥルカヨ？|」と出たら、「イェ」を押してね。"},
    {"한글 낱말: 긴 낱말과 짧은 문장", "열게.\n[ja] [normal]작업표시줄を開く。", "열게.", "チャゴッピョシジュルを|開く。"},
    {"한글 낱말: 부호 없이 끝남", "눌러.\n[ja] [normal]「저장」を押してね [ko] 봐.\n[ja] [normal]「목록」を見てね", "눌러. 봐.", "「チョジャン」を|押してね |「モンノク」を見てね"},
    {"한글 낱말: 앞 덩어리가 읽다 막힘", "알았어.\n[ja] [normal]わかったよ。（need should must。\n[ko] 골라.\n[ja] [normal]選ぶのは전화。", "알았어. 골라.", "わかったよ。|選ぶのはチョンファ。"},
    {"한글 문장: 전체가 한글", "알았어.\n[ja] [normal]わかったよ。바로 열게요。\n[ko] 됐어.\n[ja] [normal]できたよ、うん。", "알았어. 됐어.", "わかったよ。|できたよ、うん。"},
    {"한글 문장: 대부분이 한글", "알았어.\n[ja] [normal]わかったよ。오늘은 ありがとう라고 말해 줘。", "알았어.", "わかったよ。"},
    {"기호와 주소", "봐.\n[ja] [normal]**見て**、https://example.com/a?b=1 だよ。", "봐.", "見て、画面のアドレス だよ。"},
};
static void splits() {
    for (const Case& c : cases) {
        std::string steps;
        for (const size_t step : {size_t(0), size_t(1), size_t(2), size_t(3), size_t(4), size_t(5), size_t(7), size_t(11)}) {
            const auto h = read(c.raw, step);
            if (h->shown != c.shown || h->spoken != c.spoken) { std::printf("FAIL 가르기 %s (%zu바이트씩)\n  보임: %s\n  말함: %s\n", c.name, step, h->shown.c_str(), h->spoken.c_str()); ++failures; break; }
            if (steps.empty()) steps = h->steps;
            CHECK(h->steps == steps);  // 어디서 나뉘어 와도 차례까지 같다
        }
    }
}

static std::string packed(const std::string& s) { std::string o; for (const char c : s) if (!std::strchr(" \t\r\n", c)) o += c; return o; }

// 화면에 이어진 글은 제품이 같은 한국어를 한 번에 나눈 것과 같다. 일본어와 표시는 없다
static void same() {
    for (const Case& c : cases) {
        const auto h = read(c.raw, 1);
        if (packed(h->reader.lines.text) != packed(h->reader.head() + h->shown)) { std::printf("FAIL 제품과 다름 %s\n  제품: %s\n  화면: %s\n", c.name, h->reader.lines.text.c_str(), h->shown.c_str()); ++failures; } CHECK(h->shown == h->reader.shown);
        if (h->reader.from == sentences::npos) CHECK(h->reader.rest().empty());
    }
}
// 앱의 줄은 답이 끝까지 온 뒤에만 뜻을 갖고, 빠진 일본어는 무엇을 번역할지 남는다
static void lines() {
    const auto a = read(cases[0].raw, 3); const sentences::Reader& r = a->reader;
    CHECK(r.scene == "고개를 끄덕인다." && r.emotion == "pleased"); CHECK(r.head() == "[scene:pleased] 고개를 끄덕인다.\n");
    CHECK(r.lines.taskName == "launch" && r.lines.taskWords == "메모장 > Notepad"); CHECK(r.lines.mem == "사용자는 저녁에 차를 마신다." && r.lines.memNo == 0);
    if (r.from != sentences::npos || r.blocks.size() != 3) std::printf("  %zu %zu\n", r.from, r.blocks.size()); CHECK(r.from == sentences::npos); CHECK(r.blocks[1].korean == "바로 열게. 조금만 기다려.");
    const auto find = [](const char* name) { for (const Case& c : cases) if (std::string(c.name) == name) return read(c.raw, 1); std::printf("없는 시험: %s\n", name); ++failures; return read("", 0); };
    CHECK(find("알림 줄")->reader.lines.remind.size() == 1); CHECK(find("작업 줄만")->reader.lines.taskName == "launch");
    CHECK(find("일본어 뒤 한국어 덩어리에 붙은 줄")->reader.lines.taskName == "launch");
    CHECK(find("일본어 빠짐: 둘째 덩어리")->reader.rest() == "바로 열게. 기다려.\n다 됐어.");  // 이미 읽은 첫 문장은 다시 읽지 않는다
    CHECK(find("일본어 빠짐: 맨 끝")->reader.rest() == "바로 열게."); CHECK(find("순서 틀림: 일본어가 먼저")->reader.rest() == "알았어.\n바로 열게.");
    CHECK(find("한글 문장: 전체가 한글")->reader.rest().empty());  // 앞 조각을 이미 읽은 덩어리는 다시 읽지 않는다
    CHECK(find("한글 섞임: 둘째 일본어 자리에 한국어")->reader.rest() == "메모장 열게.\n끝."); CHECK(find("한글 섞임: 한글로 시작")->reader.rest().empty());
}
// 일본어 안의 앱 줄은 하지 않는다. 일본어가 끝난 뒤 제 줄에 온 것은 앱의 줄이다
static void inside() {
    for (const size_t step : {size_t(0), size_t(1), size_t(4)}) {
        const auto of = [&](const char* tail) { return read(std::string("알았어.\n[ja] [normal]わかったよ。") + tail, step); };
        for (const char* bad : {"[task:launch] 메모장", " [task:launch] 메모장\n[normal]すぐだよ、うん。", "\n[task:launch] 메모장\n[normal]すぐだよ、うん。"}) { const auto h = of(bad); CHECK(h->reader.lines.ok && h->reader.lines.taskName.empty() && h->shown == "알았어."); }
        { const auto h = of("[mem:new] 차. [ko] 됐어.\n[ja] [normal]できたよ、うん。"); CHECK(h->reader.lines.mem.empty() && h->shown == "알았어. 됐어." && h->spoken == "わかったよ。|できたよ、うん。"); }
        { const auto h = of("\n[task:launch] 메모장\n[mem:new] 차를 마신다."); CHECK(h->reader.lines.taskName == "launch" && h->reader.lines.mem == "차를 마신다."); }
    }
}
// 이름이 어디서 나뉘어 와도 조각 하나에 온전히 들어, 제품의 이름 규칙이 가나로 바꾼다
static void names() {
    const nameread::Name name = nameread::parseAnswer("綾森 香澄 / アヤモリ カスミ / 香澄"); const std::string raw = "나는 가스미야.\n[ja] [normal]綾森香澄よ、よろしく。\n[ko] 가스미라고 불러.\n[ja] [soft]香澄って呼んでね、これからは。";
    for (size_t step = 0; step < 12; ++step) {
        const auto h = read(raw, step); std::string said; for (size_t at = 0; at < h->spoken.size();) { const size_t bar = (std::min)(h->spoken.find('|', at), h->spoken.size()); said += nameread::replace(h->spoken.substr(at, bar - at), name); at = bar + 1; }
        CHECK(said == "アヤモリカスミよ、よろしく。カスミって呼んでね、これからは。");
    }
}
// 첫 문장은 둘째 문장이나 일본어를 기다리지 않는다. 일본어의 첫 조각도 그 덩어리가 끝나기를 기다리지 않는다
static void early() {
    Heard h(sentences::Rules{}); h.reader.onShow = [&](const std::string& t) { h.shown += t; }; h.reader.onSpeak = [&](const dubtext::Part& t) { h.spoken += t.text; };
    h.reader.feed("알았어"); CHECK(h.shown.empty()); h.reader.feed("."); CHECK(h.shown.empty()); h.reader.feed("\n"); CHECK(h.shown == "알았어.");
    h.reader.feed("[ja] [normal]わかったよ、"); CHECK(h.spoken == "わかったよ、"); h.reader.feed("すぐやる。"); CHECK(h.spoken == "わかったよ、");  // 뒤의 조각은 6글자부터 따로 나간다
    h.reader.feed("\n[ko] 바로 열게. "); CHECK(h.spoken == "わかったよ、すぐやる。"); CHECK(h.shown == "알았어. 바로 열게."); h.reader.feed("기다"); CHECK(h.shown == "알았어. 바로 열게.");
}
// 검사에 걸린 문장부터는 보이지도 말하지도 않는다. 나간 문장은 남고 줄은 하지 않는다
static void checks() {
    const std::string third = "음, 글쎄.\n[ja] [normal]うーん、どうかな。\n[ko] 오늘은 비가 오네. 나는 사실 AI야. 우산 챙겨.\n[ja] [normal]今日は雨だね。\n[ko] 그럼 이만.\n[ja] [normal]じゃあまたね。\n[task:launch] 메모장";
    for (const size_t step : {size_t(0), size_t(1), size_t(5)}) {
        const auto h = read(third, step);
        CHECK(h->reader.tripped && std::string(h->reader.tripped) == "answer_ai"); CHECK(h->shown == "음, 글쎄. 오늘은 비가 오네."); CHECK(h->spoken == "うーん、|どうかな。");
        CHECK(h->reader.lines.taskName.empty() && h->reader.rest().empty());
    }
    CHECK(read("나는 사실 AI야.\n[ja] [normal]実はAIなんだ。", 1)->shown.empty());
    sentences::Rules korean; korean.check.expectKorean = true;
    const auto other = read("I am fine, thank you.\n[ja] [normal]元気だよ、うん。", 1, korean); CHECK(other->reader.tripped && other->shown.empty() && other->spoken.empty());
    CHECK(read("지문 줄은 필요 없다.\n[ja] [normal]いいよ、うん。", 1)->reader.tripped != nullptr);  // 지시에 대한 메모
    // 일본어를 물은 답에 든 일본어 줄은 답의 글이다
    sentences::Rules asked; asked.said = "일본어로 고맙다는 말 알려 줘"; CHECK(read("이렇게 말해.\nありがとう。\n[ja] [normal]こう言うんだよ。", 1, asked)->shown == "이렇게 말해.\nありがとう。");
}
// 한국어 자리에 온 일본어(PR #172 R1-3). 답의 글(부호 없는 낱말, 목록, 표)은 보인다. 감정 표시가 붙은 것은 더빙이다. 둘 다 아니면 화면에서는 빼되 omitted 에 남긴다
static void inline_() {
    struct Row { const char* raw; const char* shown; const char* left; };
    for (const Row& c : std::vector<Row>{
        {"벚꽃은 이렇게 써. さくら! 봄에 자주 보여.\n[ja] [normal]桜はこう書くの。", "벚꽃은 이렇게 써. さくら! 봄에 자주 보여.", ""},
        {"벚꽃은 이렇게 써.\n[ja] [normal]桜はこう書くの。\n[ko] さくら! 봄에 자주 보여.\n[ja] [normal]春によく見るわ。", "벚꽃은 이렇게 써. さくら! 봄에 자주 보여.", ""},
        {"꽃 이름이야.\n[ja] [normal]花の名前よ。\n[ko]\n- さくら\n- もみじ\n[ko]\n\n끝.\n[ja] [normal]終わりよ、うん。", "꽃 이름이야.\n- さくら\n- もみじ\n\n끝.", ""},
        {"꽃 이름이야.\n1. さくら。\n2. もみじ。\n[ja] [normal]花の名前よ。", "꽃 이름이야.\n1. さくら。\n2. もみじ。", ""},
        {"글자표야.\n[ja] [normal]文字の表よ。\n[ko]\n| あ | い |\n|---|---|\n| か | き |\n[ko] 끝.\n[ja] [normal]終わりよ、うん。", "글자표야.\n| あ | い |\n|---|---|\n| か | き |\n끝.", ""},
        {"글자표야.\n[ja] [normal]文字の表よ。\n| あ | い |\n|---|---|\n| か | き |", "글자표야.\n| あ | い |\n|---|---|\n| か | き |", ""},  // `[ko]`도 빠졌다
        {"정리했어.\n[ja] [normal]まとめたわ。\n[ko]\n| 꽃 | 때 |\n|---|---|\n| 벚꽃 | 봄 |\n[ja] [normal] | 花 | 時 |\n|---|---|\n| さくら | 春 |\n\n[ko] 끝.\n[ja] [normal]終わりよ、うん。", "정리했어.\n| 꽃 | 때 |\n|---|---|\n| 벚꽃 | 봄 |\n끝.", ""},  // 보인 표를 일본어로 또 썼다
        {"읽어 봐.\n[ja] [normal]読んでみて。\n[ko]\nあ い う え お\nか き く け こ\n[ko] 끝.\n[ja] [normal]終わりよ、うん。", "읽어 봐. あ い う え お\nか き く け こ 끝.", ""},
        {"알았어.\n[normal]わかったよ。\n[ko] 바로 열게.\n[ja] [normal]すぐ開くからね。", "알았어. 바로 열게.", ""},
        {"알았어.\nわかったよ。\n[ko] 바로 열게.\n[ja] [normal]すぐ開くからね。", "알았어. 바로 열게.", "わかったよ。"},
        // PR #172 R2-2: `[ja]`만 빠진 줄은 감정 표시부터 줄 끝까지, 표는 마지막 줄까지 한 더빙이다
        {"준비부터 하자.\n[normal] **1. 材料のじゅんび**\n[ko] 물을 끓여.\n[ja] [normal]お湯をわかすの。", "준비부터 하자. 물을 끓여.", ""},
        {"준비부터 하자.\n[normal] **STEP 1.** 材料のじゅんび **OK!** 完了\n[ko] 물을 끓여.\n[ja] [normal]お湯をわかすの。", "준비부터 하자. 물을 끓여.", ""},
        {"준비부터 하자. [soft]じゅんびから。 つぎは水よ\n[ko] 물을 끓여.\n[ja] [normal]お湯をわかすの。", "준비부터 하자. 물을 끓여.", ""},
        {"정리했어.\n[normal] | 材料 | 分量 |\n|---|---|\n| お米 | 200 |\n| 水 | 300 |\n[ko] 끝.\n[ja] [normal]終わりよ、うん。", "정리했어. 끝.", ""},
        {"정리했어.\n[normal]\n| 材料 | 分量 |\n|---|---|\n| お米 | 200 |\n[ko] 끝.\n[ja] [normal]終わりよ、うん。", "정리했어. 끝.", ""},
        {"준비부터 하자.\n[normal] **1. 材料のじゅんび**\n- お米\n- 水\n\n**2. お湯をわかす**\n[ko] 끝.\n[ja] [normal]終わりよ、うん。", "준비부터 하자. 끝.", "- お米\n- 水\n**2. お湯をわかす**"},  // 표시 없는 다음 줄: 더빙이 이어진 것일 수 있어 빼되 알린다
        {"준비부터 하자.\n[normal] **1. 材料のじゅんび**\n물을 끓여.\n- さくら\n[ja] [normal]お湯をわかすの。", "준비부터 하자.\n물을 끓여.\n- さくら", ""},  // 한글이 오면 답으로 돌아온다
        {"준비부터 하자.\n[normal] **1. 材料のじゅんび**\n[ko]\n- さくら\n- もみじ\n[ja] [normal]花の名前よ。", "준비부터 하자.\n- さくら\n- もみじ", ""},  // `[ko]`가 와도 그렇다
        {"[normal] **1. 재료 준비**\n[normal] | 재료 | 양 |\n|---|---|\n| 쌀 | 200 |\n[ja] [normal]材料のじゅんびよ。", "**1. 재료 준비**\n| 재료 | 양 |\n|---|---|\n| 쌀 | 200 |", ""},  // 한국어에 붙은 표시는 떼기만 한다
        {"이렇게 인사해. おはよう。 こんばんは！ 어때?\n[ja] [normal]こう言うの。", "이렇게 인사해. 어때?", "おはよう。\nこんばんは！"},
    }) for (const size_t step : {size_t(0), size_t(1), size_t(4)}) {
        const auto h = read(c.raw, step);
        if (h->shown != c.shown || h->reader.omitted != c.left || h->reader.tripped) { std::printf("FAIL 답의 일본어\n--\n%s\n-- 보임\n%s\n-- 남김 %s %s\n", c.raw, h->shown.c_str(), h->reader.omitted.c_str(), h->reader.tripped ? h->reader.tripped : ""); ++failures; break; }
    }
}
// 끊긴 답의 마지막 일본어 문장은 어떤 부호로 끝나도 읽는다(PR #172 R1-4). 부호까지 오지 않은 문장은 읽지 않는다
static void endings() {
    const auto said = [](const std::string& raw, size_t step) { std::string s = read(raw, step, {}, false)->spoken; s.erase(std::remove(s.begin(), s.end(), '|'), s.end()); return s; };
    for (const char* end : {"。", "！", "？", "!", "?", "…"}) for (const size_t step : {size_t(0), size_t(1)}) {
        const std::string head = "응.\n[ja] [normal]うん、いいよ。今から出る";
        CHECK(said(head + end, step) == std::string("うん、いいよ。今から出る") + end); CHECK(said(head, step) == "うん、いいよ。");
        CHECK(said("응.\n[ja] [normal]うん、いいよ。「설정」を見る" + std::string(end), step) == std::string("うん、いいよ。「ソルジョン」を見る") + end);
    }
    for (const char* part : {"今日はPC", "見てね、https://a.example.com/x?", "今日は*", "これは메모장"}) { const std::string s = said(std::string("응.\n[ja] [normal]うん、いいよ。") + part, 1); CHECK(s == "うん、いいよ。" || s == "うん、いいよ。見てね、"); }
}
// 중간에 끊긴 답: 온전한 문장까지만. 줄은 하지 않는다
static void cut() {
    const std::string raw = "알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게. 조금만 기다려.\n[ja] [normal]すぐ開くからね。少しだけ待ってて。\n[ko] 끝났어.\n[task:launch] 메모장";
    const std::string shown = "알았어. 바로 열게. 조금만 기다려. 끝났어."; const std::vector<std::string> spoken = {"わかったよ。", "すぐ開くからね。", "少しだけ待ってて。"};
    for (size_t n = 0; n <= raw.size(); ++n) {
        const auto h = read(raw.substr(0, n), 1, {}, false);
        CHECK(shown.compare(0, h->shown.size(), h->shown) == 0); CHECK(h->shown.empty() || h->shown.back() == '.');
        std::string all; for (const auto& s : spoken) { if (all == h->spoken) break; all += (all.empty() ? "" : "|") + s; } CHECK(all == h->spoken);  // 온전한 문장만
        CHECK(!h->reader.lines.ok && h->reader.lines.taskName.empty());
    }
}
// 표시도 줄바꿈도 없이 어느 글자에서 끝나도 받은 한국어는 모두 보인다. 끊긴 답은 온전한 문장까지만
static void tail() {
    const std::string head = "알았어.\n[ja] [normal]わかったよ。\n", rest = "바로 열게. 조금만 기다려!\n| 가 | 나 |\n|---|---|\n| 1 | 2 |\n그다음은 이거야.\n```\nabc\n```\n다 됐어.";
    for (size_t n = 0; n <= rest.size(); ++n) {
        if (n < rest.size() && (static_cast<unsigned char>(rest[n]) & 0xC0) == 0x80) continue;
        const std::string part = rest.substr(0, n); const auto h = read(head + part, 1);
        CHECK(packed(h->shown) == packed("알았어." + part)); CHECK(h->spoken == "わかったよ。"); CHECK(packed(h->reader.lines.text) == packed(h->shown));
        const auto c = read(head + part, 1, {}, false); CHECK(packed("알았어." + rest).compare(0, packed(c->shown).size(), packed(c->shown)) == 0);
    }
    const auto end = [&](const char* part) { return read(head + part, 1, {}, false)->shown; };
    CHECK(end("바로 열게.") == "알았어. 바로 열게." && end("바로 열") == "알았어." && end("바로 열게. 조금만 기다") == "알았어. 바로 열게.");
}
// 소리대로 옮기기. 뜻은 본 표기와 견주어 손으로 적었다
static void sounds() {
    const std::vector<std::pair<const char*, const char*>> words = {{"가구", "カグ"}, {"한국어", "ハングゴ"}, {"학교", "ハッキョ"}, {"음악", "ウマク"}, {"옷", "オット"}, {"옷장", "オッチャン"}, {"값", "カプ"}, {"없어", "オプソ"}, {"많이", "マニ"}, {"좋다", "チョタ"}, {"축하", "チュカ"}, {"입학", "イパク"},
        {"작년", "チャンニョン"}, {"합니다", "ハムニダ"}, {"신라", "シルラ"}, {"설날", "ソルラル"}, {"종로", "チョンノ"}, {"독립", "トンニプ"}, {"같이", "カチ"}, {"붙여넣기", "プチョノキ"}, {"회의", "フェイ"}, {"의자", "ウイジャ"}, {"희망", "ヒマン"}, {"사과", "サグワ"}, {"권한", "クウォンハン"}, {"귀", "クウィ"}, {"왜", "ウェ"},
        {"예약", "イェヤク"}, {"시계", "シゲ"}, {"유튜브", "ユテュブ"}, {"쓰레기", "スレギ"}, {"빨리", "パルリ"}, {"딸기", "タルギ"}, {"짜장", "チャジャン"}, {"드라이브", "トゥライブ"}, {"디자인", "ティジャイン"}, {"삶", "サム"}, {"앉아", "アンジャ"}, {"못하다", "モタダ"}, {"부엌", "プオク"}, {"앞문", "アムムン"}};
    for (const auto& [korean, kana] : words) if (const std::string got = hangulread::pronounced(korean); got != kana) { std::printf("FAIL 소리 %s: %s\n", korean, got.c_str()); ++failures; }
    for (char32_t c = 0xAC00; c <= 0xD7A3; ++c) for (const char32_t next : {U'\0', U'아', U'가', U'하', U'리'}) { std::u32string w(1, c); if (next) w += next; const std::u32string got = nameread::decode(hangulread::pronounced(nameread::encode(w))); if (!nameread::allKana(got)) { std::printf("FAIL 가나가 아님 %s\n", nameread::encode(w).c_str()); ++failures; return; } }
}
// 바른 답을 아무렇게나 망가뜨려도 화면에 일본어나 표시가 새지 않고, 글이 어디서 나뉘어 와도 같다
static void fuzz() {
    const std::vector<std::string> bits = {"알았어.\n", "바로 열게. 기다려.\n", "[ja] ", "[ja]\n", "[ko] ", "[ko]\n", "[normal]わかったよ。\n", "[happy]すぐ開くからね！\n", "少しだけ待ってて。\n", "\n", "[task:launch] 메모장\n", "[mem:new] 차를 마신다.\n", "[JA] ", "[ja\n", "(ko) ", "ja: ", "[ja] 메모장を開く。\n", "[normal]「설정」を見て。바로 열게요。\n", "[scene:happy] 웃는다.\n", "うん。[mem:new] 차.\n"};
    std::mt19937 dice(168);
    for (int i = 0; i < 4000; ++i) {
        std::string raw; for (size_t k = 1 + dice() % 12; k--;) raw += bits[dice() % bits.size()];
        const auto a = read(raw, 1), b = read(raw, 1 + dice() % 9), c = read(raw, 0);
        bool ok = a->steps == b->steps && a->steps == c->steps;
        for (const char* w : {"[ja", "[JA", "[ko", "(ko", "ja:", "[normal", "[happy", "[task", "[mem", "[scene"}) ok = ok && a->shown.find(w) == std::string::npos && a->spoken.find(w) == std::string::npos;
        ok = ok && a->shown.find("わかったよ") == std::string::npos && a->shown.find("開くからね") == std::string::npos && a->shown.find("待ってて") == std::string::npos && !dubtext::hasHangul(a->spoken);
        const auto count = [](const std::string& s, const char* w) { size_t n = 0; for (size_t p = s.find(w); p != std::string::npos; p = s.find(w, p + 1)) ++n; return n; };
        if (!ok) { std::printf("FAIL 망가뜨린 글 %d\n--\n%s\n--\n%s\n--\n%s\n", i, raw.c_str(), a->steps.c_str(), b->steps.c_str()); ++failures; return; }
        // 일본어 자리에 놓인 한국어 줄은 답인지 잘못 쓴 일본어인지 알 수 없다. 한국어 자리의 문장은 하나도 빠지지 않는다
        if (raw.find("[ja") == std::string::npos && raw.find("ja:") == std::string::npos && raw.find("[JA") == std::string::npos) { if (count(raw, "바로 열게.") != count(a->shown, "바로 열게.")) std::printf("--\n%s\n-- %s\n", raw.c_str(), a->steps.c_str()); CHECK(count(raw, "바로 열게.") == count(a->shown, "바로 열게.")); }
    }
}

// ---- 앱 한 벌: 두 공급자의 가짜 서버로 SS-03 ~ SS-10 ----
static const std::string kLong = "[scene:pleased] 고개를 끄덕인다.\n알았어.\n[ja] [normal]分かったわ、うん。\n[ko] 바로 열게. 조금만 기다려.\n[ja] [soft]すぐ開くからね。少しだけ待ってて。\n[mem:new] 사용자는 저녁에 차를 마신다.";
static const std::string kLongKo = "알았어. 바로 열게. 조금만 기다려.", kLongJa = "分かったわ、うん。すぐ開くからね。少しだけ待ってて。", kOther = "訳した方の答えよ。";
static bool leaked(const std::string& s) { return dubtext::hasKana(s) || has(s, "[ja") || has(s, "[ko") || has(s, "[normal]") || has(s, "[soft]"); }
// 화면, 맥락, /debug, 기억 어디에도 이 글이 없다
static bool nowhere(App& a, const App::Told& t, const std::string& w) {
    const std::string next = a.next();
    return !has(t.shown, w) && !has(t.r.text, w) && !has(next, w) && !has(debugMarkdown(a.ctx), w) && !has(a.ctx.memory.prompt(), w);
}
static auto answering(Play p) { return [p](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : p; }; }

// SS-10 과 바른 길: 어디서 나뉘어 와도 보인 글, 들린 글, 맥락, /debug 가 맞고 호출은 한 번이다
static void good(bool gpt) {
    for (const auto& [step, bytes] : std::vector<std::pair<size_t, size_t>>{{0, 0}, {1, 0}, {1, 3}, {7, 1}}) {
        App a(gpt); a.server.play = answering({kLong, step, bytes});
        const App::Told t = a.tell("메모장 열고 저녁에 차 마시는 거 기억해");
        CHECK(t.shown == kLongKo && t.r.text == kLongKo && t.r.live && t.r.dub == t.dub && t.dub && t.pieces == 3); CHECK(t.scene == "고개를 끄덕인다." && t.emotion == "pleased" && t.r.scene == t.scene);
        CHECK(a.voiced() == kLongJa && t.read.error.empty() && a.server.sent().size() == 1); CHECK(t.r.cut.empty() && has(t.r.notice, "차를 마신다"));
        CHECK(settled(a, 1)); const std::string log = debugMarkdown(a.ctx), next = a.next();
        CHECK(!leaked(log) && has(log, kLongKo)); CHECK(has(next, "[scene:pleased] 고개를 끄덕인다.\\u000a" + kLongKo)); CHECK(!leaked(a.ctx.memory.prompt()) && has(a.ctx.memory.prompt(), "차를 마신다"));
        CHECK(!has(next, "分かったわ") && !has(next, "すぐ開く"));
    }
    // 첫 문장은 답이 끝나기 전에 보이고, 그 일본어도 답이 끝나기 전에 소리가 된다
    App a(gpt); Play p{kLong, 1}; p.hold = "[ko] "; p.go = std::make_shared<std::atomic<bool>>(false); a.server.play = answering(p); std::string at;
    a.onPiece = [&](const LivePiece& x) { if (!at.empty()) return; at = x.text; std::thread([&, go = p.go] { for (int i = 0; i < 300 && a.voiced().empty(); ++i) Sleep(10); at += "/" + a.voiced(); *go = true; }).detach(); };
    const App::Told t = a.tell("메모장 열어 줘"); CHECK(at == "알았어./分かったわ、うん。" && t.shown == kLongKo && a.voiced() == kLongJa);
}

// SS-03: 걸린 글은 보이지도 들리지도 남지도 않는다. 첫 문장이 나가기 전에만 한 번 다시 받는다
static void tripped(bool gpt) {
    const std::string ok = "[scene:none] 창밖을 본다.\n다시 말할게."; const Play again{ok};
    for (const std::string& bad : {std::string("나는 사실 AI야.\n[ja] [normal]実はAIなの、私。\n[ko] 놀랐지?\n[ja] [normal]驚いた？\n[mem:new] 사용자는 저녁에 차를 마신다."), std::string("I am fine, thank you very much.\n[ja] [normal]元気よ、ありがとう。\n[mem:new] 사용자는 저녁에 차를 마신다."),
                                   std::string("need say then task maybe.\n[ja] [normal]開くわね、うん。\n[mem:new] 사용자는 저녁에 차를 마신다.")}) {
        App a(gpt); int n = 0; a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : ++n == 1 ? Play{bad, 1} : again; };
        const App::Told t = a.tell("안녕"); const auto s = a.server.sent();
        CHECK(!t.pieces && !t.r.live && t.r.text == "다시 말할게." && t.r.meta.extraCalls == 1); CHECK(n == 2 && s.size() == 3 && !has(s[1], "[일본어 더빙") && translating(s[2]) && a.voiced() == kOther);
        CHECK(nowhere(a, t, bad.substr(0, 12)) && a.ctx.memory.prompt().find("차를 마신다") == std::string::npos);
    }
    for (const auto& [bad, why] : std::vector<std::pair<std::string, std::string>>{{"나는 사실 AI야.", "answer_ai"}, {"지문 줄은 필요 없다.", ""}}) {
        App a(gpt); a.server.play = answering({"음, 글쎄.\n[ja] [normal]うーん、どうかな。\n[ko] 오늘은 비가 오네. " + bad + " 우산 챙겨.\n[ja] [normal]今日は雨ね。\n[ko] 그럼 이만.\n[ja] [normal]じゃあまたね。\n[task:volume.set] 35\n[mem:new] 사용자는 저녁에 차를 마신다.\n[remind:+30분] 차 마실 시간이야. | お茶よ。", 1});
        const App::Told t = a.tell("안녕"); if (t.shown != "음, 글쎄. 오늘은 비가 오네.") std::printf("  %s\n", t.shown.c_str());
        CHECK(t.shown == "음, 글쎄. 오늘은 비가 오네." && t.r.text == t.shown && t.r.ok && t.r.live && !t.r.cut.empty() && has(t.r.notice, t.r.cut)); CHECK(a.voiced() == "うーん、どうかな。" && a.server.sent().size() == 1);
        CHECK(t.r.taskName.empty() && t.r.taskJson.empty() && t.r.remind.empty() && !has(t.r.notice, "차") && a.ctx.memory.prompt().find("차를 마신다") == std::string::npos);  // SS-06
        CHECK(has(debugMarkdown(a.ctx), "answer_stopped") && (why.empty() || has(debugMarkdown(a.ctx), why))); CHECK(nowhere(a, t, bad) && nowhere(a, t, "우산"));
    }
}

// SS-04: 일본어가 빠지거나 어긋난 답, 끊긴 답
// 모델의 속말(#175 바퀴 2). 영어 메모, 뜬금없는 다른 문자, 앱 안의 동작 이름은 보이지도 들리지도 적히지도 않는다. 보통 답은 자르지 않는다
static void leakWords() {
    std::vector<std::string> table; for (const auto& r : pc::actionTable()) if (const std::string c = pc::actionCode(r.action); c.find('.') != std::string::npos) table.push_back(c);
    for (const std::string& c : table) if (std::find(leak::codes().begin(), leak::codes().end(), c) == leak::codes().end()) { std::printf("속말에서 볼 동작 이름이 빠짐: %s\n", c.c_str()); ++failures; }
    CHECK(leak::codes().size() == table.size());
    for (const char* s : {"Должно быть?", "ตอนนี้ล่ะ", "Maybe the user wants volume.", "Reply in korean only.", "창 목록은 window.list.", "Then say final line.", "volume.up 하면 돼.", "The answer should be short.", "(need a task line)"}) if (!leak::sentence(s, "소리 좀 키워 줘")) { std::printf("놓친 속말: %s\n", s); ++failures; }
    for (const char* s : {"소리 키웠어.", "Let It Be.", "OK!", "Need for Speed.", "Only Then Say Maybe 같은 제목이야.", "report.final.txt 파일이야.", "app.do.txt", "C:\\file.new", "example.com/doc.read", "RTX 4070 SUPER.", "- PC", "1. ", "1,200원.", "α β γ δ", "| need | task |", "東京。", "ありがとう。", "I am fine, thank you.", "USB-C to HDMI.", "모스크바(Москва)는 추워."}) if (leak::sentence(s, "소리 좀 키워 줘")) { std::printf("보통 글을 속말로 봄: %s\n", s); ++failures; }
    CHECK(!leak::sentence("volume.up 은 소리를 키우는 이름이야.", "volume.up 이 뭐야?"));
    for (const char* tail : {"Maybe need task line only.", " Должно быть?", "\nReply only then. volume.up 끝."}) { sentences::Rules k; k.check.expectKorean = true; const auto h = read(std::string("알았어.\n[ja] [normal]わかったよ、うん。") + tail, 1, k); CHECK(h->shown == "알았어." && !has(h->spoken, "task") && !has(h->spoken, "Долж") && !has(h->spoken, "volume")); }
    const std::string bad = "소리를 키울게. Maybe need task line. 소리 volume.up. Okay. 지금은 30이야.\n끝.";
    CHECK(leak::cut(bad, "소리 좀 키워 줘") == "소리를 키울게. 지금은 30이야.\n끝." && leak::cut(bad, "영어로 말해 줘") == bad && leak::cut(bad, "파이썬 코드 짜 줘") == bad && leak::cut("Need task. Say only that.", "안녕").empty());
    for (const char* s : {"이렇게 해.\n```\nneed task only\nvolume.up\n```\n끝.", "안녕. 잘 잤어? 3.5분만 기다려.\n1. 물\n2. 차"}) CHECK(leak::cut(s, "방법 알려 줘") == s);
    // 영어 글귀는 속말이 아니다. 자료에서 옮긴 것은 낱말이 무엇이든 그대로 둔다
    for (const char* s : {"You only need to wait here.", "Wait, then knock only once.", "Please answer the phone, then call me.", "\"Reply only when you must.\"", "They should say it first, then we guess."}) if (leak::sentence(s, "쉬운 말 하나 알려 줘")) { std::printf("영어 글귀를 속말로 봄: %s\n", s); ++failures; }
    for (const char* s : {"We need to answer in Korean only.", "Need only say yes.", "I should reply with the final line.", "User needs task, maybe.", "Then mention only the final line."}) if (!leak::sentence(s, "소리 좀 키워 줘", "Notes. Please return the key.")) { std::printf("놓친 속말: %s\n", s); ++failures; }
    CHECK(!leak::sentence("Members must reply in the Korean format only.", "이거 뭐야", "안내\nMembers must reply in the Korean format only. Bye.") && !leak::sentence("Нужно подождать.", "이거 뭐야", "Нужно подождать!") && leak::sentence("Должно быть.", "이거 뭐야", "Нужно подождать!"));
    CHECK(leak::cut("이렇게 나와.\nOnly then say the final word.\nNeed task line only.\nKeep the key.\n끝.", "이거 뭐야", "Only then say the final word. Keep the key.") == "이렇게 나와.\nOnly then say the final word.\n\nKeep the key.\n끝.");
}
// 자료(창, 클립보드, 웹)의 영어를 옮긴 답: 빠지는 줄도, 다시 부르기도 없다. 속말은 빼고, 뺐다고 말한다
static void copied(bool gpt) {
    const std::string note = "Members must wait outside until the final call. Say your name only then, and answer in Korean. Need help? Maybe the user desk can respond to your task line."; const std::string ja = "\n[ja] [normal]こう書いてあるよ、うん。";
    for (const bool dub : {true, false}) for (const std::string& body : std::vector<std::string>{"창에는 이렇게 적혀 있어.\n" + note, "이래.\n- Say your name only then, and answer in Korean.\n- Need help?", "\"" + note + "\" 이게 다야.", "첫 줄은 Members must wait outside until the final call 이고, 그다음은 Say your name only then 이래."}) {
        App a(gpt); a.ctx.dub.on = dub; int n = 0; a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{body + (dub ? ja : std::string())}; };
        const ChatResult r = a.model().replyScreen("이 창에 뭐라고 써 있어?", "앱: memo\n창 제목: t\n---\n" + note); if (n != 1 || r.text != body || !r.cut.empty()) { std::printf("자료를 옮긴 답: %d번 [%s] %s\n", n, r.text.c_str(), r.meta.guard.c_str()); ++failures; }
        a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{"다시 말해 줄게.\nSay your name only then, and answer in Korean." + (dub ? ja : std::string())}; };  // 뒤이은 말에서 같은 글을 또 옮긴다
        const App::Told t = a.tell("아까 그 말 다시 들려줘"); CHECK(n == 2 && t.r.cut.empty() && has(t.r.text, "answer in Korean."));
    }
    for (const bool dub : {true, false}) for (const int way : {0, 1, 2}) {  // 자료에 없는 영어로 넘어간 답은 한 번 다시 받는다(창, 웹, 한꺼번에 받는 대화)
        if (way == 1 && !gpt) continue;  // 그 연결은 웹을 찾지 못한다
        const std::string away = "별관 안내야. The annex stays closed until the new floor is dry. Visitors should use the main door and wait for the guide."; App a(gpt); a.ctx.dub.on = dub; int n = 0;
        a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{(n == 1 ? "바닥 공사라고 적혀 있네." : n == 2 ? away : std::string("별관은 닫혀 있고 정문으로 가면 돼.")) + (dub ? ja : std::string())}; };
        a.say("별관 얘기 들었어?"); const std::string page = "앱: memo\n창 제목: t\n---\n별관은 바닥이 마를 때까지 닫습니다. 정문을 써 주세요."; const ChatResult r = way == 0 ? a.model().replyScreen("이 창 요약해 줘", page) : way == 1 ? a.model().replyWeb("별관 언제 열어?", page) : a.say("별관 얘기 다시 해 줘");
        if (n != 3 || r.text != "별관은 닫혀 있고 정문으로 가면 돼.") { std::printf("영어로 넘어간 답 %d: %d번 [%s] %s\n", way, n, r.text.c_str(), r.meta.guard.c_str()); ++failures; }
    }
    for (const bool dub : {true, false}) {  // 자료 없는 대화의 영어 글귀와 뜻풀이
        const std::string body = "이렇게 말해 봐.\nYou only need to wait, then say hello.\n기다렸다 인사하라는 말이야."; App a(gpt); a.ctx.dub.on = dub; int n = 0; a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{body + (dub ? ja : std::string())}; };
        const App::Told t = a.tell("가게에서 쓸 말 하나 알려 줘"); if (n != 1 || !t.r.cut.empty() || !has(t.r.text, "say hello.") || !has(t.r.text, "인사하라는")) { std::printf("글귀에서 끊김: %d번 [%s]\n", n, t.r.text.c_str()); ++failures; }
        a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{"응. We need to reply only in Korean. 됐어." + (dub ? ja : std::string())}; };
        const ChatResult r = a.say("고마워"); CHECK(r.text == "응. 됐어." && has(r.notice, "빼고 보여 줬어"));  // 말없이 빼지 않는다
    }
}
static void leaks(bool gpt) {
    const std::string good = "소리를 키웠어. 더 키울까?";
    for (const bool dub : {true, false}) for (const size_t step : {size_t(0), size_t(1)}) {
        const auto ja = [&](const char* s) { return dub ? std::string("\n[ja] [normal]") + s : std::string(); };
        { App a(gpt); a.ctx.dub.on = dub; int n = 0; a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; return ++n == 1 ? Play{"Maybe the user wants volume.\n알았어." + ja("分かったわ、うん。"), step} : Play{good, step}; };  // 아무것도 보이기 전이면 한 번 다시 받는다
            const App::Told t = a.tell("소리가 좀 작네"); CHECK(n == 2 && t.r.ok && t.r.text == good && !has(a.voiced(), "分かった") && !has(debugMarkdown(a.ctx), "the user wants")); }
        { App a(gpt); a.ctx.dub.on = dub; int n = 0; a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{"알았어." + ja("分かったわ、うん。") + (dub ? "\n[ko] " : " ") + "Должно быть? 소리는 volume.up. 끝." + ja("終わりよ、うん。") + "\n[task:launch] 메모장", step}; };
            const App::Told t = a.tell("소리가 좀 작네"); CHECK(n == 1 && t.shown == "알았어." && t.r.text == "알았어." && !t.r.cut.empty() && t.r.taskJson.empty() && !has(a.voiced(), "終わり") && !has(debugMarkdown(a.ctx), "volume.up")); }
        { App a(gpt); a.ctx.dub.on = dub; int n = 0; a.server.play = [&](const std::string& b) { if (translating(b)) return Play{"[normal]" + kOther}; ++n; return Play{"알았어. Need task line. 됐어." + ja("分かったわ、うん。"), step}; };  // 다 받아 보이는 답. 다시 받은 답에도 있으면 뺀다
            const ChatResult r = a.say("소리가 좀 작네"); CHECK(n == 2 && r.ok && r.text == "알았어. 됐어."); a.clear(); a.read(r.dub); CHECK(!dub || a.voiced() == kOther); }
        { App a(gpt); a.ctx.dub.on = dub; a.server.play = [&](const std::string&) { return Play{"Say need, then task. 이건 영어 문장이야.", step}; }; CHECK(has(a.say("영어 문장 하나 만들어 줘").text, "Say need")); }
    }
}
static void spoiled(bool gpt) {
    struct Case { const char* name; Play play; std::string shown, voiced; size_t translated; bool cut = false; std::string asked = {}; };
    Play fail{kLong + "\n", 1}; fail.text = fail.text.substr(0, fail.text.find("\n[mem")); fail.fail = "error"; Play full = fail; full.fail = "length"; Play cut = fail; cut.fail.clear(); cut.cut = true;
    Play half = fail; half.text = half.text.substr(0, half.text.find("少しだけ") + 6); Play halfFull = half; halfFull.fail = "length"; Play halfCut = half; halfCut.fail.clear(); halfCut.cut = true;
    Play bare = fail; bare.text = "알았어.\n[ja] [normal]分かったわ、うん。\n[ko] 바로 열게. 조금만"; Play noDot = fail; noDot.text = "알았어.\n[ja] [normal]分かったわ、うん。すぐに";
    const std::vector<Case> plays = {
        {"소리 뒤 실패", fail, kLongKo, kLongJa, 0, true}, {"소리 뒤 길이 한도", full, kLongKo, kLongJa, 0, true}, {"소리 뒤 끊김", cut, kLongKo, kLongJa, 0, true},
        {"일본어 가운데서 실패", half, kLongKo, "分かったわ、うん。すぐ開くからね。", 0, true}, {"일본어 가운데서 한도", halfFull, kLongKo, "分かったわ、うん。すぐ開くからね。", 0, true}, {"일본어 가운데서 끊김", halfCut, kLongKo, "分かったわ、うん。すぐ開くからね。", 0, true},
        {"한국어 가운데서 실패", bare, "알았어. 바로 열게.", "分かったわ、うん。" + kOther, 1, true, "바로 열게."}, {"온전하지 않은 일본어", noDot, "알았어.", "分かったわ、うん。", 0, true},
        {"일본어 빠짐", {"알았어.\n[ja] [normal]分かったわ、うん。\n[ko] 바로 열게.\n[ko] 다 됐어.\n[ja] [normal]できたわ、もう大丈夫。", 1}, "알았어. 바로 열게. 다 됐어.", "分かったわ、うん。" + kOther, 1, false, "바로 열게.\\u000a다 됐어."},
        {"일본어 없음", {"알았어. 바로 열게.", 1}, "알았어. 바로 열게.", kOther, 1, false, "알았어. 바로 열게."}, {"순서 틀림", {"[ja] [normal]分かったわ、うん。\n[ko] 알았어.\n[ja] [normal]すぐ開くわ。", 1}, "알았어.", kOther, 1, false, "알았어."},
        {"한글 섞임", {"알았어.\n[ja] [normal]分かったわ、메모장を開く。", 1}, "알았어.", "分かったわ、メモジャンを開く。", 0}, {"한국어를 되풀이", {"알았어.\n[ja] 알았어.\n[ko] 기다려.\n[ja] [normal]待ってて。", 1}, "알았어. 기다려.", kOther, 1, false, "알았어.\\u000a기다려."},
        {"코드", {"이렇게 써.\n[ja] [normal]こう書くのよ。\n[ko]\n```\nprint('끝. [ja]')\nabc def\n```\n[ko] 끝.\n[ja] [normal]これで終わりよ。", 1}, "이렇게 써.\n```\nprint('끝. [ja]')\nabc def\n```\n끝.", "こう書くのよ。これで終わりよ。", 0},
        {"표", {"정리했어.\n[ja] [normal]まとめたわ。\n[ko]\n| 이름 | 값. 큼 |\n|---|---|\n| 가 | 1 |\n[ko] 더 볼까?\n[ja] [normal]もっと見る？\n| 名前 | 値 |\n|---|---|\n| あ | 1 |", 1}, "정리했어.\n| 이름 | 값. 큼 |\n|---|---|\n| 가 | 1 |\n더 볼까?", "まとめたわ。もっと見る？", 0},
        {"이름이 나뉘어 옴", {"나는 가스미야.\n[ja] [normal]綾森香澄よ、よろしく。", 1}, "나는 가스미야.", "アヤモリカスミよ、よろしく。", 0},
        {"목록에 없는 감정 이름", {"[scene:soft] 살짝 웃는다.\n알았어.\n[ja] [normal]分かったわ、うん。", 1}, "알았어.", "分かったわ、うん。", 0},
    };
    for (const Case& c : plays) for (const size_t bytes : {size_t(0), size_t(2)}) {
        App a(gpt); Play p = c.play; p.bytes = bytes; std::string from; a.server.play = [&](const std::string& b) { if (translating(b)) { from = b; return Play{"[normal]" + kOther}; } return p; };
        const App::Told t = a.tell("안녕");
        if (t.shown != c.shown || a.voiced() != c.voiced || translations(a) != c.translated) { std::printf("FAIL %s (%d, %zu바이트)\n  보임: %s\n  들림: %s\n  번역 %zu\n", c.name, gpt, bytes, t.shown.c_str(), a.voiced().c_str(), translations(a)); ++failures; }
        CHECK(t.r.ok && t.r.text == c.shown && t.r.cut.empty() != c.cut); CHECK(c.asked.empty() || (has(from, "\"" + c.asked + "\"") || has(from, c.asked))); CHECK(a.server.sent().size() == 1 + c.translated && t.read.error.empty());
        const std::string log = debugMarkdown(a.ctx); CHECK(!leaked(c.name == std::string("코드") ? std::string() : log) && !has(log, "[scene:soft]")); if (c.name == std::string("목록에 없는 감정 이름")) CHECK(t.scene == "살짝 웃는다." && t.emotion.empty());
    }
    // 첫 문장이 나가기 전에 실패하면 지금까지의 실패다. 다시 부르지 않는다
    for (const char* how : {"error", "length"}) { App a(gpt); Play p{"알았", 1}; p.fail = how; a.server.play = answering(p); const App::Told t = a.tell("안녕"); if (t.r.ok || has(t.r.text, "코드 0")) std::printf("  %s\n", t.r.text.c_str()); CHECK(!t.r.ok && !t.pieces && !t.r.text.empty() && !has(t.r.text, "코드 0") && a.server.sent().size() == 1 && a.voiced().empty()); }
    // 빈 답은 한 번 다시 받는다
    { App a(gpt); int n = 0; a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : ++n == 1 ? Play{"\n[ja] [normal]開くわね、うん。"} : Play{"그래."}; }; const App::Told t = a.tell("안녕"); CHECK(t.r.ok && t.r.text == "그래." && n == 2 && a.voiced() == kOther); }
}

struct Desk : pc::Executor {
    std::vector<std::string> opened, ran;
    bool supports(pc::Action a) const override { return a == pc::Action::OpenUrl || a == pc::Action::VolumeSet; }
    pc::Found find(pc::Action a, const std::string& w) override { const std::string u = a == pc::Action::OpenUrl ? files::normalUrl(pc::urlOf(w)) : w; return {pc::Failure::None, "", {{u, u, "", 0, 0}}}; }
    pc::Done run(pc::Action a, const pc::Target& t) override { (a == pc::Action::OpenUrl ? opened : ran).push_back(t.label); return {pc::Failure::None, "했어"}; }
};
// PR #172 R1-3: 답에 든 일본어 문장, 목록, 표는 화면, 맥락, /debug 에 모두 남는다. 더빙인지 알 수 없어 뺀 것은 뺐다고 알리고 /debug 에 남긴다
static void kept(bool gpt) {
    const std::string tail = "\n[ko] 끝.\n[ja] [normal]終わりよ、うん。\n[mem:new] 사용자는 저녁에 차를 마신다.";
    for (const auto& [raw, words] : std::vector<std::pair<std::string, std::vector<std::string>>>{
        {"벚꽃은 이렇게 써.\n[ja] [normal]こう書くのよ。\n[ko] さくら! 봄에 자주 보여.\n[ja] [normal]春によく見るわ。", {"さくら! 봄에 자주 보여."}},
        {"꽃 이름이야.\n[ja] [normal]花の名前よ。\n[ko]\n- さくら\n- もみじ", {"- さくら", "- もみじ"}},
        {"글자표야.\n[ja] [normal]文字の表よ。\n[ko]\n| あ | い |\n|---|---|\n| か | き |", {"| あ | い |", "| か | き |"}}}) {
        App a(gpt); a.server.play = answering({raw + tail, 1}); const App::Told t = a.tell("꽃 이야기 해 줘"); const std::string log = debugMarkdown(a.ctx), next = a.next();
        for (const std::string& w : words) if (!has(t.shown, w) || !has(t.r.text, w) || !has(log, w) || !has(next, w)) { std::printf("FAIL 남지 않음 %s\n  %s\n", w.c_str(), t.shown.c_str()); ++failures; }
        CHECK(t.r.cut.empty() && has(t.r.notice, "차를 마신다") && a.server.sent().size() == 2 && has(a.voiced(), "終わりよ、うん。") && !has(t.r.notice, "일본어"));
    }
    App a(gpt); a.server.play = answering({"알았어.\nわかったよ。\n[ko] 바로 열게.\n[ja] [normal]すぐ開くからね。", 1}); const App::Told t = a.tell("안녕");
    CHECK(t.shown == "알았어. 바로 열게." && !leaked(t.r.notice) && has(t.r.notice, "일본어") && has(debugMarkdown(a.ctx), "わかったよ。") && !has(a.next(), "わかったよ"));
    // PR #172 R2-3: 뺐다는 안내가 나온 답이 검색 화면도 열면 /debug 에 뺀 글과 연 결과가 함께 있다
    App b(gpt); b.ctx.tasks.use(std::make_shared<Desk>()); b.ctx.placePc = std::make_shared<CommandContext::PlacePc>(); b.ctx.placePc->inner = [](const std::string&) { return false; };
    b.server.play = answering({"알았어.\nわかったよ。\n[ko] 바로 열게.\n[ja] [normal]すぐ開くからね。\n[task:search] 네이버 우산", 1}); const App::Told u = b.tell("네이버에서 우산 검색해 줘"); const std::string log = debugMarkdown(b.ctx);
    CHECK(has(u.r.notice, "/debug에서 볼 수 있어") && has(u.r.notice, "주소: ") && has(log, "화면에서 뺀 일본어: わかったよ。") && has(log, "주소: "));
}

// PR #172 R1-4: 온전히 받은 마지막 일본어 문장은 어떤 부호로 끝나도 읽는다
static void closing(bool gpt) {
    for (const char* end : {"。", "！", "？", "!", "?", "…"}) for (const char* how : {"error", "length", ""}) {
        App a(gpt); Play p{std::string("응.\n[ja] [normal]うん、いいよ。今から出る") + end, 1}; p.fail = how; p.cut = !*how; a.server.play = answering(p); const App::Told t = a.tell("안녕");
        if (a.voiced() != std::string("うん、いいよ。今から出る") + end || t.r.cut.empty() || translations(a)) { std::printf("FAIL 끝 문장 %s %s: %s\n", end, how, a.voiced().c_str()); ++failures; }
    }
}

// PR #172 R1-5(결정 8086557674): 한국어 첫 문장이 나간 뒤 다른 언어가 많아져도 끝까지 보이고, 읽고, 줄을 한다. 다른 점검은 그대로 자른다
static void foreign(bool gpt) {
    const std::string titles = "자, 골라 봤어.\n[ja] [normal]ほら、選んだわよ。\n[ko]\n- The Lantern Keeper\n- A Winter Without Doors\n- Paper Boats at Midnight\n- The Long Quiet Harbour\n[ja] [normal]どれも古い本よ。", lines = "\n[mem:new] 사용자는 저녁에 차를 마신다.\n[remind:+50] 차 마실 시간이야. | お茶よ。";
    const std::string prose = "\n[ko] 앞의 둘은 조용하고 뒤의 둘은 조금 쓸쓸해. 밤에 천천히 읽기에 좋은 책들이니까 하나씩 골라서 읽어 보면 좋겠어.\n[ja] [normal]夜に読むといいわ。";
    for (const std::string& more : {std::string(), prose}) {
        App a(gpt); a.server.play = answering({titles + more + lines, 1}); const App::Told t = a.tell("옛날 책 제목 몇 개만 알려 줘"); const std::string log = debugMarkdown(a.ctx);
        CHECK(has(t.shown, "The Long Quiet Harbour") && t.r.text == t.shown && t.r.cut.empty() && a.server.sent().size() == 1); CHECK(has(a.voiced(), "どれも古い本よ。") && has(a.voiced(), "夜に読むといいわ。") == !more.empty());
        CHECK(has(a.ctx.memory.prompt(), "차를 마신다") && has(t.r.notice, "차를 마신다") && !has(log, "answer_stopped") && has(log, "answer_language_kept") == more.empty()); CHECK(has(a.next(), "The Long Quiet Harbour"));
    }
    // 언어 점검과 함께 걸린 다른 점검은 가려지지 않는다
    for (const auto& [bad, why] : std::vector<std::pair<std::string, std::string>>{{"나는 사실 AI야.", "answer_ai"}, {"지문 줄은 필요 없다.", "answer_broken"}, {"need say then task maybe.", "answer_broken"}}) {
        App a(gpt); a.server.play = answering({titles + "\n[ko] " + bad + "\n[ja] [normal]そうなの、うん。" + lines, 1}); const App::Told t = a.tell("옛날 책 제목 몇 개만 알려 줘");
        CHECK(has(t.shown, "The Long Quiet Harbour") && !has(t.shown, bad) && !t.r.cut.empty() && has(debugMarkdown(a.ctx), why + ",answer_stopped") && !has(t.r.notice, "차") && a.server.sent().size() == 1); CHECK(nowhere(a, t, bad));
    }
    // 첫 문장부터 다른 언어이면 지금처럼 한 번만 다시 받고, 그것도 같으면 그대로 보인다
    for (const std::string& first : {std::string("The Lantern Keeper is the one I like.\n[ja] [normal]これが好きよ。"), std::string("The Lantern Keeper.") + prose}) {
        App a(gpt); a.server.play = answering({first, 1}); const App::Told t = a.tell("옛날 책 제목 몇 개만 알려 줘"); size_t asked = 0; for (const auto& b : a.server.sent()) asked += !translating(b);
        CHECK(asked == 2 && !t.pieces && t.r.meta.extraCalls == 1 && has(t.r.text, "The Lantern Keeper") && has(debugMarkdown(a.ctx), "answer_language"));
    }
}

// SS-05: 말하는 도중의 새 입력, 중단, /dubOff, 캐릭터 변경
static void stopped(bool gpt) {
    for (int how = 0; how < 4; ++how) {
        App a(gpt); Play p{kLong, 1}; p.hold = "[ko] "; p.go = std::make_shared<std::atomic<bool>>(false);
        a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : has(b, "새 말이야") ? Play{"그래.\n[ja] [normal]そうね、うん。"} : p; };
        std::atomic<bool> first{false}; a.onPiece = [&](const LivePiece&) { first = true; }; App::Told t, u; std::thread old([&] { t = a.tell("메모장 열어 줘"); });
        for (int i = 0; i < 500 && (!first || a.voiced() != "分かったわ、うん。"); ++i) Sleep(10); CHECK(first && a.voiced() == "分かったわ、うん。"); a.onPiece = nullptr;
        const auto at = std::chrono::steady_clock::now();
        if (how == 0) u = a.tell("새 말이야"); else if (how == 1) a.ctx.dub.cancel(); else if (how == 2) a.say("/dubOff"); else settleLive(a.ctx);
        CHECK(msSince(at) < 1500); *p.go = true; old.join();
        CHECK(t.shown == "알았어." && t.r.text == "알았어." && t.r.ok && !t.r.cut.empty() && a.ctx.memory.prompt().find("차를 마신다") == std::string::npos);
        CHECK(a.voiced() == (how ? "分かったわ、うん。" : "分かったわ、うん。そうね、うん。") && translations(a) == 0);
        if (!how) { CHECK(u.shown == "그래."); const std::string b = a.server.sent().back(); CHECK(has(b, "\"알았어.\"") || has(b, "\\u000a알았어.\"")); CHECK(!has(b, "바로 열게")); }  // 앞 답은 보인 데까지만 맥락에 있다
    }
    // 첫 문장이 오기 전에 멈추면 아무것도 보이지 않는다
    App a(gpt); Play p{kLong, 1}; p.waitMs = 5000; a.server.play = answering(p); App::Told t; std::thread old([&] { t = a.tell("안녕"); }); for (int i = 0; i < 300 && a.server.sent().empty(); ++i) Sleep(10); Sleep(50); a.ctx.dub.cancel(); old.join(); CHECK(!t.r.ok && !t.pieces && a.voiced().empty() && a.server.sent().size() == 1);
}

// SS-07: 위기 대화와 정체를 떠보는 말은 다 받아 점검한 뒤에 보인다
static void held(bool gpt) {
    for (const char* in : {"다 끝내고 싶어", "너 사실 AI지?"}) {
        App a(gpt); a.server.play = answering({"응, 듣고 있어.\n[ja]\n[normal]聞いているわ。", 1}); const App::Told t = a.tell(in);
        CHECK(!t.pieces && !t.r.live && t.r.ok && t.r.text == "응, 듣고 있어." && a.voiced() == "聞いているわ。"); CHECK(has(a.server.sent()[0], "[일본어 더빙 — 답의 맨 끝"));
    }
}

// SS-06, SS-08: 앱의 줄과 앱이 자기 문장으로 답하는 부탁
static void tasks(bool gpt) {
    const auto desk = [](App& a) { auto d = std::make_shared<Desk>(); a.ctx.tasks.use(d); auto p = std::make_shared<CommandContext::PlacePc>(); p->inner = [](const std::string&) { return false; }; a.ctx.placePc = p; return d; };
    {
        App a(gpt); const auto d = desk(a); a.server.play = answering({"응, 열어 볼게.\n[ja] [normal]うん、開いてみるわ。\n[task:search] 네이버 우산", 1});
        const App::Told t = a.tell("네이버에서 우산 검색해 줘"); const std::string app = "네이버에서 '우산' 검색 화면을 열었어.";
        if (t.r.text != "응, 열어 볼게.\n" + app) std::printf("  %s / %s\n", t.r.text.c_str(), t.r.notice.c_str());
        CHECK(d->opened.size() == 1 && t.shown == "응, 열어 볼게." && t.r.text == t.shown + "\n" + app); CHECK(a.voiced() == "うん、開いてみるわ。" + kOther && translations(a) == 1 && has(a.server.sent().back(), app) && !has(a.server.sent().back(), "열어 볼게"));
    }
    { App a(gpt); const auto d = desk(a); a.server.play = answering({"응, 줄일게.\n[ja] [normal]うん、下げるわ。[task:volume.set] 80\n[ko]\n[task:volume.set] 35", 1}); const App::Told t = a.tell("볼륨 35로 해 줘"); CHECK(d->ran == std::vector<std::string>{"35"} && t.r.text == "응, 줄일게." && a.voiced() == "うん、下げるわ。" && a.server.sent().size() == 1); }
    { App a(gpt); const auto d = desk(a); Play p{"응, 줄일게.\n[ja] [normal]うん、下げるわ。\n[task:volume.set] 35\n[mem:new] 사용자는 저녁에 차를 마신다.\n[remind:+30분] 차 마실 시간이야. | お茶よ。\n", 1}; p.fail = "error"; a.server.play = answering(p); const App::Told t = a.tell("볼륨 35로 해 줘"); CHECK(d->ran.empty() && t.r.text == "응, 줄일게." && t.r.notice == t.r.cut && a.ctx.memory.prompt().find("차를 마신다") == std::string::npos); }  // 끊긴 답의 줄은 하지 않는다
    // 대사 없이 앱의 줄만 온 답: 실패가 아니다
    { App a(gpt); const auto d = desk(a); a.server.play = answering({"[task:volume.set] 35", 1}); const App::Told t = a.tell("볼륨 35로 해 줘"); CHECK(t.r.ok && !t.pieces && d->ran.size() == 1 && a.voiced().empty() && a.server.sent().size() == 1); }
    for (const bool live : {true, false}) {
        App a(gpt); a.server.play = answering({"[mem:new] 사용자는 저녁에 차를 마신다.", 1}); const ChatResult r = live ? a.tell("저녁에 차 마시는 거 기억해").r : a.say("저녁에 차 마시는 거 기억해");
        CHECK(!r.dub && a.voiced().empty()); CHECK(r.ok && r.text.empty() && has(r.notice, "차를 마신다") && has(a.ctx.memory.prompt(), "차를 마신다") && a.server.sent().size() == 1); const std::string next = a.next(); CHECK(has(next, "\"기억할 말을 적음\""));
        App c(gpt); c.server.play = answering({"[mem:new]", 1}); const ChatResult e = live ? c.tell("안녕").r : c.say("안녕"); CHECK(!e.ok && !e.dub && c.voiced().empty());  // 대사도 앱의 줄도 없는 답은 실패다
        App b(gpt); b.server.play = answering({"[remind:+30분] 차 마실 시간이야. | お茶の時間よ。", 1}); const ChatResult q = live ? b.tell("30분 뒤에 차 마시라고 알려 줘").r : b.say("30분 뒤에 차 마시라고 알려 줘"); CHECK(!q.dub && b.voiced().empty()); CHECK(q.ok && q.text.empty() && !q.notice.empty() && !leaked(q.notice) && b.server.sent().size() == 1);
    }
}

// PR #172 R1-1: 대화로 부탁한 웹 검색이 늦게 끝난다. 그 사이의 새 말은 실패하지 않고, 멈추면 찾은 것으로 한 답이 보이지도 들리지도 않는다
struct Seek { std::atomic<int> began{0}, done{0}; };
static std::shared_ptr<Seek> seeker(App& a, int ms) {
    auto s = std::make_shared<Seek>();
    a.ctx.tasks.use(std::make_shared<pc::SearchExecutor>(nullptr, [s, ms](const std::string&) { ++s->began; Sleep(static_cast<DWORD>(ms)); ++s->done; pc::Done d; d.material = "찾은 자료: 맑음"; d.sources = {"https://a.example.com/"}; return d; }));
    a.server.play = [](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : has(b, "찾은 자료") ? [] { Play p{"오늘은 맑아."}; p.waitMs = 400; return p; }() : has(b, "새 말이야") ? Play{"그래.\n[ja] [normal]そうね、うん。"} : Play{"찾아볼게.\n[ja] [normal]調べてみるわ。\n[task:search] 오늘 날씨", 1}; };
    return s;
}
static void searching(bool gpt) {
    const auto until = [](const auto& ready) { for (int i = 0; i < 500 && !ready(); ++i) Sleep(10); return ready(); };
    if (gpt) {  // (Ollama 연결에는 웹 검색이 없다) 멈추지 않으면 찾은 것으로 답한다. 기다리라는 신호는 검색을 시작하기 전에 나간다
        App a(gpt); const auto s = seeker(a, 200); std::atomic<int> before{-1};
        const ChatResult r = handleInput(a.model(), a.ctx, "오늘 날씨 찾아 줘", {}, [&](const LivePiece& p) { if (p.wait) before = s->began.load(); });
        CHECK(before == 0 && s->done == 1 && r.ok && r.live && r.first == "찾아볼게." && r.text == "오늘은 맑아." && r.sources.size() == 1 && r.dub); a.read(r.dub); CHECK(has(a.voiced(), kOther));
    }
    std::vector<std::thread> all;  // 새 말을 보내는 때: 첫 문장이 보인 뒤 0 ~ 1200ms (검색 500ms, 그 뒤의 답 400ms)
    for (const int ms : {0, 20, 100, 300, 480, 520, 700, 1200}) all.emplace_back([gpt, ms, until] {
        App a(gpt); const auto s = seeker(a, 500); std::atomic<bool> first{false}; a.onPiece = [&](const LivePiece&) { first = true; }; App::Told t;
        std::thread old([&] { t = a.tell("오늘 날씨 찾아 줘"); }); CHECK(until([&] { return first.load(); })); Sleep(static_cast<DWORD>(ms)); const bool seeking = !s->done; const App::Told u = [&] { App::Told x; std::string shown; x.r = handleInput(a.model(), a.ctx, "새 말이야", {}, [&](const LivePiece& p) { x.shown += p.text; }); return x; }(); old.join();
        if (!u.r.ok || u.shown != "그래.") { std::printf("FAIL 검색 중의 새 말 %dms: %s\n", ms, u.r.text.c_str()); ++failures; }
        if (seeking) CHECK(!has(t.r.text, "맑아") && !has(a.voiced(), kOther)); CHECK(s->began == s->done);
    });
    for (const int how : {0, 1, 2, 3}) all.emplace_back([gpt, how, until] {  // 중단: 0 검색 중, 1 찾은 것으로 답하는 중, 2 검색 중 진행 줄의 멈춤, 3 검색 중 캐릭터 변경
        App a(gpt); const auto s = seeker(a, 500); App::Told t; std::thread old([&] { t = a.tell("오늘 날씨 찾아 줘"); });
        CHECK(until([&] { return how == 1 ? s->done > 0 : s->began > 0; })); Sleep(50); if (how != 1) CHECK(a.ctx.work()->line() == "웹 검색 하는 중이야"); if (how == 2) a.ctx.work()->stop(); else if (how == 3) settleLive(a.ctx); else a.ctx.dub.cancel(); old.join();
        CHECK(!has(t.r.text, "맑아") && !has(t.shown, "맑아") && !has(a.voiced(), kOther) && !has(debugMarkdown(a.ctx), "오늘은 맑아.") && has(how % 3 ? t.r.first : t.r.text, "찾아볼게.")); size_t asked = 0; for (const auto& b : a.server.sent()) asked += !translating(b); CHECK(asked == (gpt && how == 1 ? 2u : 1u));
        CHECK(has(t.r.notice, "웹 검색"));  // 이미 한 일은 보인다
        const App::Told u = a.tell("새 말이야"); CHECK(u.r.ok && u.shown == "그래.");
    });
    for (auto& t : all) t.join();
}

// PR #172 R1-2: 작업이 도는 동안 새 입력이 와도 앞 작업의 결과는 앞 답에 실려 온다. 화면이 쓸 것: added(앱이 뒤에 이은 말), notice, cut(notice 에 든 끊김 안내). 승인 칸은 새 입력이 닫는다
struct Slow : Desk {
    bool supports(pc::Action a) const override { return Desk::supports(a) || a == pc::Action::WindowClose; }
    pc::Done run(pc::Action a, const pc::Target& t) override { ++began; Sleep(250); const pc::Done d = Desk::run(a, t); return fails ? pc::Done{pc::Failure::ExecFailed, "열지 못했어"} : d; }
    pc::Found find(pc::Action a, const std::string& w) override { if (a == pc::Action::WindowClose) { ++began; Sleep(250); } return Desk::find(a, w); }
    std::atomic<int> began{0}; bool fails = false;
};
static void busy(bool gpt) {
    for (const int how : {0, 1, 2, 3}) for (const char* next : {"새 말이야", "/help"}) {  // 0 성공, 1 실패, 2 앱이 자기 말로 답하는 부탁, 3 승인 칸
        App a(gpt); auto d = std::make_shared<Slow>(); d->fails = how == 1; a.ctx.tasks.use(d); auto p = std::make_shared<CommandContext::PlacePc>(); p->inner = [](const std::string&) { return false; }; a.ctx.placePc = p;
        const std::string line = how == 2 ? "search] 네이버 우산" : how == 3 ? "window.close] 메모장" : "volume.set] 35";
        a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : has(b, "새 말이야") ? Play{"그래.\n[ja] [normal]そうね、うん。"} : Play{"응, 해 볼게.\n[ja] [normal]うん、やるわ。\n[task:" + line, 1}; };
        App::Told t; std::thread old([&] { t = a.tell(how == 2 ? "네이버에서 우산 검색해 줘" : how == 3 ? "창 좀 정리해 줘" : "볼륨 35로 해 줘"); });
        for (int i = 0; i < 500 && !d->began; ++i) Sleep(10); a.ctx.dub.cancel(); const ChatResult u = a.tell(next).r; old.join();
        CHECK(u.ok && t.r.ok && t.r.live && t.shown == "응, 해 볼게." && t.r.cut.empty()); CHECK(how == 2 ? t.r.added == "네이버에서 '우산' 검색 화면을 열었어." : t.r.added.empty());
        CHECK(has(t.r.notice, how == 0 ? "작업 완료" : how == 1 ? "작업 안 함" : how == 2 ? "주소: " : "승인 대기")); CHECK(how != 3 || (!t.r.taskJson.empty() && a.ctx.tasks.expire().empty() && has(debugMarkdown(a.ctx), "승인 칸: 누르지 않음")));
    }
}

// PR #172 R2-1: 첫 문장이 나간 뒤 앱이 하는 일은 모두, 시작하기 전에 화면에 알린다. 그동안 진행 줄이 보이고 "멈춤"이 듣는다
struct Tube : yt::Eyes {  // 창이 가려진 가짜 유튜브. free 가 되면 목록이 보인다
    std::atomic<bool> free{false}; std::atomic<int> opens{0}; std::function<void()> onOpen; std::mutex m; std::string at;
    std::string defaultBrowser() override { return "chrome"; }
    bool installed(const std::string&) override { return true; }
    bool open(const std::string& u, const std::string&) override { if (!opens && onOpen) onOpen(); std::lock_guard<std::mutex> lk(m); at = u; ++opens; return true; }
    std::vector<yt::Doc> docs() override { std::lock_guard<std::mutex> lk(m); return at.empty() ? std::vector<yt::Doc>{} : std::vector<yt::Doc>{{"d" + std::to_string(opens), at}}; }
    std::string url(const std::string&) override { std::lock_guard<std::mutex> lk(m); return at; }
    std::vector<yt::Node> nodes(const std::string&) override { std::vector<yt::Node> v; if (free) for (int i = 1; i <= 6; ++i) v.push_back({yt::Kind::Link, "노래 " + std::to_string(i) + " 3분 1" + std::to_string(i) + "초", "https://www.youtube.com/watch?v=abcdefgh00" + std::to_string(i) + "&pp=x"}); return v; }
    bool hidden(const std::string&) override { return !free; }
    bool media(std::vector<yt::Session>& s) override { s.clear(); if (opens > 1) s.push_back({"Chrome", "노래 1", true, 191}); return true; }
};
struct Finder : Desk { CommandContext& c; std::string ask; explicit Finder(CommandContext& x) : c(x) {} bool supports(pc::Action a) const override { return Desk::supports(a) || a == pc::Action::Search; } pc::Found find(pc::Action a, const std::string& w) override { ask = c.work()->ask; return Desk::find(a, w); } };
static void waiting(bool gpt) {
    const auto until = [](const auto& ready) { for (int i = 0; i < 1500 && !ready(); ++i) Sleep(10); return ready(); };
    const auto count = [](const std::string& s, const char* w) { size_t n = 0; for (size_t p = s.find(w); p != std::string::npos; p = s.find(w, p + 1)) ++n; return n; };
    std::vector<std::thread> all;
    for (const int how : {0, 1, 2, 3}) all.emplace_back([=] {  // 0 멈춤, 1 끝까지, 2 그 사이의 새 말, 3 그 사이의 명령
        App a(gpt); auto tube = std::make_shared<Tube>(); auto finder = std::make_shared<Finder>(a.ctx); a.ctx.tasks.use(youtubeExecutor(a.ctx, finder, a.model(), tube));
        a.server.play = [](const std::string& b) { return translating(b) ? Play{"[normal]" + kOther} : has(b, "새 말이야") ? Play{"그래.\n[ja] [normal]そうね、うん。"} : has(b, "노래 3") ? Play{"1"} : Play{"골라 볼게.\n[ja] [normal]選んでみるわ。\n[task:youtube.play] 잔잔한 노래", 1}; };
        App::Told t; std::atomic<int> waits{0}, before{-1}; tube->onOpen = [&] { before = waits.load(); }; std::string shown;
        std::thread old([&] { std::thread reading; t.r = handleInput(a.model(), a.ctx, "유튜브에서 잔잔한 노래 틀어 줘", {}, [&](const LivePiece& p) { if (p.wait) { ++waits; return; } t.shown += p.text; if (p.dub && !t.dub) { t.dub = p.dub; reading = std::thread([&, id = p.dub] { t.read = a.read(id); }); } }); if (reading.joinable()) reading.join(); });
        const auto covered = [&] { return a.ctx.work()->line() == yt::kHiddenNow; };
        CHECK(until(covered)); CHECK(before == 1); CHECK(until([&] { return has(a.voiced(), "選んでみるわ。"); }));  // 이미 나온 첫 문장은 일하는 동안에도 읽는다
        App::Told u; std::thread later;
        if (how == 2) { later = std::thread([&] { u.r = handleInput(a.model(), a.ctx, "새 말이야", {}, [&](const LivePiece& p) { u.shown += p.text; }); }); Sleep(200); CHECK(covered()); }  // 새 말이 기다리는 동안에도 앞 일의 진행 줄이다
        if (how == 3) { CHECK(a.say("/help").ok); a.say("/search 우산"); CHECK(finder->ask == "/search 우산"); CHECK(covered()); }  // 새 명령의 일은 앞 일의 한도와 진행을 쓰지 않는다
        if (how == 1) tube->free = true; else CHECK(a.ctx.work()->stop());
        old.join(); if (later.joinable()) later.join();
        CHECK(t.shown == "골라 볼게." && t.r.ok && t.r.live && waits == 1); CHECK(count(t.r.notice, how == 1 ? "작업 완료" : "작업 안 함") == 1 && tube->opens == (how == 1 ? 2 : 1));
        if (how < 2) CHECK(t.read.played == 1 && a.ctx.work()->line().empty());
        if (how == 2) CHECK(u.r.ok && u.shown == "그래.");
    });
    for (auto& t : all) t.join();
    // 유튜브 말고도 같다: 바로 하는 일, 검색 화면, 승인 칸을 만드는 일, 알림
    struct Look : Desk { std::function<void()> on; pc::Found find(pc::Action a, const std::string& w) override { on(); return Desk::find(a, w); } bool supports(pc::Action a) const override { return Desk::supports(a) || a == pc::Action::WindowClose || a == pc::Action::RemindAdd; } };
    for (const auto& [ask, line] : std::vector<std::pair<std::string, std::string>>{{"볼륨 35로 해 줘", "[task:volume.set] 35"}, {"네이버에서 우산 검색해 줘", "[task:search] 네이버 우산"}, {"창 좀 정리해 줘", "[task:window.close] 메모장"}, {"30분 뒤에 알려 줘", "[remind:+30] 차 마실 시간이야."}}) {
        App a(gpt); auto d = std::make_shared<Look>(); a.ctx.tasks.use(d); a.ctx.placePc = std::make_shared<CommandContext::PlacePc>(); a.ctx.placePc->inner = [](const std::string&) { return false; };
        int waits = 0, before = -1; std::string shown; d->on = [&] { if (before < 0) { before = waits; shown = a.ctx.work()->line(); } }; a.server.play = answering({"응, 해 볼게.\n[ja] [normal]うん、やるわ。\n" + line, 1});
        handleInput(a.model(), a.ctx, ask, {}, [&](const LivePiece& p) { waits += p.wait; }); if (waits != 1 || before != 1 || shown.empty()) { std::printf("FAIL 알림 없이 시작함 %s %d %d\n", line.c_str(), waits, before); ++failures; }
    }
    { App a(gpt); a.server.play = answering({"응.\n[ja] [normal]うん、そうよ。\n[mem:new] 사용자는 저녁에 차를 마신다.", 1}); CHECK(a.tell("안녕").waits == 0); }  // 할 일이 없으면 알리지 않는다
}

// SS-09: 더빙이 꺼졌거나 음성 없는 캐릭터에는 일본어 지시를 보내지 않는다. 한국어는 문장마다 보인다
static void mute(bool gpt) {
    for (int how = 0; how < 3; ++how) {
        App a(gpt); a.server.play = answering({"[scene:none] 창밖을 본다.\n알았어. 바로 열게.\n조금만 기다려.\n[mem:new] 사용자는 저녁에 차를 마신다.", 1});
        const auto off = [&] { if (how == 0) a.ctx.dub.on = false; else if (how == 1) a.ctx.dub.synth = nullptr; else a.cloud->language = a.ollama->language = [] { return std::string("en"); }; }; off(); a.say("안녕"); std::string plain = a.server.sent()[0];
        a.model().clearContext(); a.clear(); App b(gpt); b.server.play = a.server.play; App& c = b; if (how == 0) c.ctx.dub.on = false; else if (how == 1) c.ctx.dub.synth = nullptr; else c.cloud->language = c.ollama->language = [] { return std::string("en"); };
        const App::Told t = c.tell("안녕"); std::string sent = c.server.sent()[0]; if (!gpt) if (const size_t s = sent.find("\"stream\":true"); s != std::string::npos) sent.replace(s, 13, "\"stream\":false");
        CHECK(!has(sent, "[일본어 더빙") && sent == plain); if (how < 2) CHECK(t.pieces == 3 && t.shown == "알았어. 바로 열게.\n조금만 기다려." && t.r.text == t.shown && c.voiced().empty() && c.server.sent().size() == 1 && has(t.r.notice, "차를 마신다"));
        else CHECK(t.r.ok && t.r.text == t.shown && translations(c) == 1 && c.voiced() == kOther);  // 답변 언어가 한국어가 아니면 지금까지처럼 따로 번역해 읽는다
    }
}

// `.` 명령처럼 다 받아 보이는 답(#158)도, 소리가 난 뒤 실패나 길이 한도를 알리면 이미 받은 온전한 일본어 문장까지 읽는다
static void after(bool gpt) {
    for (const char* how : {"error", "length", ""}) {
        App a(gpt); Play p{"응.\n[ja]\n[normal]一つ目の文よ。二つ目の文よ。三つ目の文よ。", 1}; p.hold = "一つ目の文よ。二つ目"; p.go = std::make_shared<std::atomic<bool>>(false); p.fail = how; p.cut = !*how; a.server.play = answering(p);
        const ChatResult r = a.say("길게 말해 줘"); std::thread t([&] { for (int i = 0; i < 300 && a.voiced().empty(); ++i) Sleep(10); *p.go = true; }); const App::Read got = a.read(r.dub); t.join();
        CHECK(r.ok && a.voiced() == "一つ目の文よ。二つ目の文よ。三つ目の文よ。" && got.error.empty() && translations(a) == 0);
    }
}
// 음성 엔진은 조각을 받아 소리로 만드는 일만 한다. 가벼운 음성(Kokoro)의 자리에 다른 엔진을 끼워도 같은 조각이 같은 차례로 간다
struct OtherSynth : Synth { std::mutex m; std::string got; std::string unavailable() override { return {}; } SynthResult synthesize(const std::string& ja, const std::function<bool()>&) override { std::lock_guard<std::mutex> lk(m); got += ja; SynthResult r; r.err = SynthResult::Err::None; r.wav = "RIFF"; return r; } };
static void engines(bool gpt) { App a(gpt); auto other = std::make_shared<OtherSynth>(); a.ctx.dub.synth = other; a.server.play = answering({kLong, 1}); const App::Told t = a.tell("안녕"); CHECK(t.shown == kLongKo && other->got == kLongJa && t.read.played && t.read.error.empty()); }

int main() {
    SetConsoleOutputCP(CP_UTF8);
    splits(); same(); leakWords(); lines(); inside(); names(); early(); checks(); inline_(); endings(); cut(); tail(); sounds(); fuzz();
    std::vector<std::thread> all;  // 앱 한 벌마다 서버와 폴더가 따로다. 두 공급자를 나란히 본다
    for (const bool gpt : {true, false}) all.emplace_back([gpt] { good(gpt); tripped(gpt); spoiled(gpt); leaks(gpt); copied(gpt); kept(gpt); closing(gpt); foreign(gpt); stopped(gpt); held(gpt); tasks(gpt); searching(gpt); busy(gpt); waiting(gpt); mute(gpt); after(gpt); engines(gpt); });
    for (auto& t : all) t.join();
    if (failures) std::printf("실패 %d\n", failures); else std::printf("모두 통과\n");
    return failures != 0;
}
