// 창 놓기 시제품(Issue #142 순서 0, 4-2)의 자리 계산. 창을 만들지 않는다.
#include <cstdio>
#include "../tools/place-proto/place.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL place_proto_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static bool same(const RECT& a, const RECT& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }

int main() {
    using place::Spot;
    const RECT primary{0, 0, 1920, 1040}, second{1920, 0, 3840, 1040};
    const std::vector<RECT> works{primary, second};
    CHECK(same(place::target(Spot::Left, primary, {}, works, primary), RECT{0, 0, 960, 1040}));
    CHECK(same(place::target(Spot::Right, second, {}, works, primary), RECT{2880, 0, 3840, 1040}));
    CHECK(same(place::target(Spot::Max, second, {}, works, primary), second));
    // 저장한 위치가 화면 안이면 그대로, 두 모니터에 걸쳐도 반 이상 보이면 그대로
    CHECK(same(place::target(Spot::Saved, primary, {100, 100, 900, 700}, works, primary), RECT{100, 100, 900, 700}));
    CHECK(same(place::target(Spot::Saved, primary, {1800, 100, 2600, 700}, works, primary), RECT{1800, 100, 2600, 700}));
    // 모니터가 빠져 화면 밖이면 주 모니터 가운데로, 크기는 그대로
    CHECK(same(place::target(Spot::Saved, primary, {4000, 100, 4800, 700}, works, primary), RECT{560, 100, 1360, 700}));
    // 반 넘게 밖이면 옮긴다. 작업 영역보다 크면 줄인다
    CHECK(same(place::target(Spot::Saved, primary, {-700, 0, 100, 600}, {primary}, primary), RECT{560, 0, 1360, 600}));
    CHECK(same(place::target(Spot::Saved, primary, {-100, -100, 3000, 2000}, {primary}, primary), primary));
    CHECK(place::matches({0, 0, 960, 1040}, {7, -8, 962, 1040}) && !place::matches({0, 0, 960, 1040}, {0, 0, 1200, 1040}));
    CHECK(place::spotOf("왼쪽") == Spot::Left && place::spotOf("저장") == Spot::Saved && place::spotOf("위") == Spot::Unknown);
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::puts("place_proto_tests: ok");
    return 0;
}
