// 구글 달력의 새 일정 화면을 제목과 때만 채워 연다(Issue #175 바퀴 3, 사용자 결정). 저장은 사용자가 누른다. 로그인하지 않고, 달력을 읽거나 쓰지 않는다
#pragma once
#include <functional>
#include <memory>
#include <string>
#include "tasks.hpp"

namespace calendar {
constexpr size_t kMaxTitleBytes = 300;
constexpr const char* kOpened = "구글 달력에 넣는 화면을 열었어. 맞는지 보고 저장을 눌러 줘.";
constexpr const char* kSaveYourself = "화면만 열었어. 저장은 직접 눌러야 달력에 들어가.";  // 점 없는 대화에서는 모델의 말이 나가므로 알림줄이 알린다(#175 P-13)

inline std::string escaped(const std::string& s) {
    static const char* const hex = "0123456789ABCDEF"; std::string o;
    for (const unsigned char c : s) if (c < 0x80 && std::isalnum(c)) o += static_cast<char>(c); else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    return o;
}
// due 는 이 PC 시각의 초다. 때에 시간대를 붙이지 않아 사용자의 달력이 쓰는 시간대로 읽는다. 구글로 가는 것은 제목과 때뿐이다
// shortcut: 끝나는 때는 한 시간 뒤로 둔다. "세 시부터 다섯 시까지"를 알아듣게 하려면 넓힌다
inline std::string stamp(long long due) {
    const alarms::Date d = alarms::dateOf(due / alarms::kDay); const int s = static_cast<int>(due % alarms::kDay); char b[32];
    std::snprintf(b, sizeof b, "%04d%02d%02dT%02d%02d00", d.y, d.m, d.d, s / 3600, s % 3600 / 60); return b;
}
inline std::string address(const std::string& title, long long due) { return "https://calendar.google.com/calendar/render?action=TEMPLATE&text=" + escaped(title) + "&dates=" + stamp(due) + "/" + stamp(due + 3600); }

// 일정 화면만 이 실행기가 하고 나머지는 base 가 한다. 여는 것도 base 의 주소 열기다. agreed 는 전에 승인한 적이 있는지, agree 는 승인한 사실만 남긴다
struct Executor : pc::Executor {
    Executor(std::shared_ptr<pc::Executor> b, std::function<long long()> n, std::function<bool()> ok, std::function<void()> save) : base(std::move(b)), now(std::move(n)), agreed(std::move(ok)), agree(std::move(save)) {}
    std::shared_ptr<pc::Executor> base; std::function<long long()> now; std::function<bool()> agreed; std::function<void()> agree;
    bool supports(pc::Action a) const override { return base->supports(a == pc::Action::CalendarAdd ? pc::Action::OpenUrl : a); }
    pc::Found find(pc::Action a, const std::string& w) override {
        using pc::Failure; if (a != pc::Action::CalendarAdd) return base->find(a, w);
        const alarms::Spec s = alarms::splitSpec(w); const alarms::When when = alarms::parseWhen(s.when);
        if (!when.ok) return {Failure::NoTarget, pc::kNoCalendarTime, {}};
        if (when.repeat) return {Failure::NoTarget, "되풀이되는 일정은 채우지 못해. 한 번짜리로 말해 줘.", {}};
        const long long t = now(), due = alarms::resolve(when, t);
        if (!due) return {Failure::NoTarget, "이미 지났거나 없는 날짜야.", {}};
        if (s.text.size() > kMaxTitleBytes) return {Failure::NoTarget, "일정 제목이 너무 길어.", {}};
        pc::Target x{alarms::dueText(due, t) + "부터 한 시간 · " + s.text, address(s.text, due), "", 0, 0}; const bool first = !agreed();
        const long long days = due / alarms::kDay - t / alarms::kDay; const bool moved = !when.plus && ((!when.month && when.weekday < 0 && days != (std::max)(0, when.ahead)) || (when.month && !when.year && days > 180));  // 말한 때가 이미 지나 다른 날로 밀렸다(#175 P-11)
        x.unsure = first || moved || due % alarms::kDay == 0;  // 밤 12시는 어느 날인지 갈린다
        return {Failure::None, !first && x.unsure ? "말한 때가 이미 지났거나 어느 날인지 갈려서, 위의 때가 맞는지 봐 줘." : first ? "누르면 위에 적힌 제목과 때가 구글(calendar.google.com)로 가고, 저장은 네가 직접 눌러. 한 번 승인하면 다음부터는 묻지 않고 열어." : "", {x}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (a != pc::Action::CalendarAdd) return base->run(a, t);
        pc::Target page; page.label = t.label; page.path = t.path;
        const pc::Done d = base->run(pc::Action::OpenUrl, page); if (d.fail != pc::Failure::None) return {d.fail, "구글 달력 화면을 열지 못했어."};
        if (!agreed()) agree();
        return pc::told(kSaveYourself, kOpened);
    }
};
}  // namespace calendar
