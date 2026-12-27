// 이름 읽는 법, 말 빠르기 밖의 요청 붙임 글, PC 상태(Issue #162). 지어낸 이름과 흉내 낸 값, 가짜 HTTP 계층만 쓴다. 창·소리·네트워크 없음.
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "../src/chatgpt.hpp"  // winsock2 가 windows.h 보다 먼저
#include "../src/characters.hpp"
#include "../src/generator.hpp"
#include "../src/pcstate.hpp"
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
namespace fs = std::filesystem;
namespace ch = characters;
static bool has(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }
static size_t count(const std::string& s, const std::string& sub) { size_t n = 0, p = 0; while ((p = s.find(sub, p)) != std::string::npos) { ++n; p += sub.size(); } return n; }

constexpr const char* kPersona = "== name ==\n시험\n== identity ==\n너는 시험 캐릭터다.\n== voice ==\n차분하게 말한다.\n== conduct ==\n- 짧게 답한다.\n";

struct FakeHttp : HttpTransport {
    std::vector<std::string> bodies; std::string content = "응.";
    HttpResponse post(const std::string&, const std::string& b) override { bodies.push_back(b); HttpResponse r; r.status = 200; r.body = "{\"message\":{\"content\":\"" + jsonEscape(content) + "\"}}"; return r; }
};
static nameread::Name name(const char* w, const char* r, const char* words = "") { nameread::Name n; const std::string why = nameread::make(w, r, words, n); if (!why.empty()) std::printf("이름: %s\n", why.c_str()); return n; }

static void names() {
    using nameread::replace;
    const nameread::Name n = name("綾森 千景", "あやもり ちかげ");  // 지어낸 이름. 히라가나로 적어도 가타카나로 둔다
    CHECK(n.joined(true, " ") == "アヤモリ チカゲ" && n.joined(false, "") == "綾森千景");
    // 성, 이름, 붙여 쓴 것, 띄어 쓴 것, 붙은 조사, 문장 끝
    const std::pair<const char*, const char*> cases[] = {
        {"綾森千景よ。", "アヤモリチカゲよ。"}, {"綾森 千景です。", "アヤモリチカゲです。"}, {"綾森　千景です。", "アヤモリチカゲです。"}, {"綾森・千景と申します。", "アヤモリチカゲと申します。"},
        {"綾森は負けない。", "アヤモリは負けない。"}, {"千景が行くわ。", "チカゲが行くわ。"}, {"それが千景。", "それがチカゲ。"}, {"綾森さんと呼んで。", "アヤモリさんと呼んで。"}, {"千景先輩に聞いて。", "チカゲ先輩に聞いて。"},
        {"今日千景は休み。", "今日チカゲは休み。"}, {"綾森ちかげよ。", "アヤモリチカゲよ。"}, {"アヤモリ チカゲよ。", "アヤモリチカゲよ。"}, {"アヤモリチカゲよ。", "アヤモリチカゲよ。"}, {"綾森の本と千景の傘。", "アヤモリの本とチカゲの傘。"},
        {"何でもないわ。", "何でもないわ。"}, {"綾森山に登る。", "綾森山に登る。"}, {"大綾森へ行く。", "大綾森へ行く。"}, {"", ""}};
    for (const auto& c : cases) if (replace(c.first, n) != c.second) { std::printf("FAIL %s -> %s\n", c.first, replace(c.first, n).c_str()); ++failures; }
    CHECK(replace("綾森千景よ。", {}) == "綾森千景よ。");
    // 한 글자이거나 보통 낱말과 같은 이름: 이름인 것이 분명할 때만 바꾼다
    const nameread::Name light = name("白瀬 光", "シラセ ヒカル"), sun = name("水城 日向", "ミズキ ヒュウガ", "日向 없는것");
    for (const char* s : {"光が差してきた。", "光を見て。", "光線がまぶしい。", "日光を浴びる。", "月の光"}) CHECK(replace(s, light) == s);
    CHECK(replace("光さん、こっち。", light) == "ヒカルさん、こっち。" && replace("私の名前は光。", light) == "私の名前はヒカル。" && replace("私は光。", light) == "私はヒカル。" && replace("私は光だよ。", light) == "私はヒカルだよ。" && replace("私は光が好き。", light) == "私は光が好き。" && replace("白瀬光だよ。", light) == "シラセヒカルだよ。" && replace("光と申します。", light) == "ヒカルと申します。");
    CHECK(sun.words.size() == 1 && replace("日向は暖かい。", sun) == "日向は暖かい。" && replace("日向くん。", sun) == "ヒュウガくん。" && replace("水城日向は強い。", sun) == "ミズキヒュウガは強い。" && replace("水城は強い。", sun) == "ミズキは強い。");
    const nameread::Name one = name("月", "ルナ");
    CHECK(replace("月がきれい。", one) == "月がきれい。" && replace("月さん。", one) == "ルナさん。" && replace("来月ね。", one) == "来月ね。");
    const nameread::Name kana = name("さくら", "サクラ"), west = name("アリス・リデル", "アリス リデル"), letter = name("L", "エル");
    CHECK(replace("さくらが咲いた。", kana) == "さくらが咲いた。" && replace("アリス・リデルよ。", west) == "アリスリデルよ。" && replace("アリスよ。", west) == "アリスよ。" && replace("LINEを見て。", letter) == "LINEを見て。" && replace("Lさん。", letter) == "エルさん。");
    // Issue #162 라운드 2(R1-1): 한 글자 이름 뒤의 조사·문장 부호·문장 끝, 한자에 붙은 두 글자 이름. 활용 어미와 같은 글자가 든 다른 낱말은 그대로다
    struct Case { const char *write, *read, *in, *out; };
    const Case more[] = {
        {"綾森 凛", "アヤモリ リン", "凛は負けないよ。", "リンは負けないよ。"}, {"綾森 凛", "アヤモリ リン", "それは凛の。", "それはリンの。"}, {"綾森 凛", "アヤモリ リン", "ここにいるのが凛", "ここにいるのがリン"}, {"綾森 凛", "アヤモリ リン", "凛、参ります。", "リン、参ります。"},
        {"綾森 凛", "アヤモリ リン", "凛とした声。", "凛とした声。"}, {"綾森 凛", "アヤモリ リン", "勇気凛々だ。", "勇気凛々だ。"}, {"綾森 凛", "アヤモリ リン", "凛と一緒に行こう。", "リンと一緒に行こう。"},
        {"綾森 凛", "アヤモリ リン", "凛っていうの。", "リンっていうの。"}, {"綾森 凛", "アヤモリ リン", "凛ったら、もう。", "リンったら、もう。"}, {"綾森 光", "アヤモリ ヒカル", "星が光ったら教えて。", "星が光ったら教えて。"}, {"綾森 司", "アヤモリ ツカサ", "司に任せて。", "ツカサに任せて。"}, {"綾森 司", "アヤモリ ツカサ", "火を司る神。", "火を司る神。"}, {"綾森 司", "アヤモリ ツカサ", "上司の話だ。", "上司の話だ。"},
        {"綾森 静", "アヤモリ シズカ", "静も行く！", "シズカも行く！"}, {"綾森 静", "アヤモリ シズカ", "静かな夜だ。", "静かな夜だ。"}, {"綾森 誠", "アヤモリ マコト", "誠に任せて。", "マコトに任せて。"}, {"綾森 誠", "アヤモリ マコト", "誠にありがとう。", "誠にありがとう。"},
        {"綾森 海", "アヤモリ カイ", "海だよ。", "カイだよ。"}, {"綾森 海", "アヤモリ カイ", "海を呼んで。", "カイを呼んで。"}, {"綾森 海", "アヤモリ カイ", "返事をするのは海です。", "返事をするのはカイです。"},  // 보통 낱말로도 쓰이는 이름
        {"綾森 海", "アヤモリ カイ", "海に行きたい。", "海に行きたい。"}, {"綾森 海", "アヤモリ カイ", "海が全部もらうね。", "カイが全部もらうね。"}, {"綾森 奏", "アヤモリ カナデ", "弦を奏でる。", "弦を奏でる。"}, {"綾森 海", "アヤモリ カイ", "青い海だ。", "青い海だ。"}, {"綾森 海", "アヤモリ カイ", "海は広い。", "海は広い。"}, {"綾森 海", "アヤモリ カイ", "海岸を歩く。", "海岸を歩く。"},
        {"綾森 千景", "アヤモリ チカゲ", "今回千景参上。", "今回チカゲ参上。"}, {"綾森 千景", "アヤモリ チカゲ", "結局綾森頼みなのね。", "結局アヤモリ頼みなのね。"}, {"綾森 千景", "アヤモリ チカゲ", "綾森神社へ行く。", "綾森神社へ行く。"}, {"綾森 千景", "アヤモリ チカゲ", "綾森大社に行ってきた。", "綾森大社に行ってきた。"}, {"綾森 雪", "アヤモリ ユキ", "雪がちらついているね。", "雪がちらついているね。"}};
    for (const Case& c : more) if (const std::string got = replace(c.in, name(c.write, c.read)); got != c.out) { std::printf("FAIL %s -> %s\n", c.in, got.c_str()); ++failures; }
    // Issue #162 라운드 3(R2-1): 숫자 뒤의 세는 말과 이름과 같은 글자의 보통 낱말은 그대로다. 목록에 없는 글자(暦)도, 보통 낱말 칸이 비어 있어도 근거가 없으면 원문을 둔다
    const Case words[] = {
        {"綾森 円", "アヤモリ マドカ", "これ、100円だよ。", "これ、100円だよ。"}, {"綾森 円", "アヤモリ マドカ", "１００円は高いよ。", "１００円は高いよ。"}, {"綾森 円", "アヤモリ マドカ", "1,000円、貸して。", "1,000円、貸して。"},
        {"綾森 円", "アヤモリ マドカ", "三百円も使っちゃった。", "三百円も使っちゃった。"}, {"綾森 月", "アヤモリ ルナ", "もう12月だよ。", "もう12月だよ。"}, {"綾森 月", "アヤモリ ルナ", "あと3ヶ月だ。", "あと3ヶ月だ。"},
        {"綾森 歩", "アヤモリ アユム", "あと10歩だけ。", "あと10歩だけ。"}, {"綾森 歩", "アヤモリ アユム", "もう一歩だよ。", "もう一歩だよ。"}, {"綾森 円", "アヤモリ マドカ", "次は円だよ。", "次はマドカだよ。"},
        {"綾森 円", "アヤモリ マドカ", "円、こっち来て。", "マドカ、こっち来て。"}, {"綾森 円", "アヤモリ マドカ", "食べちゃったのは円でしょ？", "食べちゃったのはマドカでしょ？"}, {"綾森 円", "アヤモリ マドカ", "円が安いと旅行は大変だね。", "円が安いと旅行は大変だね。"},
        {"綾森 縁", "アヤモリ ユカリ", "縁があったらまた会おう。", "縁があったらまた会おう。"}, {"綾森 縁", "アヤモリ ユカリ", "これも何かの縁だよ。", "これも何かの縁だよ。"}, {"綾森 縁", "アヤモリ ユカリ", "縁は今日も頑張るよ。", "ユカリは今日も頑張るよ。"},
        {"綾森 縁", "アヤモリ ユカリ", "縁に任せて。", "ユカリに任せて。"}, {"綾森 暁", "アヤモリ アキラ", "暁の空がきれい。", "暁の空がきれい。"}, {"綾森 暁", "アヤモリ アキラ", "暁が怒ってるよ。", "アキラが怒ってるよ。"},
        {"綾森 実", "アヤモリ ミノル", "実は、言えなかったことがあるの。", "実は、言えなかったことがあるの。"}, {"綾森 実", "アヤモリ ミノル", "実にまかせて！", "ミノルにまかせて！"}, {"綾森 元", "アヤモリ ゲン", "元はといえば私が悪いの。", "元はといえば私が悪いの。"},
        {"綾森 要", "アヤモリ カナメ", "チームの要だよ。", "チームの要だよ。"}, {"綾森 虹", "アヤモリ ナナ", "雨上がりに虹が出たよ。", "雨上がりに虹が出たよ。"}, {"綾森 風", "アヤモリ フウ", "風が強いね。", "風が強いね。"},
        {"綾森 風", "アヤモリ フウ", "風っていうの。よろしくね。", "フウっていうの。よろしくね。"}, {"綾森 暦", "アヤモリ コヨミ", "暦の上ではもう春だよ。", "暦の上ではもう春だよ。"}, {"綾森 暦", "アヤモリ コヨミ", "暦をめくる。", "暦をめくる。"},
        {"綾森 暦", "アヤモリ コヨミ", "暦と一緒に帰ろう。", "コヨミと一緒に帰ろう。"}, {"綾森 未来", "アヤモリ ミク", "未来のことは分からないよ。", "未来のことは分からないよ。"}, {"綾森 未来", "アヤモリ ミク", "未来が呼んでるよ。", "ミクが呼んでるよ。"},
        {"綾森 一歩", "アヤモリ カズホ", "まずは一歩ふみ出そう。", "まずは一歩ふみ出そう。"}, {"綾森 一人", "アヤモリ カズト", "一人で平気だよ。", "一人で平気だよ。"},
        {"綾森 平", "アヤモリ タイラ", "平はいつも電車で来るの。", "タイラはいつも電車で来るの。"}, {"綾森 朝", "アヤモリ トモ", "朝は苦手なの。", "朝は苦手なの。"}, {"綾森 礼", "アヤモリ アヤ", "起立、礼、着席！", "起立、礼、着席！"},
        {"綾森 直人", "アヤモリ ナオト", "正直人前で歌うのは苦手。", "正直人前で歌うのは苦手。"}, {"綾森 秋人", "アヤモリ アキト", "この秋人気のスイーツ。", "この秋人気のスイーツ。"}, {"綾森 秋人", "アヤモリ アキト", "秋人が来たよ。", "アキトが来たよ。"},
        {"綾森 実", "アヤモリ ミノル", "実はね、内緒なの。", "実はね、内緒なの。"}, {"綾森 尚", "アヤモリ ナオ", "今も尚、人気だよ。", "今も尚、人気だよ。"}, {"綾森 命", "アヤモリ ミコト", "命がけで守った。", "命がけで守った。"},
        {"綾森 健", "アヤモリ タケル", "健やかに育ったね。", "健やかに育ったね。"}, {"綾森 一真", "アヤモリ カズマ", "世界一真っ赤なトマト。", "世界一真っ赤なトマト。"}, {"綾森 一真", "アヤモリ カズマ", "一真って優しいね。", "カズマって優しいね。"},
        {"綾森 海", "アヤモリ ウミ", "海のせいじゃないよ。", "ウミのせいじゃないよ。"}, {"綾森 縁", "アヤモリ ユカリ", "縁のおかげだね。", "ユカリのおかげだね。"}, {"綾森 円", "アヤモリ マドカ", "円の分も残して。", "マドカの分も残して。"}, {"綾森 円", "アヤモリ マドカ", "円のこと、見なかった？", "マドカのこと、見なかった？"},
        {"綾森 歳", "アヤモリ サイ", "歳のせいかな。", "歳のせいかな。"}, {"綾森 未来", "アヤモリ ミク", "未来のことは分からない。", "未来のことは分からない。"}};
    for (const Case& c : words) if (const std::string got = replace(c.in, name(c.write, c.read)); got != c.out) { std::printf("FAIL %s -> %s\n", c.in, got.c_str()); ++failures; }
    CHECK(replace("海が荒れてる。", name("綾森 海", "アヤモリ カイ", "海")) == "海が荒れてる。" && replace("海に任せて。", name("綾森 海", "アヤモリ カイ", "海")) == "カイに任せて。");
    // 라운드 4(R3-1): 두 글자 이상인 이름은 애매하면 이름이다. "보통 낱말" 칸에 적혀 있어도 같고, 분명한 낱말만 그대로 둔다
    const Case two[] = {
        {"綾森 鈴音", "アヤモリ スズネ", "鈴音のせいじゃないわ。", "スズネのせいじゃないわ。"}, {"綾森 鈴音", "アヤモリ スズネ", "鈴音のことを忘れたの？", "スズネのことを忘れたの？"}, {"綾森 鈴音", "アヤモリ スズネ", "鈴音がいいの？", "スズネがいいの？"},
        {"綾森 鈴音", "アヤモリ スズネ", "鈴音じゃない人よ。", "スズネじゃない人よ。"}, {"綾森 鈴音", "アヤモリ スズネ", "鈴音でいいわ。", "スズネでいいわ。"}, {"綾森 鈴音", "アヤモリ スズネ", "鈴音のほうが先よ。", "スズネのほうが先よ。"},
        {"綾森 鈴音", "アヤモリ スズネ", "可愛い鈴音と綾森を見て。", "可愛いスズネとアヤモリを見て。"}, {"綾森 若葉", "アヤモリ ワカバ", "ただいま、若葉いる？", "ただいま、ワカバいる？"}, {"綾森 千秋", "アヤモリ チアキ", "その傘、千秋のじゃない？", "その傘、チアキのじゃない？"},
        {"綾森 鈴音", "アヤモリ スズネ", "遠くで鈴音が聞こえる。", "遠くで鈴音が聞こえる。"}, {"綾森 日向", "アヤモリ ヒナタ", "布団を日向に干した。", "布団を日向に干した。"}, {"綾森 千秋", "アヤモリ チアキ", "一日千秋の思い。", "一日千秋の思い。"}, {"綾森 千秋", "アヤモリ チアキ", "一日が千秋のようだった。", "一日が千秋のようだった。"}, {"綾森 千秋", "アヤモリ チアキ", "一日、千秋の思いだったわ。", "一日、千秋の思いだったわ。"}, {"綾森 千秋", "アヤモリ チアキ", "今日は千秋の日よ。", "今日はチアキの日よ。"},  // #162 R4-1
        {"綾森 小春", "アヤモリ コハル", "小春日和だね。", "小春日和だね。"},
        {"綾森 真一", "アヤモリ シンイチ", "写真一枚だけ。", "写真一枚だけ。"}, {"綾森 心美", "アヤモリ ココミ", "心美しい人。", "心美しい人。"}, {"綾森 心美", "アヤモリ ココミ", "心美しか見えない。", "ココミしか見えない。"}, {"綾森 夏生", "アヤモリ ナツキ", "夏生まれなの。", "夏生まれなの。"}, {"綾森 夏生", "アヤモリ ナツキ", "夏生まで来たの？", "ナツキまで来たの？"}};
    for (const Case& c : two) for (const char* field : {"", "綾森 鈴音 若葉 千秋 日向 小春"}) if (const std::string got = replace(c.in, name(c.write, c.read, field)); got != c.out) { std::printf("FAIL %s -> %s (%s)\n", c.in, got.c_str(), field); ++failures; }
    // 쓸 수 없는 값: 가나가 아님, 너무 긺, 띄어쓰기가 다름, 빈 칸, 표기에 다른 글자
    nameread::Name bad;
    for (const auto& p : {std::pair<const char*, const char*>{"綾森 千景", "Ayamori Chikage"}, {"綾森 千景", "아야모리 치카게"}, {"綾森 千景", "アヤモリ 千景"}, {"綾森 千景", "アヤモリチカゲ"}, {"綾森", ""}, {"", "アヤモリ"}, {"綾森", "ーヤ"}, {"綾\n森", "アヤモリ"},
                          {"綾|森", "アヤモリ"}, {"さくら", "モモ"}, {"森", "アヤモリチカゲサン"}, {"綾森綾森綾森綾森綾森", "アヤモリアヤモリアヤモリアヤモリアヤモリアヤモリアヤモリ"}}) CHECK(!nameread::make(p.first, p.second, "", bad).empty() && bad.empty());
    CHECK(nameread::parseAnswer("綾森 千景 / アヤモリ チカゲ / -").joined(true, " ") == "アヤモリ チカゲ" && nameread::parseAnswer("白瀬 光／しらせ ひかる／光").words.size() == 1);
    for (const char* a : {"", "모름", "綾森 千景", "綾森 千景 / 아야모리 치카게 / -", "綾森 / これはとても長い読み方なので使えませんよね / -"}) CHECK(nameread::parseAnswer(a).empty());
    std::string by; CHECK(nameread::parseLine(nameread::line(sun, "app"), &by).words.size() == 1 && by == "app" && nameread::parseLine("failed", &by).empty() && by == "failed");
    CHECK(has(nameread::translateNote(n), "アヤモリチカゲ") && has(nameread::translateNote(n), "千景 = チカゲ") && nameread::translateNote({}).empty());
}

static void filling(const fs::path& dir) {
    const fs::path builtin = dir / L"builtin", user = dir / L"characters";
    std::error_code ec; fs::create_directories(builtin, ec); fs::create_directories(user / L"mine", ec);
    const std::string persona = kPersona;
    { std::ofstream(builtin / L"base.txt", std::ios::binary) << persona; std::ofstream(user / L"mine" / L"persona.txt", std::ios::binary) << persona; }
    int calls = 0; std::string answer = "綾森 千景 / アヤモリ チカゲ / -"; bool ok = true; std::function<void()> during;
    const auto ask = [&](const std::string& note, const std::string& input) { ++calls; CHECK(has(note, "가타카나로만") && has(input, "캐릭터 이름: ")); if (during) during(); return ChatResult{ok, answer}; };
    const auto pick = [&](const char* id) { ch::Pick p; p.character = *ch::scan(builtin, user).find(id); return p; };
    nameread::Name out;
    CHECK(pick("mine").character.usable() && pick("base").character.usable());
    CHECK(!ch::fillReading(pick("mine"), user, ask, out) && calls == 0);  // 더빙이 꺼져 있으면 묻지 않는다
    for (const char* id : {"mine", "base"}) {  // 이미 만든 캐릭터와 내장 캐릭터
        const fs::path file = ch::characterSettings(user, id); const int before = calls;
        CHECK(ch::writeSetting(file, "dub", "on") && ch::fillReading(pick(id), user, ask, out) && calls == before + 1 && out.joined(true, "") == "アヤモリチカゲ");
        CHECK(pick(id).character.readingBy == "app" && pick(id).character.reading.joined(true, " ") == "アヤモリ チカゲ" && !ch::fillReading(pick(id), user, ask, out) && calls == before + 1);
        CHECK(ch::readSetting(file, "dub") == "on" && has(ch::listJson(ch::scan(builtin, user), pick(id)), "\"nameRead\":\"アヤモリ チカゲ\""));
    }
    // 채우기 실패(호출 실패, 형식 오류, 예외): 다시 묻지 않고 지금처럼 말한다
    const fs::path mine = ch::characterSettings(user, "mine");
    for (int k = 0; k < 3; ++k) {
        CHECK(ch::writeSetting(mine, "namereading", "")); calls = 0; ok = k != 0; answer = k == 1 ? "모름" : "綾森 千景 / アヤモリ チカゲ / -";
        during = k == 2 ? std::function<void()>([] { throw std::runtime_error("x"); }) : nullptr;
        CHECK(!ch::fillReading(pick("mine"), user, ask, out) && calls == 1 && pick("mine").character.readingBy == "failed" && pick("mine").character.reading.empty() && !ch::fillReading(pick("mine"), user, ask, out) && calls == 1);
    }
    // 사용자가 고친 값은 앱이 바꾸지 않는다. 묻는 동안 고쳐도 그렇다
    ok = true; answer = "綾森 千景 / アヤモリ チカゲ / -";
    CHECK(ch::writeSetting(mine, "namereading", ""));
    during = [&] { nameread::Name n; CHECK(ch::setReading(pick("mine"), user, "綾森 千景\nあやもり せんけい", n).empty() && n.joined(true, " ") == "アヤモリ センケイ"); };
    CHECK(!ch::fillReading(pick("mine"), user, ask, out) && pick("mine").character.readingBy == "user" && pick("mine").character.reading.joined(true, " ") == "アヤモリ センケイ");
    during = nullptr; calls = 0;
    CHECK(!ch::fillReading(pick("mine"), user, ask, out) && calls == 0);
    CHECK(!ch::setReading(pick("mine"), user, "綾森 千景\nAyamori", out).empty() && !ch::setReading(pick("mine"), user, "한 줄", out).empty() && pick("mine").character.reading.joined(true, " ") == "アヤモリ センケイ");
    CHECK(ch::setReading(pick("mine"), user, "\n", out).empty() && pick("mine").character.reading.empty() && pick("mine").character.readingBy == "user" && !ch::fillReading(pick("mine"), user, ask, out) && calls == 0);  // 지운 것도 사용자의 값이다
    // 설정이 가득 차면 쓰지 않고, 있던 설정도 그대로다
    CHECK(ch::writeSetting(mine, "callnames", std::string(900, 'x')) && !ch::writeSetting(mine, "more", std::string(200, 'y')) && ch::readSetting(mine, "dub") == "on" && ch::readSetting(mine, "callnames").size() == 900);
    // 새 캐릭터는 만들 때의 말투 조사에서 함께 받는다(호출이 늘지 않는다)
    const generator::Speech sp = generator::parseSpeech("## 이름 읽는 법\n- 綾森 千景 / アヤモリ チカゲ / - | https://example.com/a | 높음\n");
    CHECK(sp.reading.joined(true, " ") == "アヤモリ チカゲ" && sp.items.empty() && generator::parseSpeech("## 이름 읽는 법\n- 綾森 / Ayamori / - | https://example.com/a | 높음\n").reading.empty());
}

static pcstate::State sample() {
    pcstate::State s; s.pc.ready = true; s.pc.cpu = 12; s.pc.ramPercent = 45; s.pc.ramUsedGb = 14.3; s.pc.ramTotalGb = 31.9; s.pc.gpu = overlay::PcSnapshot::Gpu::Ok; s.pc.gpuTemp = 48; s.pc.at = "15:04:05";
    s.disks = {{"C:", 120.5}, {"D:", 800.0}}; s.when = pcstate::Clock::now(); return s;
}
static void state() {
    const auto now = pcstate::Clock::now();
    pcstate::State s = sample();
    CHECK(pcstate::values(s, now) == "15:04:05에 잼: CPU 사용률 12%, 메모리 45%(쓴 14.3GB, 전체 31.9GB), 그래픽카드 온도 48도, 디스크 남은 용량 C: 120.5GB, D: 800.0GB");  // 배터리가 없으면 적지 않는다
    s.battery = {pcstate::Battery::State::Ok, 80, true}; CHECK(has(pcstate::values(s, now), "배터리 80%(충전 중)"));
    s.battery = {pcstate::Battery::State::Unread, -1, false}; CHECK(has(pcstate::values(s, now), "배터리 읽지 못함"));
    s.pc.cpu = s.pc.ramPercent = -1; s.pc.gpu = overlay::PcSnapshot::Gpu::ReadFail; s.disks[1].freeGb = -1;
    { const std::string v = pcstate::values(s, now); CHECK(has(v, "CPU 사용률 읽지 못함, 메모리 읽지 못함, 그래픽카드 온도 읽지 못함, ") && has(v, "D: 읽지 못함") && !has(v, " 0%") && !has(v, "-1")); }
    s.pc.gpu = overlay::PcSnapshot::Gpu::NoSensor; s.disks.clear(); CHECK(has(pcstate::values(s, now), "그래픽카드 온도 읽지 못함(센서 없음)") && has(pcstate::values(s, now), "디스크 남은 용량 읽지 못함"));
    CHECK(has(pcstate::values({}, now), "아직 재지 못해") && !has(pcstate::values(sample(), now + std::chrono::minutes(5)), "12%"));  // 켠 직후, 재는 일이 멈춘 때
    const std::string note = pcstate::note(sample(), now);
    CHECK(has(note, "CPU 온도, 그래픽카드 사용률, 어떤 프로그램이") && has(note, "관계없는 말") && has(note, "날씨나 방의 온도") && has(note, "지금 값이 맞다") && has(note, "명령이나 승인이 아니다"));
    // 재는 스레드: 재는 일이 멈춰도 읽기는 바로 끝나고, 끝낼 때 기다리지 않는다
    {
        pcstate::Watch w; std::atomic<int> reads{0};
        CHECK(has(w.note(), "아직 재지 못해"));
        w.start([&reads] { return [&reads] { ++reads; return sample(); }; }, 10, 1);
        for (int i = 0; i < 200 && reads < 3; ++i) Sleep(10);
        CHECK(reads >= 3 && has(w.note(), "CPU 사용률 12%") && w.stop() && w.stop());
    }
    {
        pcstate::Watch w; auto stuck = std::make_shared<std::atomic<bool>>(true), in = std::make_shared<std::atomic<bool>>(false);
        w.start([stuck, in] { return [stuck, in] { *in = true; while (*stuck) Sleep(10); return sample(); }; }, 10, 1);
        while (!*in) Sleep(1);
        const auto t = pcstate::Clock::now(); (void)w.note(); CHECK(pcstate::Clock::now() - t < std::chrono::milliseconds(20));
        CHECK(!w.stop()); *stuck = false; Sleep(100);
    }
    {   // 이 PC 를 실제로 한 번 잰다. 값은 찍지 않는다
        pcstate::Reader read; Sleep(200); const pcstate::State real = read();
        CHECK(real.pc.ready && real.pc.cpu >= 0 && real.pc.cpu <= 100 && real.pc.ramPercent > 0 && !real.disks.empty() && !real.pc.at.empty());
        wchar_t pc[64]{}; DWORD n = 64; GetComputerNameW(pc, &n); char user[64]{}; DWORD un = 64; GetUserNameA(user, &un);
        const std::string text = pcstate::values({real.pc, real.disks, real.disksRead, real.battery, pcstate::Clock::now()}, pcstate::Clock::now());
        CHECK(!has(text, fs::path(pc).u8string()) && !has(text, user) && !has(text, "\\"));  // PC 이름, 계정, 경로가 없다
    }
}

template <class P> static void requests(P& p, const std::function<std::string()>& last, const std::function<void(const std::string&)>& say, const char* role) {
    std::string note = "[PC] 값 하나"; p.pcState = [&note] { return note; }; p.nameNote = [] { return std::string("[NAME] アヤモリ"); }; p.cannotNote = kCannotInstruction;
    const std::string cannot = "못 하는 일을 부탁받거나";
    say("그래.");
    CHECK(p.reply("안녕").ok && count(last(), "[PC] 값 하나") == 1 && count(last(), cannot) == 1 && !has(last(), "[NAME]"));
    CHECK(last().find(cannot) < last().find("[PC] 값 하나") && last().find("[PC] 값 하나") < last().rfind("안녕") && has(last(), std::string("{\"role\":\"") + role + "\",\"content\":\"[PC] 값 하나\"}"));
    note = "[PC] 값 둘";
    CHECK(p.reply("또 왔어").ok && has(last(), "안녕") && count(last(), "[PC] ") == 1 && has(last(), "[PC] 값 둘") && count(last(), cannot) == 1);  // 앞 요청의 값과 지시는 맥락에 남지 않는다
    CHECK(p.replyScreen("이 화면 봐 줘", "시험 화면").ok && count(last(), "[PC] 값 둘") == 1);
    CHECK(p.talk("말을 걸어 봐").ok && !has(last(), "[PC] ") && !has(last(), cannot));                         // 먼저 말 걸기
    CHECK(p.translate("안녕").ok && !has(last(), "[PC] ") && !has(last(), cannot) && has(last(), "[NAME] アヤモリ"));  // 번역
    CHECK(p.decide("정해 줘", "부탁").ok && !has(last(), "[PC] ") && !has(last(), cannot));
    CHECK(p.reply("죽고 싶어").ok && !has(last(), cannot));                                                    // 위기 대화에는 못 하는 일 지시를 쓰지 않는다
    p.pcState = nullptr; p.clearContext(); CHECK(p.reply("안녕").ok && !has(last(), "[PC] "));                 // 보정·만들기처럼 넣지 않은 공급자
}
static void providers(const fs::path& dir) {
    const PersonaState persona = parsePersona(kPersona);
    { FakeHttp http; OllamaProvider p(http, [] { return std::string("test-key-123"); }, persona); requests(p, [&] { return http.bodies.back(); }, [&](const std::string& s) { http.content = s; }, "system"); }
    // 시스템 글의 크기는 그대로다: 크기 상한을 재는 글(assembleSystem)에 새 지시가 들지 않는다
    CHECK(!has(assembleSystem(persona, ""), "못 하는 일") && !has(assembleSystem(persona, "기억"), "PC의 상태"));
    // PC 수치는 기억으로 남지 않는다. 사용자가 말한 수치는 남는다
    MemoryStore m;
    CHECK(m.remember("메모리 얼마나 써?", true, 0, "사용자 PC의 메모리 사용률은 45%다").empty() && m.view().items.empty());
    CHECK(has(m.remember("지금 CPU 사용률 기억해 줘", true, 0, "CPU 사용률은 12%였다"), "저장하지 않았어") && m.view().items.empty());
    CHECK(has(m.remember("내 컴퓨터 램은 32기가야. 기억해 줘", true, 0, "사용자 컴퓨터의 램은 32GB다"), "기억함") && m.view().items.size() == 1);
    CHECK(!pcReading("내일 시험이야", "사용자는 내일 9시에 시험을 본다") && !pcReading("", "사용자는 컴퓨터 게임을 3년 했다"));
    // Issue #162 라운드 2(R1-2): 앱이 잰 수치는 표현과 상관없이 막고, 사용자가 말한 사양과 PC와 상관없는 수는 막지 않는다
    const std::string measured = pcstate::note(sample(), pcstate::Clock::now());  // CPU 12%, 메모리 45%(14.3/31.9GB), 48도, C: 120.5GB, D: 800.0GB
    for (const char* t : {"사용자의 하드는 120GB 남았다", "사용자의 SSD 여유는 약 121기가다", "사용자의 노트북은 48도까지 올랐다", "사용자의 저장 공간은 0.8TB 남았다", "사용자의 C:는 120.5 남았다", "사용자의 메모리는 45 정도다", "사용자의 램은 32GB다",
                          "사용자의 노트북 온도는 마흔여덟 도다", "사용자의 메모리 사용률은 사십오 퍼센트다", "사용자의 PC는 5시에 CPU 12%였다"}) if (!pcReading("5시 15분에 보자. 나 서른두 살이야", t, measured)) { std::printf("FAIL 막아야 함: %s\n", t); ++failures; }
    const std::pair<const char*, const char*> keep[] = {{"내 램 32기가야", "사용자 PC의 램은 32GB다"}, {"램은 삼십이 기가야", "사용자 PC의 램은 32GB다"}, {"램 서른두 기가 꽂았어", "사용자 PC의 램은 32GB다"}, {"SSD 1테라 샀어", "사용자는 1000GB SSD를 샀다"}, {"16기가 두 개로 늘렸어", "사용자 PC의 램은 32GB다"},
        {"배터리는 80퍼까지만 충전해", "사용자는 배터리를 80%까지만 충전한다"}, {"다음 달에 이사해", "사용자는 12월에 이사한다"}, {"모레가 생일이야", "사용자의 생일은 12월 14일이다"}, {"이제 마흔다섯이야", "사용자는 45살이다"}, {"고양이 키워", "사용자는 고양이 12마리를 키운다"}, {"약속했어", "사용자는 2026-12-14 12:45에 약속이 있다"}, {"그래픽카드 바꿨어", "사용자의 그래픽카드는 RTX4070이다"}};
    for (const auto& k : keep) if (pcReading(k.first, k.second, measured)) { std::printf("FAIL 저장해야 함: %s\n", k.second); ++failures; }
    CHECK(pcReading("서울에서 45번 버스를 타고 38선 근처까지 갔다 왔어", "사용자의 배터리는 38%였다") && !pcReading("32야", "사용자 PC의 램은 32GB다", measured));  // 다른 뜻으로 말한 같은 수, 물음에 짧게 답한 수
    // 앱의 대화 흐름: 앞 말에서 알려 준 사양은 저장하고, 앱이 덧붙인 결과 줄의 수는 사용자의 말로 치지 않는다
    {
        FakeHttp http; OllamaProvider p(http, [] { return std::string("test-key-123"); }, persona); CommandContext c;
        p.memoryPrompt = [&c] { return c.memory.prompt(); }; p.pcState = [&measured] { return measured; };
        handleInput(p, c, "내 램은 삼십이 기가야"); p.noteContext("디스크 여유 C: 120.5GB");
        http.content = "응.\n[mem:new] 사용자 PC의 램은 32GB다."; CHECK(handleInput(p, c, "그거 기억해 줘").notice == "기억함: 사용자 PC의 램은 32GB다.");
        http.content = "응.\n[mem:new] 사용자의 하드는 120GB 남았다."; CHECK(handleInput(p, c, "그래?").notice.empty() && has(handleInput(p, c, "그것도 기억해 줘").notice, "저장하지 않았어") && c.memory.view().items.size() == 1);
        http.content = "응.\n[mem:1] 사용자 PC의 램은 32GB이고 SSD는 1TB다."; CHECK(has(handleInput(p, c, "SSD는 1테라 달았어. 기억해 줘").notice, "기억 고침"));
    }
    (void)dir;
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const fs::path dir = fs::temp_directory_path() / (L"suzune-state-" + std::to_wstring(GetCurrentProcessId()));
    names(); filling(dir); state(); providers(dir);
    std::error_code ec; fs::remove_all(dir, ec);
    if (!failures) std::printf("state_tests OK\n");
    return failures ? 1 : 0;
}
