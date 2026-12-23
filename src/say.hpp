#pragma once
// `.` 명령의 결과를 캐릭터의 말로 만든다(Issue #131 결정 7726925383 §1). 앱이 확인한 작업 상태로만 만들고 모델을 부르지 않는다.
// 이 말은 번역 요청과 다음 대화 맥락으로도 간다. 그래서 이름은 사용자가 입력한 말이나 앱 이름만 넣고, 경로·찾은 목록·창 제목·자료 글은 넣지 않는다(그것은 안내 줄 몫).
#include <string>
#include <vector>
#include "tasks.hpp"

namespace say {

using pc::Action; using pc::Status; using pc::Task;

// 끝 글자의 받침: 0 없음, 8 ㄹ, 그 밖 있음. 한글이 아니면 읽는 소리로 어림한다.
// shortcut: 영어 이름은 마지막 글자 하나로만 본다("chrome" → 를). 어색한 이름이 자주 보이면 표를 둔다
inline int finalSound(const std::string& w) {
    if (w.empty()) return 0;
    if (w.size() >= 3) {
        const unsigned a = static_cast<unsigned char>(w[w.size() - 3]), b = static_cast<unsigned char>(w[w.size() - 2]), c = static_cast<unsigned char>(w.back());
        const unsigned u = (a & 0x0F) << 12 | (b & 0x3F) << 6 | (c & 0x3F);
        if ((a & 0xF0) == 0xE0 && u >= 0xAC00 && u <= 0xD7A3) return static_cast<int>((u - 0xAC00) % 28);
    }
    switch (w.back()) {
        case '1': case '7': case '8': case 'l': case 'L': case 'r': case 'R': return 8;
        case '0': case '3': case '6': case 'm': case 'M': case 'n': case 'N': return 4;
        default: return 0;
    }
}
inline std::string eul(const std::string& w) { return w + (finalSound(w) ? "을" : "를"); }
inline std::string eun(const std::string& w) { return w + (finalSound(w) ? "은" : "는"); }
inline std::string ro(const std::string& w) { const int f = finalSound(w); return w + (f && f != 8 ? "으로" : "로"); }

// 사용자가 입력한 말이면 그 말(경로를 입력했으면 마지막 이름만), 아니면 빈 글
inline std::string typed(const std::string& words, const std::string& input) {
    const std::string sq = pc::squash(words);
    if (sq.empty() || pc::squash(input).find(sq) == std::string::npos) return {};
    const size_t sep = words.find_last_of("\\/");
    const std::string w = sep == std::string::npos ? words : words.substr(sep + 1);
    const size_t a = w.find_first_not_of(" \t\r\n"), b = w.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : w.substr(a, b - a + 1);
}

struct Form { std::string head; const char *done, *cannot, *ask, *able; };  // "크롬 창을 " + "닫았어" / "못 닫았어" / "닫을까?" / "닫는"(건 할 수 있어)
// words 는 동작의 대상 글(여러 단계면 계획에 적힌 그대로, `@N`은 "그 파일"이 된다), app 은 찾은 앱 이름(앱 실행에만)
inline Form form(Action a, const std::string& words, const std::string& input, const std::string& app = {}) {
    const size_t gt = words.find('>');
    const std::string one = typed(words.substr(0, gt), input), two = gt == std::string::npos ? std::string() : typed(words.substr(gt + 1), input);
    auto or_ = [](const std::string& s, const char* other) { return s.empty() ? std::string(other) : s; };
    auto kind = [](const std::string& s, const std::string& k) { return s.empty() ? "그 " + k : pc::endsWith(s, k) ? s : s + " " + k; };  // "크롬" → "크롬 창"
    const std::string win = eul(kind(one, "창")) + " ", level = one.empty() || one.find_first_not_of("0123456789%") != std::string::npos ? std::string() : ro(one) + " ";
    switch (a) {
        case Action::Launch: return {eul(gt != std::string::npos && !app.empty() ? app : or_(one, app.empty() ? "그 앱" : app.c_str())) + " ", "열었어", "못 열었어", "열까?", "여는"};
        case Action::Focus: return {win + "앞으로 ", "가져왔어", "못 가져왔어", "가져올까?", "가져오는"};
        case Action::WindowMin: return {win, "내렸어", "못 내렸어", "내릴까?", "내리는"};
        case Action::WindowMax: return {win + "크게 ", "키웠어", "못 키웠어", "키울까?", "키우는"};
        case Action::WindowRestore: return {win + "원래 크기로 ", "돌렸어", "못 돌렸어", "돌릴까?", "돌리는"};
        case Action::WindowClose: return {win, "닫았어", "못 닫았어", "닫을까?", "닫는"};
        case Action::Read: return {"지금 창 글을 ", "읽었어", "못 읽었어", "읽을까?", "읽는"};
        case Action::Search: return {"웹에서 ", "찾아봤어", "못 찾아봤어", "찾아볼까?", "찾아보는"};
        case Action::OpenFile: return {eul(or_(one, "그 파일")) + " ", "열었어", "못 열었어", "열까?", "여는"};
        case Action::OpenFolder: return {eul(kind(one, "폴더")) + " ", "열었어", "못 열었어", "열까?", "여는"};
        case Action::OpenUrl: return {"그 주소를 ", "열었어", "못 열었어", "열까?", "여는"};
        case Action::FindFile: return {eul(kind(one, "파일")) + " ", "찾았어", "못 찾았어", "열까?", "찾는"};
        case Action::FindRecent: return {"최근 파일을 ", "찾았어", "못 찾았어", "열까?", "찾는"};
        case Action::VolumeSet: return {"볼륨을 " + level, "맞췄어", "못 맞췄어", "맞출까?", "맞추는"};
        case Action::VolumeUp: return {"볼륨을 ", "올렸어", "못 올렸어", "올릴까?", "올리는"};
        case Action::VolumeDown: return {"볼륨을 ", "내렸어", "못 내렸어", "내릴까?", "내리는"};
        case Action::Mute: return {"소리를 ", "껐어", "못 껐어", "끌까?", "끄는"};
        case Action::Unmute: return {"소리를 다시 ", "켰어", "못 켰어", "켤까?", "켜는"};
        case Action::BrightnessSet: return {"화면 밝기를 " + level, "맞췄어", "못 맞췄어", "맞출까?", "맞추는"};
        case Action::BrightnessUp: return {"화면 밝기를 ", "올렸어", "못 올렸어", "올릴까?", "올리는"};
        case Action::BrightnessDown: return {"화면 밝기를 ", "내렸어", "못 내렸어", "내릴까?", "내리는"};
        case Action::MediaToggle: return {"재생 상태를 ", "바꿨어", "못 바꿨어", "바꿀까?", "바꾸는"};
        case Action::MediaNext: return {"다음 곡으로 ", "넘겼어", "못 넘겼어", "넘길까?", "넘기는"};
        case Action::MediaPrev: return {"이전 곡으로 ", "돌렸어", "못 돌렸어", "돌릴까?", "돌리는"};
        case Action::MediaNow: return {"지금 곡을 ", "확인했어", "못 읽었어", "확인할까?", "알려 주는"};
        case Action::FileCopy: return {eul(or_(one, "그 파일")) + " " + ro(or_(two, "그 폴더")) + " ", "복사했어", "복사하지 못했어", "복사할까?", "복사하는"};
        case Action::FileMove: return {eul(or_(one, "그 파일")) + " " + ro(or_(two, "그 폴더")) + " ", "옮겼어", "못 옮겼어", "옮길까?", "옮기는"};
        case Action::FileRename: return {or_(one, "그 파일") + " 이름을 " + ro(or_(two, "새 이름")) + " ", "바꿨어", "못 바꿨어", "바꿀까?", "바꾸는"};
        case Action::FileMkdir: return {or_(one, "그 폴더") + "에 " + eul(two.empty() ? "새 폴더" : kind(two, "폴더")) + " ", "만들었어", "못 만들었어", "만들까?", "만드는"};
        case Action::FileNew: return {or_(one, "그 폴더") + "에 " + (two.empty() ? "새 텍스트 파일을" : eul(kind(two, "파일"))) + " ", "만들었어", "못 만들었어", "만들까?", "만드는"};
        case Action::SysTime: return {"시각을 ", "확인했어", "못 읽었어", "확인할까?", "알려 주는"};
        case Action::SysBattery: return {"배터리를 ", "확인했어", "못 읽었어", "확인할까?", "알려 주는"};
        case Action::SysDisk: return {"남은 공간을 ", "확인했어", "못 읽었어", "확인할까?", "알려 주는"};
        case Action::ClipSummary: return {"복사해 둔 글을 ", "읽었어", "못 읽었어", "요약할까?", "요약하는"};
        case Action::ClipTranslate: return {"복사해 둔 글을 ", "읽었어", "못 읽었어", "번역할까?", "번역하는"};
        case Action::RemindAdd: return {"알림을 ", "맞췄어", "못 맞췄어", "맞출까?", "맞추는"};
        case Action::RemindList: return {"알림 목록을 ", "확인했어", "못 봤어", "볼까?", "보는"};
        case Action::RemindDelete: return {"알림을 ", "지웠어", "못 지웠어", "지울까?", "지우는"};
        case Action::YoutubePlay: { const pc::Tube t = pc::tubeOf(words); std::string q = typed(t.query, input); if (!q.empty() && pc::anyOf(t)) q += " 채널 영상"; return {"유튜브에서 " + (q.empty() ? std::string("찾은 영상을") : eul(q)) + " ", "틀었어", "못 틀었어", "찾아서 틀까?", "찾아 트는"}; }
        case Action::YoutubeNext: return {"다른 영상을 ", "틀었어", "못 틀었어", "틀까?", "트는"};
        case Action::DocRead: return {"문서를 ", "읽었어", "못 읽었어", "읽고 답할까? 글을 연결된 AI에 보내게 돼.", "찾아 요약하는"};
        case Action::DocAsk: return {"문서에서 ", "찾아봤어", "못 찾아봤어", "찾아볼까?", "찾아보는"};
        default: return {"그 일은 ", "했어", "못 해", "할까?", "하는"};
    }
}

// 실패 이유의 첫 줄만 말한다. 경로는 실행기가 다음 줄에 적는다. 그래도 경로가 섞여 있으면 말하지 않는다
inline std::string reason(const std::string& why) {
    std::string s;
    for (char c : why.substr(0, why.find('\n'))) if (c != '`') s += c;
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.pop_back();
    if (s.find(":\\") != std::string::npos || s.find("\\\\") != std::string::npos) return {};
    if (!s.empty() && s.back() != '.' && s.back() != '?' && s.back() != '!') s += '.';
    return s.empty() ? s : " " + s;
}

// 작업의 이유. 볼륨·밝기의 확인 실패 이유에는 바꾸려던 값이 들어 있어서, 자료에서 온 값이면 값 없이 말한다
inline std::string whyOf(const Task& t) {
    return t.external && t.fail == pc::Failure::VerifyFailed && (t.action == Action::VolumeSet || t.action == Action::BrightnessSet) ? "바꾼 뒤 다시 읽은 값이 달라." : t.why;
}

// 못 하는 일 뒤에 붙이는 대안 한 문장: "다음 곡으로 넘기는 건 할 수 있어." 부르는 쪽이 동작 표와 실행기로 확인한 동작만 넣는다
inline std::string able(Action a) {
    const Form f = form(a, {}, {});
    std::string head = f.head;
    for (const std::string g = "그 "; ;) { const size_t p = head.find(g); if (p == std::string::npos || (p && head[p - 1] != ' ')) break; head.erase(p, g.size()); }
    return head + f.able + " 건 할 수 있어.";
}

inline std::string title(const Task& t) { return t.gate ? t.name : std::string(pc::actionName(t.action)); }

// 부탁에 없던 주소(모델이나 자료가 적은 것)를 열었으면 어느 길이든 맞는 화면인지 모른다고 말한다(#144 O-03)
inline std::string unasked(const Task& t) { return t.action == Action::OpenUrl && !pc::urlIn(t.words, t.input) ? " 맞는 화면인지는 확인하지 못했어." : ""; }

// 작업 하나의 끝을 한두 문장으로. 확인된 성공(Succeeded)만 한 것으로 말한다
inline std::string result(const Task& t, const std::string& words, const std::string& input) {
    const Form f = form(t.action, words, input, t.external ? std::string() : t.target.label);  // 자료에서 온 앱 이름은 말하지 않는다
    switch (t.status) {
        // 자료에서 온 값(볼륨·밝기·알림의 때)은 말하지 않는다. 안내 줄에만 보인다
        case Status::Succeeded: return t.say.empty() || (t.external && (t.action == Action::VolumeSet || t.action == Action::BrightnessSet || t.action == Action::RemindAdd)) ? f.head + f.done + "." + unasked(t) : t.say;
        case Status::Pending:
            return f.head + f.ask + (t.choices.size() > 1 ? " 후보가 여럿이라 골라 줘야 해." : "") + (pc::overwrites(t) ? " 같은 이름 파일을 덮어쓰게 돼." : "") + " 아래 단추를 누르면 할게.";
        case Status::Cancelled: return "알겠어, 취소했어. " + eun(title(t)) + " 하지 않았어.";
        case Status::Expired: return "승인을 받지 못해서 " + eun(title(t)) + " 하지 않았어.";
        default: return t.say.empty() ? f.head + f.cannot + "." + reason(whyOf(t)) : t.say;  // 어디까지 했는지 실행기가 확인해 쓴 문장
    }
}
inline std::string result(const Task& t) { return result(t, t.words, t.input); }
// `.` 없는 부탁의 맥락에 남기는 실제 결과. 승인 대기는 아직 하지 않았다고 남긴다
inline std::string record(const Task& t) { return t.status == Status::Pending ? eun(title(t)) + " 승인을 기다리는 중이라 아직 하지 않았어." : result(t); }

// 답 아래 안내 줄: 파일 경로·찾은 목록·알릴 말처럼 말하지 않은 것만. 간단한 명령은 빈 글이다
inline std::string detail(const Task& t) {
    if (t.status == Status::Pending) return pc::resultText(t);
    if (t.status != Status::Succeeded) return t.why.find('\n') == std::string::npos ? std::string() : t.why;
    switch (t.action) {
        case Action::OpenFile: case Action::OpenFolder: case Action::OpenUrl: case Action::FindFile: case Action::FindRecent: case Action::FileCopy: case Action::FileMove:
        case Action::FileRename: case Action::FileMkdir: case Action::FileNew: case Action::RemindList: case Action::RemindDelete: case Action::YoutubePlay: case Action::YoutubeNext: return t.why;
        case Action::MediaNow: return t.material;  // 제목·가수
        case Action::DocRead: case Action::DocAsk: return t.material + (t.material.empty() || t.why.empty() ? "" : "\n") + t.why;  // 요약이나 답, 어디까지 읽었는지
        case Action::VolumeSet: case Action::BrightnessSet: return t.external ? t.why : std::string();
        case Action::RemindAdd: return (t.external && !t.why.empty() ? t.why + "\n" : std::string()) + "알릴 말: " + alarms::splitSpec(t.words).text;
        default: return {};
    }
}

// /debug 에 남기는 작업: 창 제목(읽은 창 포함)은 실행 파일 이름만, 화면·클립보드·웹 자료에서 온 대상은 글을 남기지 않는다(§5, AS-08)
inline std::string windowName(const pc::Target& t) {
    const size_t at = t.label.rfind(" (");
    return at == std::string::npos ? std::string("창") : "창" + t.label.substr(at);
}
inline Task redacted(Task t) {
    if (pc::shownOnly(t.action)) t.material.clear();  // 곡 제목과 문서의 요약·답은 밖에서 온 글이다
    if (pc::docAction(t.action)) t.words.clear();
    if ((t.action == Action::YoutubePlay || t.action == Action::YoutubeNext) && t.status == Status::Succeeded) t.why.clear();  // 영상 제목·채널도 밖에서 온 글이다
    if (t.target.window || t.action == Action::Read) t.target.label = windowName(t.target);
    if (t.external) { t.why = whyOf(t); t.words.clear(); t.target.label = "(자료에서 온 대상)"; t.why = t.status == Status::Succeeded ? std::string() : t.why.substr(0, t.why.find('\n')); }
    return t;
}

// 앱이 정해 둔 말의 일본어(Issue #158 §2-5). 이 말과 글자까지 같으면 번역을 부르지 않고 바로 읽는다. 이름이나 숫자가 들어가는 말은 넣지 않는다(전처럼 번역한다).
// shortcut: 캐릭터마다 다른 말투는 담지 않아 흔한 말씨다. 캐릭터의 말투로 듣고 싶다는 말이 있으면 캐릭터마다 한 번 번역해 저장한다. 표에 없는 정해진 말도 전처럼 번역한다
struct Spoken { const char *ko, *ja; };
inline constexpr Spoken kSpoken[] = {
    {"할 일이 비어 있어서 아무것도 안 했어. 점 뒤에 할 일을 같이 써 줘.", "[normal]何をするか書いてないから、何もしなかったよ。点のあとに、やることも書いてね。"},
    {"하지 말라는 말이라서 아무것도 안 했어.", "[normal]しないでって言われたから、何もしなかったよ。"},
    {"검색어가 없어서 아무것도 안 했어. 찾을 말을 같이 써 줘.", "[normal]探す言葉がないから、何もしなかったよ。探したい言葉も書いてね。"},
    {"무슨 말인지 몰라서 아무것도 안 했어. 다르게 말해 주거나 점 없이 부탁해 줘.", "[normal]よく分からなかったから、何もしなかったよ。言い方を変えるか、点なしで頼んでみて。"},
    {"무슨 말인지 몰라서 기다리기를 만들지 않았어. 다르게 말해 줘.", "[normal]よく分からなかったから、待つのはやめておいたよ。言い方を変えてみて。"},
    {"무슨 말인지 몰라서 묶음을 만들지 않았어. 다르게 말해 줘.", "[normal]よく分からなかったから、まとめは作らなかったよ。言い方を変えてみて。"},
    {"승인 시간이 지나서 아무것도 하지 않았어.", "[normal]返事の時間が過ぎたから、何もしなかったよ。"},
    {"승인 시간이 지나서 아무것도 옮기지 않았어.", "[normal]返事の時間が過ぎたから、何も移さなかったよ。"},
    {"승인 시간이 지나서 기다리기를 만들지 않았어.", "[normal]返事の時間が過ぎたから、待つのはやめておいたよ。"},
    {"알겠어, 아무것도 하지 않았어.", "[normal]分かった、何もしなかったよ。"},
    {"알겠어, 아무것도 옮기지 않았어.", "[normal]分かった、何も移さなかったよ。"},
    {"알겠어, 기다리기를 만들지 않았어.", "[normal]分かった、待つのはやめておいたよ。"},
    {"이 실행에서는 기다렸다가 하기를 쓸 수 없어.", "[normal]今は、待ってからやるのは使えないよ。"},
    {"지금 기다리는 게 없어.", "[normal]今、待っているものはないよ。"},
    {"기다리는 게 없어.", "[normal]待っているものはないよ。"},
    {"저장한 묶음이 없어.", "[normal]保存したまとめはないよ。"},
    {"되돌릴 정리가 없어.", "[normal]元に戻す片づけはないよ。"},
    {"그런 곳은 가지 않아. 그래서 열지 않았어.", "[normal]そういう所には行かないよ。だから開かなかった。"},
    {"어느 것을 했어? 아래에서 골라 줘.", "[normal]どれをやったの？下から選んでね。"},
    {"볼륨을 올렸어.", "[normal]音量を上げたよ。"},
    {"볼륨을 내렸어.", "[normal]音量を下げたよ。"},
    {"소리를 껐어.", "[normal]音を消したよ。"},
    {"소리를 다시 켰어.", "[normal]音をまた出したよ。"},
    {"화면 밝기를 올렸어.", "[normal]画面を明るくしたよ。"},
    {"화면 밝기를 내렸어.", "[normal]画面を暗くしたよ。"},
    {"재생 상태를 바꿨어.", "[normal]再生を切り替えたよ。"},
    {"다음 곡으로 넘겼어.", "[normal]次の曲にしたよ。"},
    {"이전 곡으로 돌렸어.", "[normal]前の曲に戻したよ。"},
};
inline std::string spoken(const std::string& korean) { for (const Spoken& s : kSpoken) if (korean == s.ko) return s.ja; return {}; }

}  // namespace say
