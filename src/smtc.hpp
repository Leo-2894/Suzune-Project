#pragma once
// 미디어 재생 세션(SMTC) 읽기·보내기(Issue #131 ②). 몸체는 src/smtc.cpp(C++20 으로 빌드). MTA 스레드에서 부른다.
#include <string>

namespace smtc {
bool read(bool& session, bool& playing, std::string& track);  // 세션이 없으면 session=false. 읽기 실패면 false
bool send(int which);                                          // 0 재생/멈춤, 1 다음, 2 이전. 세션이 받았으면 true
}
