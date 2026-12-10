#pragma once
// 시험·개발용 실행이 사용자 화면에 오류 창(abort, 디버그 단언, 충돌 창)을 띄우지 않게 한다(Issue #91 SH-08). 실패는 stderr 와 종료 코드로만 남는다.
#include <crtdbg.h>
#include <initializer_list>
#include <cstdlib>
#include <windows.h>

inline void quietErrors() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) { (void)type; (void)_CrtSetReportMode(type, _CRTDBG_MODE_FILE); (void)_CrtSetReportFile(type, _CRTDBG_FILE_STDERR); }  // Release 에서는 뒤의 두 호출이 사라진다
}
