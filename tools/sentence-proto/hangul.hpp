#pragma once
// 일본어 문장에 섞인 한글 낱말을 소리대로 가타카나로 읽는다(Issue #168 순서 0, 머지하지 않음). 뜻을 옮기거나 낱말을 버리지 않는다.
#include <utility>
#include "../../src/nameread.hpp"

namespace interleave {

inline bool syllable(char32_t c) { return c >= 0xAC00 && c <= 0xD7A3; }
inline bool hangul(char32_t c) { return syllable(c) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F); }

// 이어진 한글 음절을 소리 나는 대로 가타카나로. 받침 옮겨 읽기, 콧소리, 거센소리, "같이"의 치, 첫소리와 가운뎃소리의 맑고 흐림을 지킨다
// shortcut: 글자만으로 알 수 없는 된소리(발전, 문법)와 사이시옷 소리는 놓친다. 잘못 읽힌 낱말이 보이면 낱말 목록을 둔다
inline std::string pronounced(const std::string& korean) {
    enum { G, GG, N, D, DD, R, M, B, BB, S, SS, O, J, JJ, C, K, T, P, H, None = -1 };  // 첫소리의 유니코드 차례
    // 받침 28개. stop: 끝에서 나는 소리(- 없음, K T P 막힘, N M R, G 는 ㅇ), over: ㅇ 앞에서 옮겨 가는 첫소리, left: 그때 남는 소리
    static const char *const stop = "-KKKNNNTRKMRRRPRMPPTTGTTKTPT", *const left = "---K-N---RRRRRR---P---------";
    static const int over[28] = {None, G, GG, SS, N, J, N, D, R, G, M, B, S, T, P, R, M, B, SS, S, SS, None, J, C, K, T, P, O};
    struct Sound { int first, vowel; char last; };
    std::vector<Sound> v; const std::u32string s = nameread::decode(korean);
    int first = None;  // 앞 받침 때문에 바뀐 이 글자의 첫소리
    for (size_t i = 0; i < s.size(); ++i) {
        const int code = static_cast<int>(s[i] - 0xAC00), last = code % 28, vowel = code / 28 % 21; int now = first == None ? code / 588 : first; first = None;
        char end = stop[last];
        if (i + 1 < s.size()) {
            const int after = static_cast<int>(s[i + 1] - 0xAC00), next = after / 588, sound = after / 28 % 21; int to = next;
            const bool thick = next == G || next == D || next == J, h = last == 6 || last == 15 || last == 27;  // h: ㄶ ㅀ ㅎ
            if (next == O && last && last != 21) { to = over[last]; end = last == 15 ? '-' : left[last]; if ((sound == 20 || sound == 6) && (to == D || to == T)) to = to == D ? J : C; }
            else if (h && (thick || next == S)) { to = next == G ? K : next == D ? T : next == J ? C : SS; if (last == 27) end = '-'; }
            else if (next == H && (end == 'K' || end == 'P' || end == 'T' || last == 5)) { to = end == 'K' ? K : end == 'P' ? P : last == 22 || last == 5 || (last == 7 && sound == 20) ? C : T; if (last != 5) end = '-'; }
            else if (last == 9 && next == G) { end = 'R'; to = GG; }  // 읽기
            const bool nose = to == N || to == M || to == R;
            if (nose && (end == 'K' || end == 'T' || end == 'P')) { end = end == 'K' ? 'G' : end == 'T' ? 'N' : 'M'; if (to == R) to = N; }
            else if (to == R && (end == 'M' || end == 'G')) to = N;
            else if (to == R && end == 'N') end = 'R';
            else if (to == N && end == 'R') to = R;
            if (to != next) first = to;
        }
        v.push_back({now, vowel, end});
    }
    static const char* const rows[][6] = {  // ㅏ ㅣ ㅜ ㅔ ㅗ, ㅑ·ㅠ·ㅛ 앞의 글자
        {"カ", "キ", "ク", "ケ", "コ", "キ"}, {"ガ", "ギ", "グ", "ゲ", "ゴ", "ギ"}, {"ナ", "ニ", "ヌ", "ネ", "ノ", "ニ"}, {"タ", "ティ", "トゥ", "テ", "ト", "テ"}, {"ダ", "ディ", "ドゥ", "デ", "ド", "デ"},
        {"ラ", "リ", "ル", "レ", "ロ", "リ"}, {"マ", "ミ", "ム", "メ", "モ", "ミ"}, {"パ", "ピ", "プ", "ペ", "ポ", "ピ"}, {"バ", "ビ", "ブ", "ベ", "ボ", "ビ"}, {"サ", "シ", "ス", "セ", "ソ", "シ"},
        {"ア", "イ", "ウ", "エ", "オ", ""}, {"チャ", "チ", "チュ", "チェ", "チョ", "チ"}, {"ジャ", "ジ", "ジュ", "ジェ", "ジョ", "ジ"}, {"ハ", "ヒ", "フ", "ヘ", "ホ", "ヒ"}};
    static const int row[19] = {0, 0, 2, 3, 3, 5, 6, 7, 7, 9, 9, 10, 11, 11, 11, 0, 3, 7, 13};
    // 모음 21개: 앞은 그대로(-), 입술을 모음(w), ㅣ가 앞에 붙음(y), ㅢ(u). 뒤는 어느 모음인가
    static const char *const glide = "--yy--yy-wwwy-wwwy-u-", *const vowels = "aeaeoeoeoaeeouoeiuuii", *const order = "aiueo";
    std::string out; char before = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const Sound& x = v[i]; const bool soft = before && !std::strchr("KTP", before) && (x.first == G || x.first == D || x.first == B || x.first == J); before = x.last;  // 말의 처음과 막힌 소리 뒤에서는 맑게
        const auto& r = rows[row[x.first] + (soft ? 1 : 0)]; const size_t at = static_cast<size_t>(std::strchr(order, vowels[x.vowel]) - order); const char g = glide[x.vowel]; const bool bare = x.first == O;
        static const char *const narrow[] = {"ャ", "", "ュ", "", "ョ"}, *const full[] = {"ヤ", "", "ユ", "イェ", "ヨ"}, *const lips[] = {"ワ", "ウィ", "", "ウェ", "ウォ"}, *const blow[] = {"ァ", "ィ", "", "ェ", "ォ"};
        if (g == 'y' && (bare || at != 3)) out += bare ? std::string(full[at]) : std::string(r[5]) + narrow[at];
        else if (g == 'w') out += x.first == H ? std::string("フ") + blow[at] : (bare ? std::string() : std::string(r[2])) + lips[at];
        else if (g == 'u' && bare && !i) out += "ウイ";
        else out += r[at];
        const int next = i + 1 < v.size() ? v[i + 1].first : None;
        switch (x.last) {
            case 'K': out += next == G || next == GG || next == K ? "ッ" : "ク"; break;
            case 'P': out += next == B || next == BB || next == P ? "ッ" : "プ"; break;
            case 'T': out += next == None ? "ット" : "ッ"; break;
            case 'R': out += "ル"; break;
            case 'M': out += "ム"; break;
            case 'N': case 'G': out += "ン"; break;
            default: break;
        }
    }
    return out;
}

// 음성으로 보낼 일본어가 지나는 곳. 한글이 나오면 그 문장이 끝날 때까지 기다렸다가, 일본어 문장이면 한글을 가타카나로 바꾸고 아니면 그대로 넘긴다(그러면 dubtext::wrong 이 막는다).
// 일본어 문장인가는 따옴표와 괄호 밖만 본다: 가나·한자로 끝나면 한글 낱말 수가, 한글로 끝나면 한글 글자 수가 가나·한자의 글자 수보다 많지 않아야 한다. 한글이 없는 글은 바이트까지 그대로다.
class Mixed {
public:
    std::vector<std::pair<std::string, std::string>> read;  // 바꾼 낱말과 그 읽기
    std::string feed(const std::string& d) { std::string out; for (const char32_t c : nameread::decode(d)) put(c, out); return out; }
    std::string finish() { std::string out; end(out); return out; }
private:
    static bool among(char32_t c, const char32_t* set) { return std::u32string(set).find(c) != std::u32string::npos; }
    void put(char32_t c, std::string& out) {
        const bool h = hangul(c); if (h || !held_.empty()) held_ += c; else out += nameread::encode({c});
        if (among(c, U"「『（(［[“‘《〈【")) ++depth_;
        else if (depth_ && among(c, U"」』）)］]”’》〉】")) --depth_;
        else if (c == U'"' || c == U'`') { bool& open = c == U'`' ? tick_ : quote_; depth_ += open ? (depth_ ? -1 : 0) : 1; open = !open; }
        else if (!depth_) {
            if (h) { words_ += !last_; ++letters_; } else if (nameread::kana(c) || nameread::kanji(c)) { ++japanese_; ends_ = true; }
            if (h) ends_ = false;
        }
        last_ = h && !depth_;
        if (c == U'\n' || (!depth_ && among(c, U"。！？!?"))) end(out);
    }
    void end(std::string& out) {
        const bool ours = japanese_ && (ends_ ? words_ : letters_) <= japanese_;
        for (size_t i = 0; i < held_.size();) {
            size_t e = i; while (ours && e < held_.size() && syllable(held_[e])) ++e;
            if (e == i) { out += nameread::encode({held_[i++]}); continue; }
            const std::string word = nameread::encode(held_.substr(i, e - i)); read.emplace_back(word, pronounced(word)); out += read.back().second; i = e;
        }
        held_.clear(); depth_ = 0; words_ = letters_ = japanese_ = 0; tick_ = quote_ = last_ = ends_ = false;
    }
    std::u32string held_; int depth_ = 0; size_t words_ = 0, letters_ = 0, japanese_ = 0; bool tick_ = false, quote_ = false, last_ = false, ends_ = false;  // ends_: 마지막 글자가 가나·한자인가
};

}  // namespace interleave
