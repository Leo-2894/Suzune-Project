// 이름 호출 판정(Issue #126 범위 2, VO-07·VO-08). 받아쓴 글의 맨 앞이 부르는 이름인지만 본다. 마이크·모델 없음.
#include <cstdio>
#include <string>
#include <vector>
#include "../src/namecall.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static namecall::Match m(const std::string& text, std::vector<std::string> names) { return namecall::match(text, names); }

int main() {
    const std::vector<std::string> rei{"레이"}, suzune{"스즈네"}, three{"스즈네", "레이", "아스카"};

    // 맨 앞에 부르면 호출. 이름 뒤 말은 부탁으로 넘긴다
    CHECK(m("스즈네", suzune).called && m("스즈네", suzune).request.empty());
    CHECK(m("스즈네.", suzune).called && m("스즈네.", suzune).request.empty());
    CHECK(m("스즈네야", suzune).called && m("스즈네야", suzune).request.empty());
    CHECK(m("레이, 메모장 열어 줘.", rei).called && m("레이, 메모장 열어 줘.", rei).request == "메모장 열어 줘.");
    CHECK(m("레이야 지금 몇 시야?", rei).request == "지금 몇 시야?");
    CHECK(m("스즈네 메모장 열어줘", suzune).request == "메모장 열어줘");
    CHECK(m("아스카", three).called && m("아스카", three).name == "아스카");

    // 받아쓰기 흔들림은 받아 준다(모음 ㅔ/ㅐ, 자모 하나)
    CHECK(m("래이, 지금 몇 시야", rei).called);

    // 두 음절 이하 이름은 뒤에 공백만 오면 호출이 아니다: 방송 말소리에서 "레이 <문장>"으로 잘못 받아쓴 것이 잘못된 호출의 전부였다(v2, PR #130 측정).
    // 끝·문장부호·부르는 말끝(아·야·님·씨)이 와야 한다. 세 음절 이상은 공백 뒤 부탁도 받는다
    CHECK(!m("레이 지금 몇 시야", rei).called);
    CHECK(!m("레이 레이 하는 노래 알아?", rei).called);
    CHECK(m("레이야 불 꺼 줘", rei).called && m("레이야 불 꺼 줘", rei).request == "불 꺼 줘");
    CHECK(m("레이! 불 꺼 줘", rei).called);
    // 두 음절 이하 이름만 부른 것도 호출이 아니다: 방송 말의 짧은 조각을 "레이"로만 받아쓴 것이 빔 2개에서 61분에 10번(v2 측정). 명세 v2는 이름만 짧게 부른 것을 놓쳐도 된다
    CHECK(!m("레이", rei).called);
    CHECK(!m("레이..", rei).called);
    CHECK(!m("레이?", rei).called);
    CHECK(!m("레이야", rei).called);
    CHECK(m("스즈네 불 꺼 줘", three).called && m("스즈네 불 꺼 줘", three).request == "불 꺼 줘");
    CHECK(m("스즈내, 메모장 열어 줘", suzune).called);
    CHECK(m("스지네", suzune).called);
    CHECK(m("스즈 네, 불 꺼 줘", suzune).called && m("스즈 네, 불 꺼 줘", suzune).request == "불 꺼 줘");

    // 이름으로 시작하는 다른 낱말, 비슷한 말머리, 가운데 나온 이름은 호출이 아니다
    CHECK(!m("레이저 포인터 어디 있어", rei).called);
    CHECK(!m("레이스 보러 가자", rei).called);
    CHECK(!m("에이 그건 아니지", rei).called);
    CHECK(!m("데이터를 정리했어", rei).called);
    CHECK(!m("어제 스즈네 봤어", suzune).called);
    CHECK(!m("스즈키 씨가 왔어", suzune).called);
    CHECK(!m("", three).called);
    CHECK(!m("Thank you.", three).called);
    CHECK(!m("레이", {}).called);

    // 부르는 이름: 한글 1~6음절만, 최대 3개, 겹치면 하나
    CHECK(namecall::validName("레이") && namecall::validName("스즈네"));
    CHECK(!namecall::validName("Rei") && !namecall::validName("") && !namecall::validName("가나다라마바사") && !namecall::validName("레 이"));
    const std::vector<std::string> parsed = namecall::parseNames("스즈네, 레이 ,Rei,레이,아스카,하나 더");
    CHECK(parsed.size() == 3 && parsed[0] == "스즈네" && parsed[1] == "레이" && parsed[2] == "아스카");
    CHECK(namecall::joinNames(parsed) == "스즈네,레이,아스카");

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("namecall_tests ok\n");
    return 0;
}
