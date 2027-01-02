// 바로 앞에서 한 일의 대상을 "방금 그 창", "그거"로 가리킨 말(Issue #175 바퀴 1). 가짜 창과 파일만 쓴다
#include <array>
#include <cstdio>
#include <vector>
#include "../src/tasks.hpp"

static int failures = 0;
using pc::Action; using pc::Failure; using pc::Status;

struct Desk : pc::Executor {
    std::string ran;
    bool supports(Action) const override { return true; }
    pc::Found find(Action a, const std::string& w) override {
        const std::string head = pc::trimmed(pc::saidName(w)); const bool file = a == Action::FindFile || a == Action::OpenFile || a == Action::FileMove || a == Action::FileRename || a == Action::FileCopy;
        const std::vector<std::string> has = file ? std::vector<std::string>{"장보기.txt", "여행.txt"} : std::vector<std::string>{"메모장", "그림판", "계산기"};
        for (const std::string& n : has) if (n == head || (!file && n + " 창" == head)) { pc::Target t{n, file ? "C:\\문서\\" + n : n, "", 0, 0}; if (a == Action::FileMove) t.to = "C:\\음악\\" + n; return {Failure::None, "", {t}}; }
        return {Failure::NoTarget, "없어: " + w, {}};
    }
    pc::Done run(Action a, const pc::Target& t) override { ran += std::string(pc::actionCode(a)) + " " + t.label + "; "; return {}; }
};
struct Rig {
    std::shared_ptr<Desk> desk = std::make_shared<Desk>(); pc::TaskBook book; bool dot;
    explicit Rig(bool d) : dot(d) { book.use(desk); }
    pc::Task go(const char* a, const std::string& w, const std::string& in) { return book.propose(a, w, in, false, false, dot); }
};

int main() {
    for (const bool dot : {false, true}) {
        struct Row { const char *a, *w, *in; bool now; };  // now: 묻지 않고 바로 한다
        const auto look = [&](const char* what, const std::vector<std::array<const char*, 3>>& before, const std::vector<Row>& rows, const std::string& name) {
            for (const Row& r : rows) {
                Rig g(dot); for (const auto& b : before) if (g.go(b[0], b[1], b[2]).status != Status::Succeeded) { std::printf("앞의 일을 못 함: %s\n", b[2]); ++failures; }
                g.desk->ran.clear(); const pc::Task t = g.go(r.a, r.w, r.in); const bool said = !dot || pc::squash(r.in).find(pc::squash(name)) != std::string::npos, now = r.now && said; const std::string want = now ? std::string(r.a) + " " + name + "; " : "";
                if (g.desk->ran != want || (now && t.input != r.in) || (r.now && !said && (t.status != Status::Pending || t.choices.size() != 1 || t.choices[0].label != name))) { std::printf("%s%s %s [%s|%s] → %s (%s)\n", what, dot ? "." : "", r.in, r.a, r.w, g.desk->ran.c_str(), t.why.c_str()); ++failures; }
            }
        };
        const std::vector<std::array<const char*, 3>> opened = {{"launch", "그림판 > Paint", "그림판 켜 줘"}};
        look("창", opened, {{"window.min", "방금 그 창", "방금 그 창 내려 줘", true}, {"window.min", "그림판", "방금 켠 거 최소화해 줘", true}, {"window.max", "", "그 창 크게 해 줘", true}, {"window.max", "지금 창", "아까 연 창 최대화해 줘", true}, {"window.restore", "그 앱", "그 앱 창 원래 크기로 돌려 줘", true},
            // 하지 말라는 말, 다른 것을 고른 제안
            {"window.min", "방금 그 창", "방금 그 창 내리지 마", false}, {"window.min", "그림판", "방금 켠 거 최소화 안 해도 돼", false}, {"window.min", "메모장", "방금 그 창 내려 줘", false}}, "그림판");
        look("창 둘", {{"launch", "메모장", "메모장이랑 그림판 켜 줘"}, {"launch", "그림판", "메모장이랑 그림판 켜 줘"}}, {{"window.min", "그림판", "방금 그 창 내려 줘", false}, {"window.min", "방금 그 창", "방금 그 창 내려 줘", false}, {"window.min", "그림판", "그림판 내려 줘", true}}, "그림판");
        look("다른 일 뒤", {{"launch", "그림판", "그림판 켜 줘"}, {"find.file", "장보기.txt", "장보기.txt 찾아 줘"}}, {{"window.min", "그림판", "방금 그 창 내려 줘", false}, {"window.min", "그 창", "그 창 내려 줘", false}}, "그림판");
        look("앞의 일 없음", {}, {{"window.min", "그림판", "방금 그 창 내려 줘", false}, {"file.move", "장보기.txt > 음악", "그거 음악 폴더로 옮겨 줘", false}}, "");
        const std::vector<std::array<const char*, 3>> found = {{"find.file", "장보기.txt", "장보기.txt 있는지 찾아 줘"}};
        look("창 이름", {}, {{"window.min", "그림판", "그림판 내려 줘", true}, {"window.min", "그림판", "그림판 최소화하고 계산기 켜 줘", true}, {"window.min", "그림판", "손님 오시니까 그림판 창 내려 줘", true}, {"window.min", "그림판", "그림판 창 내려 주면 안 돼?", true && dot}, {"window.max", "그림판", "그림판 창 최대로 키워 줘", true}, {"window.restore", "그림판", "그림판 원래 크기로 돌려 줘", true},
            {"window.min", "그림판", "언니가 그림판 창 내려 놨어", false}, {"window.min", "그림판", "그림판 최소화하면 메모리 덜 먹어?", false}, {"window.max", "그림판", "그림판 최대화하는 단축키 뭐야", false}, {"window.max", "그림판", "어제 그림판 최대화해 줘서 고마워", false}, {"window.restore", "그림판", "그림판 원래 크기로 돌아왔어?", false}, {"window.min", "그림판", "그림판 내려야 하나", false}, {"window.min", "그림판", "그림판 말고 메모장 내려 줘", false}, {"window.min", "그림판", "그림판 창 최소화 안 해도 돼", false}}, "그림판");
        look("창 크기를 시키지 않은 말", {}, {{"window.restore", "그림판", "그림판 원래 크기가 어땠더라", false}, {"window.restore", "그림판", "그림판 원래 크기 적어 줘", false}, {"window.restore", "그림판", "그림판 원래 크기 버튼 안 보여", false}, {"window.restore", "그림판", "그림판 원래 크기 참 작네", false}, {"window.restore", "그림판", "그림판 원래대로 됐네", false}, {"window.restore", "그림판", "그림판 원래대로 하는 키 알려 줘", false},
            {"window.min", "그림판", "그림판 최소화 모양이 바뀌었네", false}, {"window.min", "그림판", "그림판 최소화 단축키 외웠어?", false}, {"window.min", "그림판", "그림판 최소화 어디 눌러야 돼", false}, {"window.min", "그림판", "그림판 최소화 어떻게 하는 거야", false}, {"window.min", "그림판", "그림판 저절로 최소화돼", false}, {"window.min", "그림판", "그림판 자꾸 내려가서 귀찮아", false}, {"window.min", "그림판", "그림판 최소화하고 산책했어", false}, {"window.min", "그림판", "그림판 최소화하기 싫다", false},
            {"window.max", "그림판", "그림판 최대화 단추 어느 쪽이지", false}, {"window.max", "그림판", "그림판 전체 화면이라 눈부셔", false}, {"window.max", "그림판", "그림판 전체 화면 괜찮네", false}, {"window.max", "그림판", "그림판 전체 화면 기능 소개해 줘", false}, {"window.max", "그림판", "그림판은 다음에 크게 볼게", false}, {"window.max", "그림판", "그림판 전체 화면 말고", false}}, "그림판");
        look("창 크기를 그대로 두라거나 망설이는 말", {}, {{"window.restore", "그림판", "그림판 이제 원래대로 놔둬", false}, {"window.restore", "그림판", "그림판은 원래대로 두자", false}, {"window.restore", "그림판", "그림판 원래 크기 좀 재 봐", false}, {"window.restore", "그림판", "그림판 원래 크기로 돌려 달라던 게 누구였지", false},
            {"window.max", "그림판", "그림판 크게 볼래 말래", false}, {"window.max", "그림판", "그림판 전체 화면으로 볼래 말래 모르겠어", false},
            {"window.min", "그림판", "그림판 숨겨 달라는 얘기 아니었어", false},
            {"window.restore", "그림판", "그림판 원래대로", true}, {"window.restore", "그림판", "그림판 원래 크기로 놔 줘", true}, {"window.restore", "그림판", "그림판 원래 크기 부탁해", true}}, "그림판");
        look("창 크기를 시킨 말", {}, {{"window.restore", "그림판", "그림판 원래 크기로 해 줄래?", true}, {"window.restore", "그림판", "그림판 원래대로 바꿔 줘", true}, {"window.restore", "그림판", "그림판 원래 크기로 좀 해 줘", true}, {"window.restore", "그림판", "그림판 원래 크기", true},
            {"window.max", "그림판", "그림판 전체 화면으로 만들어 줘", true}, {"window.max", "그림판", "그림판 전체 화면으로 볼래", true}, {"window.max", "그림판", "그림판 크게 띄워 줘", true}, {"window.max", "그림판", "그림판 최대화 지금", true}, {"window.max", "그림판", "그림판 최대화 단추 눌러 줘", true},
            {"window.min", "그림판", "그림판 잠깐 내려 두자", true}, {"window.min", "그림판", "그림판 최소화 좀", true}, {"window.min", "그림판", "그림판 최소화 바로", true}, {"window.min", "그림판", "그림판 최소화하고 이거 뭐야", true}}, "그림판");
        look("파일", found, {{"file.rename", "여행.txt > 휴가.txt", "여행.txt 이름을 휴가.txt로 바꾸지 마", false}, {"file.rename", "장보기.txt > 휴가.txt", "동생이 장보기.txt 이름을 휴가.txt로 바꿔 놨어", false}, {"file.move", "장보기.txt > 음악", "그거 음악 폴더로 옮겨 줘", true}, {"file.move", "그거 > 음악", "방금 찾은 파일 음악 폴더로 옮겨 줘", true}, {"open.file", "장보기", "그 파일 열어 줘", true}, {"file.rename", "장보기.txt > 목록.txt", "그거 이름을 목록.txt로 바꿔 줘", true},
            {"file.move", "장보기.txt > 음악", "그거 음악 폴더로 옮기지 마", false}, {"file.move", "장보기.txt > 음악", "동생이 그거 음악 폴더로 옮겨 놨어", false}, {"file.move", "장보기.txt > 음악", "나는 매번 그거 음악 폴더로 옮겨", false}, {"file.move", "여행.txt > 음악", "그거 음악 폴더로 옮겨 줘", false},
            {"file.move", "장보기.txt > 음악", "그거랑 그 파일 음악 폴더로 옮겨 줘", false}}, "장보기.txt");
        look("옮긴 뒤", {{"file.move", "여행.txt > 음악", "여행.txt 음악 폴더로 옮겨 줘"}}, {{"open.file", "그거", "그거 열어 줘", true}}, "여행.txt");
    }
    for (const bool dot : {false, true}) for (const char* in : {"방금 그 창만 닫아 줘", "방금 그 창까지 닫아 줘", "방금 그 창마저 닫아 줘"}) for (const char* w : {"그 창", "그림판", "그림판 > Paint"}) { Rig g(dot); g.go("launch", "그림판", "그림판 켜 줘"); g.desk->ran.clear(); const Status s = g.go("window.close", w, in).status; if (!g.desk->ran.empty() || (s != Status::Pending && std::string(w) != "그 창")) ++failures, std::printf("%s [%s]%s\n", in, w, dot ? " ." : ""); }
    { Rig g(true); g.go("launch", "그림판", "그림판 켜 줘"); g.desk->ran.clear(); if (g.go("window.min", "그림판 > Paint", "방금 그 창 내려 줘").status != Status::Pending || !g.desk->ran.empty()) ++failures, std::printf("점 명령의 방금 그 창\n"); }
    for (const bool dot : {false, true}) { Rig g(dot); g.go("launch", "그림판", "그림판 켜 줘"); g.desk->ran.clear(); const pc::Task t = g.go("window.close", "그 창", "방금 그 창 닫아 줘"); if (!g.desk->ran.empty() || t.status != Status::Pending || t.choices.size() != 1 || t.choices[0].label != "그림판") ++failures, std::printf("방금 그 창 닫기\n"); }
    { Rig g(false); long long now = 5000; g.book.nowMs = [&now] { return now; }; g.go("launch", "그림판", "그림판 켜 줘"); now += 600001; g.desk->ran.clear(); g.go("window.min", "그 창", "방금 그 창 내려 줘"); if (!g.desk->ran.empty()) ++failures, std::printf("10분이 지난 창\n"); }
    { std::string in; while (in.size() < 3900) in += "방금 그 창 내려 줘 "; Rig g(false); g.go("launch", "그림판", "그림판 켜 줘"); g.desk->ran.clear(); g.go("window.min", "그 창", in); if (!g.desk->ran.empty()) ++failures, std::printf("긴 말\n"); }
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("point_tests ok\n"); return 0;
}
