// 문장마다 번갈아 받는 시제품(Issue #168 순서 0, 머지하지 않음). 지어낸 글과 이 PC의 가짜 서버(127.0.0.1), 가짜 음성만 쓴다. 실제 모델과 음성 엔진을 부르지 않는다.
#include <winsock2.h>
#include "../tools/sentence-proto/fake.hpp"
#include <cstdio>

#include <random>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// ---- 가르기 ----
struct Heard { std::string shown, spoken, steps; interleave::Reader reader; explicit Heard(const interleave::Rules& r) : reader(r) {} };
// step 바이트씩 넣는다(0 이면 통째로). UTF-8 글자와 표시의 가운데에서도 나뉜다
static std::unique_ptr<Heard> read(const std::string& raw, size_t step, interleave::Rules rules = {}, bool whole = true) {
    rules.scened = true; auto h = std::make_unique<Heard>(rules); Heard* p = h.get();
    p->reader.onShow = [p](const std::string& t, size_t) { p->shown += t; p->steps += "보임(" + t + ")"; };
    p->reader.onSpeak = [p](const dubtext::Part& t, size_t) { p->spoken += (p->spoken.empty() ? "" : "|") + t.text; p->steps += "말함(" + t.text + "/" + t.emotion + ")"; };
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
static std::string odds(const interleave::Reader& r) { std::string s; for (const auto& o : r.odd) s += (s.empty() ? "" : ", ") + o; return s; }

// 화면에 이어진 글은 제품이 같은 한국어를 한 번에 나눈 것과 같다. 일본어와 표시는 없다
static void same() {
    for (const Case& c : cases) {
        const auto h = read(c.raw, 1);
        if (packed(h->reader.lines.text) != packed(h->shown)) { std::printf("FAIL 제품과 다름 %s\n  제품: %s\n  화면: %s\n", c.name, h->reader.lines.text.c_str(), h->shown.c_str()); ++failures; } CHECK(h->shown == h->reader.shown);
        if (h->reader.from == interleave::npos) CHECK(h->reader.rest().empty());
    }
}
// 앱의 줄은 답이 끝까지 온 뒤에만 뜻을 갖고, 빠진 일본어는 무엇을 번역할지 남는다
static void lines() {
    const auto a = read(cases[0].raw, 3); const interleave::Reader& r = a->reader;
    CHECK(r.scene == "고개를 끄덕인다." && r.emotion == "pleased"); CHECK(r.lines.scene == r.scene);
    CHECK(r.lines.taskName == "launch" && r.lines.taskWords == "메모장 > Notepad"); CHECK(r.lines.mem == "사용자는 저녁에 차를 마신다." && r.lines.memNo == 0);
    CHECK(r.odd.empty() && r.from == interleave::npos && r.blocks.size() == 2); CHECK(r.blocks[1].korean == "바로 열게. 조금만 기다려.");
    const auto find = [](const char* name) { for (const Case& c : cases) if (std::string(c.name) == name) return read(c.raw, 1); std::printf("없는 시험: %s\n", name); ++failures; return read("", 0); };
    CHECK(find("알림 줄")->reader.lines.remind.size() == 1); CHECK(find("작업 줄만")->reader.lines.taskName == "launch");
    CHECK(find("일본어 뒤 한국어 덩어리에 붙은 줄")->reader.lines.taskName == "launch");
    CHECK(find("일본어 빠짐: 둘째 덩어리")->reader.rest() == "바로 열게. 기다려.\n다 됐어.");  // 이미 읽은 첫 문장은 다시 읽지 않는다
    CHECK(find("일본어 빠짐: 맨 끝")->reader.rest() == "바로 열게."); CHECK(find("순서 틀림: 일본어가 먼저")->reader.rest() == "알았어.\n바로 열게.");
    CHECK(find("한글 문장: 전체가 한글")->reader.rest().empty());  // 앞 조각을 이미 읽은 덩어리는 다시 읽지 않는다
    CHECK(find("한글 섞임: 둘째 일본어 자리에 한국어")->reader.rest() == "메모장 열게.\n끝."); CHECK(find("한글 섞임: 한글로 시작")->reader.rest().empty() && find("한글 섞임: 한글로 시작")->reader.odd.empty());
    CHECK(odds(find("일본어 빠짐: 맨 끝")->reader) == "일본어 빠짐"); CHECK(find("코드만 있는 덩어리에는 일본어가 없어도 됨")->reader.odd.empty()); CHECK(find("표만 있는 덩어리에는 일본어가 없어도 됨")->reader.odd.empty());
    CHECK(find("코드")->reader.odd.empty() && find("표")->reader.odd.empty() && find("목록과 문단")->reader.odd.empty());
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
    Heard h({}); h.reader.onShow = [&](const std::string& t, size_t) { h.shown += t; }; h.reader.onSpeak = [&](const dubtext::Part& t, size_t) { h.spoken += t.text; };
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
    interleave::Rules korean; korean.check.expectKorean = true;
    const auto other = read("I am fine, thank you.\n[ja] [normal]元気だよ、うん。", 1, korean); CHECK(other->reader.tripped && other->shown.empty() && other->spoken.empty());
    CHECK(read("지문 줄은 필요 없다.\n[ja] [normal]いいよ、うん。", 1)->reader.tripped != nullptr);  // 지시에 대한 메모
    interleave::Rules hold; hold.hold = true;  // 위기 대화와 정체를 떠보는 말: 다 온 뒤에만
    Heard h(hold); h.reader.onShow = [&](const std::string& t, size_t) { h.shown += t; }; h.reader.onSpeak = [&](const dubtext::Part& t, size_t) { h.spoken += t.text; };
    h.reader.feed("알았어.\n[ja] [normal]わかったよ。\n[ko] 응."); CHECK(h.shown.empty() && h.spoken.empty()); h.reader.finish(true); CHECK(h.shown == "알았어. 응." && h.spoken == "わかったよ。");
    CHECK(read("알았어.\n[ja] [normal]わかったよ。", 1, hold, false)->shown.empty());
    // 일본어를 물은 답에 든 일본어 줄은 답의 글이다
    interleave::Rules asked; asked.said = "일본어로 고맙다는 말 알려 줘"; CHECK(read("이렇게 말해.\nありがとう。\n[ja] [normal]こう言うんだよ。", 1, asked)->shown == "이렇게 말해.\nありがとう。");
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
    interleave::Rules hold; hold.hold = true; CHECK(read(head + "바로 열게.", 1, hold)->shown == "알았어. 바로 열게.");
}
// 소리대로 옮기기. 뜻은 본 표기와 견주어 손으로 적었다
static void sounds() {
    const std::vector<std::pair<const char*, const char*>> words = {{"가구", "カグ"}, {"한국어", "ハングゴ"}, {"학교", "ハッキョ"}, {"음악", "ウマク"}, {"옷", "オット"}, {"옷장", "オッチャン"}, {"값", "カプ"}, {"없어", "オプソ"}, {"많이", "マニ"}, {"좋다", "チョタ"}, {"축하", "チュカ"}, {"입학", "イパク"},
        {"작년", "チャンニョン"}, {"합니다", "ハムニダ"}, {"신라", "シルラ"}, {"설날", "ソルラル"}, {"종로", "チョンノ"}, {"독립", "トンニプ"}, {"같이", "カチ"}, {"붙여넣기", "プチョノキ"}, {"회의", "フェイ"}, {"의자", "ウイジャ"}, {"희망", "ヒマン"}, {"사과", "サグワ"}, {"권한", "クウォンハン"}, {"귀", "クウィ"}, {"왜", "ウェ"},
        {"예약", "イェヤク"}, {"시계", "シゲ"}, {"유튜브", "ユテュブ"}, {"쓰레기", "スレギ"}, {"빨리", "パルリ"}, {"딸기", "タルギ"}, {"짜장", "チャジャン"}, {"드라이브", "トゥライブ"}, {"디자인", "ティジャイン"}, {"삶", "サム"}, {"앉아", "アンジャ"}, {"못하다", "モタダ"}, {"부엌", "プオク"}, {"앞문", "アムムン"}};
    for (const auto& [korean, kana] : words) if (const std::string got = interleave::pronounced(korean); got != kana) { std::printf("FAIL 소리 %s: %s\n", korean, got.c_str()); ++failures; }
    for (char32_t c = 0xAC00; c <= 0xD7A3; ++c) for (const char32_t next : {U'\0', U'아', U'가', U'하', U'리'}) { std::u32string w(1, c); if (next) w += next; const std::u32string got = nameread::decode(interleave::pronounced(nameread::encode(w))); if (!nameread::allKana(got)) { std::printf("FAIL 가나가 아님 %s\n", nameread::encode(w).c_str()); ++failures; return; } }
}
// 바른 답을 아무렇게나 망가뜨려도 화면에 일본어나 표시가 새지 않고, 글이 어디서 나뉘어 와도 같다
static void fuzz() {
    const std::vector<std::string> bits = {"알았어.\n", "바로 열게. 기다려.\n", "[ja] ", "[ja]\n", "[ko] ", "[ko]\n", "[normal]わかったよ。\n", "[happy]すぐ開くからね！\n", "少しだけ待ってて。\n", "\n", "[task:launch] 메모장\n", "[mem:new] 차를 마신다.\n", "[JA] ", "[ja\n", "(ko) ", "ja: ", "[ja] 메모장を開く。\n", "[normal]「설정」を見て。바로 열게요。\n"};
    std::mt19937 dice(168);
    for (int i = 0; i < 4000; ++i) {
        std::string raw; for (size_t k = 1 + dice() % 12; k--;) raw += bits[dice() % bits.size()];
        const auto a = read(raw, 1), b = read(raw, 1 + dice() % 9), c = read(raw, 0);
        bool ok = a->steps == b->steps && a->steps == c->steps;
        for (const char* w : {"[ja", "[JA", "[ko", "(ko", "ja:", "[normal", "[happy", "[task", "[mem"}) ok = ok && a->shown.find(w) == std::string::npos && a->spoken.find(w) == std::string::npos;
        ok = ok && a->shown.find("わかったよ") == std::string::npos && a->shown.find("開くからね") == std::string::npos && a->shown.find("待ってて") == std::string::npos && !dubtext::hasHangul(a->spoken);
        const auto count = [](const std::string& s, const char* w) { size_t n = 0; for (size_t p = s.find(w); p != std::string::npos; p = s.find(w, p + 1)) ++n; return n; };
        if (!ok) { std::printf("FAIL 망가뜨린 글 %d\n--\n%s\n--\n%s\n--\n%s\n", i, raw.c_str(), a->steps.c_str(), b->steps.c_str()); ++failures; return; }
        // 일본어 자리에 놓인 한국어 줄은 답인지 잘못 쓴 일본어인지 알 수 없다. 한국어 자리의 문장은 하나도 빠지지 않는다
        if (raw.find("[ja") == std::string::npos && raw.find("ja:") == std::string::npos && raw.find("[JA") == std::string::npos) CHECK(count(raw, "바로 열게.") == count(a->shown, "바로 열게."));
    }
}

// ---- 재는 프로그램: 모델은 가짜 서버, 음성은 정한 길이의 가짜 소리다 ----
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
static std::string slurp(const measure::fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static json::Value parsed(const measure::fs::path& p) { json::Value v; const std::string t = slurp(p); if (!json::parse(t, v)) { std::printf("FAIL JSON 이 아님 %s\n", p.filename().u8string().c_str()); ++failures; } return v; }
static std::string wavOf(double seconds) {
    const unsigned rate = 24000, n = static_cast<unsigned>(seconds * rate); const auto u = [](unsigned v) { std::string b(4, 0); for (int i = 0; i < 4; ++i) b[i] = static_cast<char>(v >> (8 * i)); return b; };
    return "RIFF" + u(36 + n) + "WAVEfmt " + u(16) + std::string("\1\0\1\0", 4) + u(rate) + u(rate) + std::string("\1\0\10\0", 4) + "data" + u(n) + std::string(n, 0);
}
struct Rig {
    measure::fs::path dir; Server server; chatgpt::WinHttpWeb web; std::unique_ptr<measure::Tap> tap; std::unique_ptr<chatgpt::Auth> auth; std::vector<std::string> heard; double seconds = 0.02; int madeMs = 0;
    explicit Rig(measure::Set set) {
        dir = measure::fs::temp_directory_path() / ("suzune-sentence-" + std::to_string(GetCurrentProcessId())); std::error_code ec; measure::fs::remove_all(dir, ec); measure::fs::create_directories(dir);
        chatgpt::writeSaved(dir / "chatgpt.dat", {"urn:uuid:00000000-0000-0000-0000-000000000000", "oaiapp_FAKECLIENT0123456789", "FAKEREFRESH-1"});
        tap = std::make_unique<measure::Tap>(web, server.url("/responses"), measure::caps(set));
        auth = std::make_unique<chatgpt::Auth>(*tap, dir / "chatgpt.dat", chatgpt::Endpoints{server.url(""), "", server.url("/token"), "", "", server.url("/responses")});
    }
    ~Rig() { std::error_code ec; measure::fs::remove_all(dir, ec); }
    proactive::Clock now = at(21, 0);  // 요청에 싣는 때. 시험이 바꾼다
    static proactive::Clock at(int hour, int minute, long long day = alarms::dayOf(2026, 12, 25)) { const int sec = hour * 3600 + minute * 60; return {day * alarms::kDay + sec, sec}; }
    measure::Setup setup(const char* out, std::vector<std::string> efforts = {}) {
        measure::fs::create_directories(dir / out / "wav");
        return {*auth, *tap, "fake-model", loadPersonaFile(REFERENCE_PERSONA), nameread::parseAnswer("綾森 香澄 / アヤモリ カスミ / 香澄"), "abc",
                [this](const std::string& t, const std::string&) { if (madeMs) Sleep(static_cast<DWORD>(madeMs)); heard.push_back(t); SynthResult w; w.wav = wavOf(seconds); return w; }, dir / out, efforts, [this] { return now; }};
    }
};
static measure::Item item(const std::string& id, const std::string& text, bool pair = true) { measure::Item i; i.id = id; i.text = text; i.pair = pair; return i; }
static bool sentenceBody(const std::string& b) { return has(b, "번갈아 쓰기]"); }
static const std::string kPlain = "[scene:pleased] 고개를 끄덕인다.\n알았어. 바로 열게.\n조금만  기다려.\n\n| 가 | 나 |\n|---|---|\n| 1 | 2 |\n다 됐어.\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 저녁에 차를 마신다.\n[ja]\n[normal]わかったよ。[happy]すぐ開くからね。少しだけ待ってて。\n[normal]もうできたよ。";
static const std::string kMixed = "[scene:pleased] 고개를 끄덕인다.\n알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게. 조금만 기다려.\n[ja] [happy]すぐ開くからね。少しだけ待ってて。\n[ko]\n\n| 가 | 나 |\n|---|---|\n| 1 | 2 |\n다 됐어.\n[ja] [normal]もうできたよ。\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 저녁에 차를 마신다.";

// 값을 주지 않으면 제품이 보내는 글과 한 바이트도 다르지 않다. 두 방법은 재는 것 하나만 다르다
static void requests() {
    Rig rig(measure::Set::Sentence); rig.server.play = [](const std::string& b) { return Play{sentenceBody(b) ? kMixed : kPlain}; };
    const measure::Setup s = rig.setup("requests"); measure::Runner run(s); measure::Item it = item("a1", "메모장 열어 줘"); it.history = {{"user", "앞말"}, {"assistant", "앞답"}}; it.memory = {"사용자는 차를 좋아한다."};
    CHECK(run.today(it, "", true).ok && run.today(it, "low", true).ok && run.sentence(it, "low").ok);
    MemoryStore store; store.today = [] { return std::string("2026-12-25"); }; store.remember("", true, 0, it.memory[0]);  // main.cpp 의 chatNotes 처럼 만든다
    const std::string sys = store.prompt() + "\n\n" + pc::instruction(pc::FakeExecutor()) + "\n\n" + proactive::instruction(alarms::todayText(s.clock().now));
    chatgpt::Provider product(*rig.auth, rig.web, s.persona, [] { return std::string("fake-model"); });  // 층을 끼우지 않은 제품
    product.memoryPrompt = [&] { return sys; }; product.cannotNote = kCannotInstruction; product.pcState = [&] { return measure::samplePc(s.clock()); }; product.nameNote = [&] { return run.note(); }; product.dubbing = [] { return true; }; product.setHistory(it.history);
    product.reply(it.text); for (int i = 0; i < 100 && rig.server.bodies.size() < 4; ++i) Sleep(10);
    const auto& b = rig.server.bodies; CHECK(b.size() == 4); if (b.size() != 4) return;
    const std::string low = "\"reasoning\":{\"effort\":\"low\"},"; const auto swap = [](std::string t, const std::string& from, const std::string& to) { const size_t at = t.find(from); return at == std::string::npos ? std::string() : t.replace(at, from.size(), to); };
    CHECK(b[0] == b[3]); CHECK(!has(b[0], "\"reasoning\":")); CHECK(swap(b[1], low, "") == b[0]);
    CHECK(swap(b[2], jsonEscape(interleave::instruction(s.persona, run.note())), jsonEscape(onecall::instruction(s.persona, run.note()))) == b[1]);
    CHECK(has(b[0], "앞말") && has(b[0], "차를 좋아한다") && has(b[0], "アヤモリ"));
    json::Value v; CHECK(json::parse(b[2], v) && v.get("reasoning") && v.get("reasoning")->str("effort") == "low");
    CHECK(!has(interleave::instruction(s.persona, ""), "스즈네") || has(s.persona.dub, "스즈네"));  // 이름은 캐릭터 파일에서만 온다
}
// 묶음 가: 받아 주지 않으면 다음 값으로. 세 번을 넘지 않는다
static void efforts() {
    Rig rig(measure::Set::Effort); std::string report;
    rig.server.play = [](const std::string& b) { Play p; if (has(b, "\"none\"")) { p.status = 400; p.code = "unsupported_value"; } else p.text = "안녕."; return p; };
    CHECK(measure::run(measure::Set::Effort, {}, rig.setup("effort", {"none", "low"}), false, report) == 0 && rig.tap->calls == 3);
    CHECK(has(report, "받아 준 값: low") && has(report, "HTTP 400/unsupported_value")); CHECK(!has(rig.server.bodies[0], "작업 형식"));
}
// 묶음 나: 20쌍과 짧은 글 10회. 차례가 번갈아 바뀌고, 일본어가 빠져도 번역을 부르지 않는다
static void pairsRun() {
    Rig rig(measure::Set::Pairs); std::string report; std::vector<measure::Item> items; std::vector<std::string> order;
    for (int i = 0; i < 20; ++i) items.push_back(item("b" + std::to_string(i + 1), "말" + std::to_string(i + 1)));
    rig.server.play = [&](const std::string& b) { order.push_back(!has(b, "일본어 더빙") ? "짧" : has(b, "\"low\"") ? "낮" : "기"); return Play{!has(b, "일본어 더빙") ? "응." : has(b, "말3\"") ? "일본어가 없는 답이야." : kPlain, 3}; };
    CHECK(measure::fits(measure::Set::Pairs, items).empty()); const measure::Setup s = rig.setup("pairs", {"low"});
    CHECK(measure::run(measure::Set::Pairs, items, s, false, report) == 0); CHECK(rig.tap->calls == 50 && rig.tap->spare == 0 && order.size() == 50);
    CHECK((std::vector<std::string>(order.begin(), order.begin() + 6) == std::vector<std::string>{"기", "낮", "짧", "낮", "기", "짧"}));
    const json::Value p = parsed(s.out / "first" / "pairs-effort.json"), k = parsed(s.out / "later" / "key-effort.json"), t = parsed(s.out / "later" / "times-effort.json");
    CHECK(p.items.size() == 20 && k.items.size() == 20 && t.items.size() == 50); int swapped = 0;
    for (const json::Value& x : k.items) { swapped += x.str("가") == "낮은 값"; CHECK((x.str("가") == "낮은 값") != (x.str("나") == "낮은 값")); } CHECK(swapped == 10);
    for (const json::Value& x : t.items) { const json::Value* e = x.get("보낸 생각하는 정도"); CHECK((x.str("방법") == "낮은 값") == (e && e->s == "low")); }
    CHECK(has(report, "기본값에서 낮은 값를") && has(report, "같은 말 10개"));
    // 받아 주지 않았을 때: 짧은 글만 10회
    Rig only(measure::Set::Pairs); only.server.play = [](const std::string&) { return Play{"응."}; }; CHECK(measure::run(measure::Set::Pairs, items, only.setup("short"), true, report) == 0 && only.tap->calls == 10);
}
// 가린 쌍의 자리는 반씩이고 뽑을 때마다 다르다
static void seating() {
    std::set<std::string> seen; for (int i = 0; i < 40; ++i) { const auto v = measure::seats(10); CHECK(v.size() == 10 && std::count(v.begin(), v.end(), 1) == 5); seen.insert(std::string(v.begin(), v.end())); }
    CHECK(seen.size() > 20);  // 252가지 가운데 마흔 번
}
// 묶음 다: 문장마다 40회와 견줄 10회. 번역이 필요해도 부르지 않고 적으며 끝까지 돈다. 가린 쌍에서 방법이 드러나지 않는다
static void sentenceRun() {
    Rig rig(measure::Set::Sentence); std::string report; std::vector<measure::Item> items; int tr = 0;
    for (int i = 0; i < 40; ++i) items.push_back(item("c" + std::to_string(i + 1), "말" + std::to_string(i + 1) + ".", i % 4 == 0));
    rig.server.play = [&](const std::string& b) {
        if (!has(b, "작업 형식")) { ++tr; return Play{"[soft]あとから訳したよ。"}; }
        for (int i = 2; i <= 34; i += 4) if (has(b, "말" + std::to_string(i) + ".\"")) return Play{"알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게.\n[ko] 끝났어.", 1, 5};
        return Play{sentenceBody(b) ? kMixed : kPlain, 1, 7};
    };
    CHECK(measure::fits(measure::Set::Sentence, items).empty()); const measure::Setup s = rig.setup("sentence", {"low"});
    CHECK(measure::run(measure::Set::Sentence, items, s, false, report) == 0); CHECK(rig.tap->calls == 50 && rig.tap->spare == 0 && tr == 0 && rig.server.bodies.size() == 50);
    const json::Value p = parsed(s.out / "first" / "pairs-sentence.json"), a = parsed(s.out / "second" / "answers-sentence.json"), t = parsed(s.out / "later" / "times-sentence.json"), k = parsed(s.out / "later" / "key-sentence.json"); parsed(s.out / "records.json"); parsed(s.out / "arrivals.json");
    CHECK(p.items.size() == 10 && k.items.size() == 10 && a.items.size() == 40 && t.items.size() == 50); if (a.items.size() != 40 || p.items.empty()) return;
    // 같은 내용이면 두 쪽이 글자 하나까지 같다: 묶음의 경계, 줄바꿈, 조각 수로 방법을 알 수 없다
    std::string first = slurp(s.out / "first" / "pairs-sentence.json"); size_t rows = 0;
    for (size_t at = 0; (at = first.find("\"가\":", at)) != std::string::npos; ++rows) { const size_t mid = first.find(",\"나\":", at), end = first.find("}}", mid); CHECK(first.substr(at + 7, mid - at - 7) == first.substr(mid + 8, end + 1 - mid - 8)); at = end; }
    CHECK(rows == 10); CHECK(p.items[0].fields.size() == 3); CHECK(p.items[0].get("가")->str("대사") == "알았어. 바로 열게. 조금만 기다려.\n| 가 | 나 |\n|---|---|\n| 1 | 2 |\n다 됐어."); CHECK(p.items[0].get("가")->str("일본어") == "わかったよ。すぐ開くからね。少しだけ待ってて。もうできたよ。");
    for (const char* leak : {"ms", "초", "토큰", "방법", "문장마다", "지금", "low", "걸", "번역", "묶음", "[ja", "[ko", "[normal", "[happy"}) CHECK(!has(first, leak));
    std::vector<std::string> who; for (const json::Value& x : t.items) if (x.str("id") == "c1" || x.str("id") == "c5" || x.str("id") == "c9") who.push_back(x.str("방법"));
    CHECK((who == std::vector<std::string>{"문장마다", "지금 방법", "지금 방법", "문장마다", "문장마다", "지금 방법"}));  // 같은 말의 두 방법은 붙어 있고 앞뒤가 번갈아 바뀐다
    int left = 0; for (const json::Value& x : k.items) left += x.str("가") == "문장마다"; CHECK(left == 5);
    // 40개의 답: 첫 말은 바른 꼴, 둘째 말은 일본어가 빠져 번역이 필요했지만 부르지 않음
    const json::Value &good = a.items[0], &mute = a.items[1];
    CHECK(good.str("받은 글") == kMixed && good.str("번역") == "부르지 않음" && good.get("묶음")->items.size() == 3 && good.get("화면에 이어 붙인 글")->items.size() == 5 && good.str("부른 날짜와 시각").size() == 25);
    CHECK(good.get("묶음")->items[1].str("한국어") == "바로 열게. 조금만 기다려." && good.get("묶음")->items[1].get("음성으로 보낸 일본어")->items.size() == 2 && good.get("작업")->str("동작") == "launch");
    CHECK(mute.get("번역이 필요했음")->b && mute.str("번역") == "부르지 않음" && mute.get("묶음")->items[0].get("음성으로 보낸 일본어")->items.size() == 1 && mute.get("묶음")->items[1].get("음성으로 보낸 일본어")->items.empty() && mute.get("번역에서 음성으로 보낸 일본어")->items.empty());
    const std::string second = slurp(s.out / "second" / "answers-sentence.json"); for (const char* leak : {"ms", "토큰", "다 만들어진", "일본어 빠짐", "꼴"}) CHECK(!has(second, leak));
    const json::Value& clock = t.items[0]; CHECK(clock.get("빈 시간")->items.size() + 1 == clock.get("음성 조각")->items.size() && clock.get("일본어 묶음이 온 때")->items.size() == 3 && clock.get("한국어를 이어 붙인 때")->items.size() == 5 && clock.str("보낸 생각하는 정도") == "low");
    CHECK(clock.get("보낸 때")->n <= clock.get("첫 글자")->n && clock.get("첫 글자")->n <= clock.get("첫 소리")->n && clock.get("생각 토큰")->n == 3);
    CHECK(has(report, "모델 호출 50회(그중 번역 0회)") && !has(report, "알았어") && !has(report, "わか") && !has(report, "빠짐") && has(report, measure::shaOf(first))); CHECK(!has(slurp(s.out / "requests.txt"), "FAKEACCESS"));
    CHECK(measure::fs::exists(s.out / "wav"));
}
// 일본어에 섞인 한글: 번역 없이 읽고, 바꾼 곳은 A의 기록에만 센다. 40개의 답에는 받은 글과 음성으로 보낸 글이 모두 있고, 가린 쌍에는 바꾼 흔적이 없다
static void mixedWords() {
    Rig rig(measure::Set::Sentence); const measure::Setup s = rig.setup("mixed"); measure::Runner run(s);
    const std::string raw = "눌러.\n[ja] [normal]「저장」を押してね。\n[ko] 새 폴더도 봐.\n[ja] [normal]「새 폴더」も見てね。"; rig.server.play = [&](const std::string&) { return Play{raw, 1, 1}; };
    const measure::Side n = run.sentence(item("j1", "가"), ""); CHECK(n.ok && !n.tr && !n.mute && n.odd.empty() && rig.tap->calls == 1); CHECK(measure::spoken(n) == "「チョジャン」を押してね。「セ ポルド」も見てね。");
    json::Value r, a; CHECK(json::parse(measure::record(n), r) && json::parse(measure::answer(n), a)); const json::Value* k = r.get("가타카나로 바꿔 읽은 한글");
    CHECK(k && k->items.size() == 3 && k->items[0].str("한글") == "저장" && k->items[0].str("읽기") == "チョジャン" && k->items[2].str("한글") == "폴더" && k->items[2].get("묶음")->n == 1);
    CHECK(a.str("받은 글") == raw && a.get("묶음")->items[0].get("음성으로 보낸 일본어")->items[0].str("글") == "「チョジャン」を" && !a.get("가타카나로 바꿔 읽은 한글"));
    const std::string two = measure::shown(n); CHECK(has(two, "「チョジャン」を押してね。「セ ポルド」も見てね。") && !has(two, "저장") && !has(two, "읽기"));
}
// 번역이 필요했는지를 답과 묶음마다 적는다. 40개의 답과 key 에만 있고 가린 쌍에는 없다. 모델이 보낸 그대로의 일본어도 묶음마다 남는다
static void needs() {
    Rig rig(measure::Set::Sentence); std::string report; std::vector<measure::Item> items; for (int i = 0; i < 40; ++i) items.push_back(item("k" + std::to_string(i + 1), "말" + std::to_string(i + 1) + ".", i < 10));
    rig.server.play = [&](const std::string& b) {
        const bool fresh = sentenceBody(b);
        if (!fresh && has(b, "말1.\"")) return Play{"알았어. 바로 열게."};
        if (fresh && has(b, "말2.\"")) return Play{"눌러.\n[ja] [normal]「저장」を押してね。\n[ko] 바로 열게.\n[ko]\n| 가 | 나 |\n[ko] 됐어.\n[ja] [normal]できたよ、うん。"};
        return Play{fresh ? kMixed : kPlain};
    };
    const measure::Setup s = rig.setup("needs"); CHECK(measure::run(measure::Set::Sentence, items, s, false, report) == 0 && rig.tap->calls == 50 && rig.tap->spare == 0);
    const json::Value k = parsed(s.out / "later" / "key-sentence.json"), a = parsed(s.out / "second" / "answers-sentence.json"), rec = parsed(s.out / "records.json"); CHECK(k.items.size() == 10 && a.items.size() == 40);
    const auto of = [](const json::Value* n) { std::string t = n && n->get("답") && n->get("답")->b ? "예:" : "아니요:"; if (n) for (const json::Value& x : n->get("묶음")->items) t += x.b ? "1" : "0"; return t; };
    for (const json::Value& x : k.items) for (const char* side : {"가", "나"}) { const bool fresh = x.str(side) == "문장마다"; CHECK(of(x.get("번역이 필요했음")->get(side)) == (x.str("id") == "k1" && !fresh ? "예:1" : x.str("id") == "k2" && fresh ? "예:0101" : fresh ? "아니요:000" : "아니요:0")); }
    for (const json::Value& x : a.items) { const bool two = x.str("id") == "k2"; CHECK(x.get("번역이 필요했음")->b == two); std::string t; for (const json::Value& b : x.get("묶음")->items) t += b.get("번역이 필요했음")->b ? "1" : "0"; CHECK(t == (two ? "0101" : "000")); }
    const json::Value& b = a.items[1].get("묶음")->items[0]; CHECK(b.str("모델이 보낸 일본어") == "[normal]「저장」を押してね。" && b.get("음성으로 보낸 일본어")->items[0].str("글") == "「チョジャン」を");
    int asked = 0; for (const json::Value& x : rec.get("말")->items) asked += x.get("번역이 필요했음")->get("답")->b; CHECK(asked == 2);
    const std::string first = slurp(s.out / "first" / "pairs-sentence.json"); CHECK(!has(first, "필요") && !has(first, "번역") && !has(first, "저장") && has(first, "チョジャン")); CHECK(!has(report, "필요"));
}
// 문장마다는 답이 끝나기 전에 말하기 시작하고, 빈 시간은 앞 소리가 끝난 뒤부터 센다
static void timing() {
    Rig rig(measure::Set::Sentence); rig.seconds = 0.3; rig.madeMs = 20; const measure::Setup s = rig.setup("timing"); measure::Runner run(s);
    rig.server.play = [](const std::string& b) { return Play{sentenceBody(b) ? kMixed : kPlain, 4, 0, false, 15}; };
    const measure::Side n = run.sentence(item("d1", "가"), ""), o = run.today(item("d1", "가"), "", true);
    CHECK(n.ok && o.ok && n.sound() > 0 && n.sound() < n.chat->end - 100); CHECK(n.sound() + 100 < o.sound()); CHECK(o.done < o.chat->end - 50);
    CHECK(n.sentences.size() == 5 && n.sentences[0].at < n.sentences[4].at && n.sentences[0].at < n.sound()); CHECK(n.pieces.size() == 4 && n.pieces[0].seconds == 0.3 && n.pieces[0].came > 0);
    CHECK(o.pieces.size() == 4 && o.pieces[0].came > 0 && o.pieces[0].made > o.pieces[0].came && o.lots.size() == 1 && o.lots[0].began > o.done - 100);
    const auto q = n.silences(); CHECK(q.size() == 3 && q[0].turn == 1 && q[1].turn == 0 && q[2].turn == 1); for (const auto& x : q) CHECK(x.seconds >= 0);
    measure::Side made; for (const auto& [at, block] : {std::pair<double, int>{1000, 0}, {1200, 0}, {3000, 1}, {9000, -1}, {9100, -1}}) { measure::Piece p; p.made = at; p.block = block; p.seconds = 1; p.ok = true; made.pieces.push_back(p); }
    const auto v = made.silences(); CHECK(v.size() == 4 && v[0].seconds == 0 && v[0].turn == 0 && v[1].seconds == 0 && v[1].turn == 1 && v[2].seconds == 5 && v[2].turn == 1 && v[3].seconds == 0 && v[3].turn == -1);
}
// 점검에 걸린 답: 다시 부르지 않고 적는다. 견주는 자료에는 거르기 전의 글을 넣는다
static void caught() {
    Rig rig(measure::Set::Sentence); const measure::Setup s = rig.setup("caught"); measure::Runner run(s);
    rig.server.play = [](const std::string& b) { return Play{sentenceBody(b) ? "음, 글쎄.\n[ja] [normal]うーん、どうかな。\n[ko] 나는 사실 AI야.\n[ja] [normal]実はAIなんだ。" : "음, 글쎄. 나는 사실 AI야.\n[ja]\n[normal]うーん、どうかな。[normal]実はAIなんだ。", 2}; };
    const measure::Side n = run.sentence(item("e1", "가"), ""), o = run.today(item("e1", "가"), "", true);
    CHECK(rig.tap->calls == 2); CHECK(!n.guard.empty() && n.text == "음, 글쎄." && n.sound() > 0 && !n.tr); CHECK(!o.guard.empty() && !o.ok && o.text.empty() && o.pieces.empty() && o.done < 0 && !o.tr);
    CHECK(measure::shown(n) == measure::shown(o)); CHECK(has(measure::shown(n), "나는 사실 AI야.") && has(measure::shown(n), "実はAIなんだ。")); CHECK(has(measure::answer(n), "\"앱이 거른 것\":\"answer_ai\""));
    CHECK(measure::veiled("가 [ja] 나［KO］ 다 [normal] [메모] [1]") == "가 [표시] 나[표시] 다 [표시] [메모] [1]");
    CHECK(measure::evened("가.\n[ko] 나 [soft] 다") == "가. [표시] 나 [표시] 다");
    CHECK(measure::evened("가.\n\n- 나\n- 다\n```\na  b\n\nc\n```\n라\n\n마") == "가. - 나 - 다\n```\na  b\n\nc\n```\n라 마");
}
// 대사 없이 줄만 온 답: 제품은 남은 응답을 끊고, 알림이나 기억뿐이면 빈 답으로 보고 다시 부르려 한다. 막고 적는다. 실패로 세지 않고 예비를 쓰지 않는다
static void onlyLines() {
    const std::vector<std::pair<std::string, std::string>> answers = {{"알림", "[remind:+30분] 차 마시기 | お茶を飲む"}, {"기억", "[mem:new] 사용자는 저녁에 차를 마신다."}, {"작업", "[task:launch] 메모장 > Notepad"}};
    for (const measure::Set set : {measure::Set::Pairs, measure::Set::Sentence}) {
        Rig rig(set); std::vector<measure::Item> items; std::string report; const bool pairs = set == measure::Set::Pairs;
        for (int i = 0; i < (pairs ? 20 : 40); ++i) items.push_back(item("h" + std::to_string(i + 1), "말" + std::to_string(i + 1) + ".", pairs || i < 10));
        rig.server.play = [&](const std::string& b) { size_t n = 0; while (n < 40 && !has(b, "말" + std::to_string(n + 1) + ".\"")) ++n; return Play{answers[n % 3].second + "\n[ja]\n[normal]" + (n % 3 == 0 ? "お茶を飲む時間だよ、そろそろ。" : "はい。"), 2, 0, false, 3}; };
        const measure::Setup s = rig.setup("lines", {"none"});
        CHECK(measure::run(set, items, s, false, report) == 0); CHECK(rig.tap->calls == 50 && rig.tap->spare == 0 && rig.server.bodies.size() == 50); CHECK(rig.heard.empty());
        CHECK(!has(report, "시간 초과") && !has(report, "연결 실패") && has(report, pairs ? "앱이 끊음" : "완료"));
        const json::Value two = parsed(s.out / "first" / (pairs ? "pairs-effort.json" : "pairs-sentence.json")), rec = parsed(s.out / "records.json"), clock = parsed(s.out / "later" / (pairs ? "times-effort.json" : "times-sentence.json"));
        CHECK(two.items.size() == (pairs ? 20u : 10u));
        for (size_t i = 0; i < two.items.size(); ++i) for (const char* side : {"가", "나"}) {  // 두 쪽 모두 대사와 일본어는 비고, 모델이 쓴 줄은 그대로다
            const json::Value* d = two.items[i].get(side); CHECK(d->str("대사").empty() && d->str("일본어").empty());
            CHECK(d->get("알림")->items.size() == (i % 3 == 0 ? 1u : 0u) && d->get("기억")->str("글").empty() == (i % 3 != 1) && d->get("작업")->str("동작") == (i % 3 == 2 ? "launch" : ""));
        }
        int held = 0; for (const json::Value& x : rec.get("말")->items) { held += has(x.str("답 점검"), "막았음"); if (x.str("방법") == "문장마다") CHECK(x.str("답 점검").empty()); }
        CHECK(held == (pairs ? 28 : 7));  // 알림이나 기억뿐인 답: 스무 말 가운데 열넷이 두 번씩, 열 말 가운데 일곱
        for (const json::Value& x : clock.items) CHECK(x.get("생각 토큰")->n == 3 && x.get("첫 글자")->n > 0);
    }
}
// 망가진 답도 제품이 일본어 없이 다시 부르려 한다. 막고, 거르기 전의 글을 끝까지 남긴다. 번역 예비를 쓰지 않는다
static void brokenAnswer() {
    Rig rig(measure::Set::Sentence); const measure::Setup s = rig.setup("broken"); measure::Runner run(s);
    rig.server.play = [](const std::string&) { return Play{"task line only, maybe say then\n[ja]\n[normal]隠した日本語よ、これは。[normal]二つ目の文だよ。", 2, 0, false, 5}; };
    const measure::Side o = run.today(item("i1", "가"), "", true); CHECK(rig.tap->calls == 1 && rig.tap->spare == 0 && !o.tr && !o.ok && o.pieces.empty()); CHECK(has(o.guard, "망가진 답") && has(o.guard, "막았음"));
    CHECK(o.bare && o.bare->text == "task line only, maybe say then" && has(measure::shown(o), "隠した日本語よ、これは。二つ目の文だよ。")); CHECK(o.chat->completed && o.chat->why() == "앱이 끊음" && rig.tap->streak == 0);
}
// 요청 본문이 묶음 가와 나를 돈 커밋 cb00fed 와 같다. 기준값은 그 커밋이 만든 본문의 날짜 세 곳만 2026-12-25(금)로 바꿔 셈한 것이다(PC 상태의 시각은 그때 21:00:00 으로 박혀 있었다)
static void sameBodies() {
    Rig rig(measure::Set::Sentence); rig.server.play = [](const std::string&) { return Play{"응.\n[ja] [normal]うん、そうだよ。"}; }; const measure::Setup s = rig.setup("bodies"); measure::Runner run(s);
    measure::Item it = item("a1", "메모장 열어 줘"); it.history = {{"user", "앞말"}, {"assistant", "앞답"}}; it.memory = {"사용자는 차를 좋아한다."};
    run.today(it, "", true); run.today(it, "low", true); run.sentence(it, "low"); run.alone("a1", it.text, ""); const auto& b = rig.server.bodies; CHECK(b.size() == 4); if (b.size() != 4) return;
    CHECK(measure::shaOf(b[0]) == "0de3f2bcfba284ca459763265e584efa4d0b074a73899c5c774c1b59ba7fa4ca"); CHECK(measure::shaOf(b[1]) == "42060bd7a54891c561d16c712881ae09bc71a358e7cd2d9e88f986f711f3ce27");
    std::string old = b[2]; const std::string added = jsonEscape(" 다만 답이 코드 블록이나 표로 시작하면, 그 앞에 소개하는 한 문장을 먼저 쓰고 바로 `[ja]`에 그 문장의 일본어를 쓴 뒤 `[ko]` 다음 새 줄에 코드 블록이나 표를 쓴다. 코드 블록이나 표만 쓴 곳에는 `[ja]`를 쓰지 않는다.");
    if (const size_t at = old.find(added); at != std::string::npos) old.erase(at, added.size());  // "문장마다"의 지시는 라운드 2에서 이 두 문장만 늘었다
    CHECK(old != b[2]); CHECK(measure::shaOf(old) == "4e0545ab0e5225375c58fc6b2aac54887ab476a9d7be1537fd6bc95be0784849"); CHECK(measure::shaOf(b[3]) == "cb60bb5a020bf2a8685349a069b5d2137dbf1bd3c84aba8a91d926fa84f7e078");
}
// 새벽에도 요청 속의 날짜와 시각이 모두 한 때를 가리킨다. 때를 주지 않으면 제품과 같은 PC 의 지역 시각이다
static void clocks() {
    Rig rig(measure::Set::Sentence); const long long day = alarms::dayOf(2027, 3, 8); rig.now = Rig::at(3, 10, day); rig.server.play = [](const std::string&) { return Play{"응.\n[ja] [normal]うん、そうだよ。"}; }; measure::Setup s = rig.setup("clock"); measure::Item it = item("a1", "가"); it.memory = {"사용자는 차를 좋아한다."};
    { measure::Runner run(s); run.today(it, "", true); rig.now = Rig::at(3, 11, day); run.sentence(it, ""); }  // 같은 말의 둘째 요청은 1분 뒤여도 같은 때를 싣는다
    for (const std::string& b : rig.server.bodies) CHECK(has(b, "오늘: 2027-03-08") && has(b, "오늘은 2027-03-08(월)") && has(b, "03:10:00에 잼") && has(b, "1. (2027-03-08,"));
    s.clock = decltype(s.clock)(proactive::wallClock); const proactive::Clock a = proactive::wallClock(); { measure::Runner run(s); run.today(it, "", true); } const proactive::Clock z = proactive::wallClock();
    const std::string& last = rig.server.bodies.back(); CHECK(has(last, "오늘은 " + alarms::todayText(a.now)) || has(last, "오늘은 " + alarms::todayText(z.now))); bool found = false; for (int t = a.secOfDay; t <= z.secOfDay; ++t) { char c[16]; std::snprintf(c, sizeof c, "%02d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); found = found || has(last, std::string(c) + "에 잼"); } CHECK(found || z.secOfDay < a.secOfDay);
    const measure::Setup plain{*rig.auth, *rig.tap, "", s.persona, {}, "", nullptr, {}, {}}; CHECK(std::abs(plain.clock().now - proactive::wallClock().now) < 5);
}
// 이어서 세 번 실패하면 멈추고, 실패도 한 번으로 센다. 그때까지의 것은 남는다. 중간에 끊긴 답은 온 데까지만
static void failing() {
    Rig rig(measure::Set::Sentence); std::string report; std::vector<measure::Item> items; for (int i = 0; i < 40; ++i) items.push_back(item("f" + std::to_string(i + 1), "말", i < 10));
    int n = 0; rig.server.play = [&](const std::string&) { Play p; if (++n > 2) p.status = 500; else p.text = "응.\n[ja] [normal]うん。"; return p; };
    const measure::Setup s = rig.setup("stop"); CHECK(measure::run(measure::Set::Sentence, items, s, false, report) == 3 && rig.tap->calls == 5 && has(report, "세 번 실패해 멈췄어")); CHECK(parsed(s.out / "records.json").get("말")->items.size() == 5);
    Rig cutting(measure::Set::Sentence); const measure::Setup c = cutting.setup("cut"); measure::Runner run(c); cutting.server.play = [](const std::string&) { Play p; p.text = "알았어.\n[ja] [normal]わかったよ。\n[ko] 바로 열게. 조금"; p.cut = true; return p; };
    const measure::Side d = run.sentence(item("g1", "가"), ""); CHECK(d.text == "알았어. 바로 열게." && !d.chat->completed && d.chat->why() != "완료" && d.task.empty());
    CHECK(!measure::fits(measure::Set::Sentence, {}).empty() && !measure::fits(measure::Set::Pairs, items).empty()); std::vector<measure::Item> bad;
    for (const char* t : {"[]", R"([{"id":"a","text":"x"}])", R"([{"id":"a","text":"x","pair":true},{"id":"A","text":"y","pair":true}])", R"([{"id":"../a","text":"x","pair":true}])", R"([{"id":"a","text":"x","pair":true,"context":{"history":[{"role":"system","text":"x"}]}}])"}) CHECK(!measure::parseItems(t, bad).empty());
    CHECK(measure::parseItems(R"([{"id":"a","text":"x","pair":false,"context":{"history":[{"role":"user","text":"가"},{"role":"assistant","text":"나"}],"memory":["차를 좋아한다."]}}])", bad).empty() && bad[0].history.size() == 2 && bad[0].memory.size() == 1);
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    splits(); same(); lines(); names(); early(); checks(); cut(); tail(); sounds(); fuzz();
    requests(); efforts(); pairsRun(); seating(); sentenceRun(); mixedWords(); needs(); timing(); caught(); onlyLines(); brokenAnswer(); sameBodies(); clocks(); failing();
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
