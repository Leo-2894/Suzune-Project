// 모든 시험 실행 파일에 함께 넣는다(CMakeLists.txt). main 앞에서 오류 창을 끈다.
#include "../src/quiet.hpp"
static const int quiet = (quietErrors(), 0);
