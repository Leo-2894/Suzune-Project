# Issue #93: 증분 빌드가 헤더 변경을 놓치지 않는지 확인한다. 구성할 때와 빌드할 때의 콘솔 코드 페이지가 다르면 Ninja 가 /showIncludes 줄을 알아보지 못해
# 오류 없이 의존성 0개로 기록한다. 이 저장소의 C++ 파일은 모두 저장소 헤더를 포함하므로 "#deps 0" 은 곧 그 상태다.
execute_process(COMMAND "${NINJA}" -C "${BUILD_DIR}" -t deps OUTPUT_VARIABLE log RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "ninja -t deps 를 실행하지 못했어(${rc})")
endif()
if(NOT log MATCHES "\\.obj: #deps [1-9]")
  message(FATAL_ERROR "헤더 의존성 기록이 하나도 없어. 콘솔 코드 페이지를 맞춰(chcp 65001) 새로 구성해: cmake --fresh (build.cmd 가 한다)")
endif()
string(REGEX MATCHALL "[^\r\n]*\\.obj: #deps 0[^\r\n]*" empty "${log}")
if(empty)
  message(FATAL_ERROR "헤더 의존성이 0개인 대상이 있어. 증분 빌드가 헤더 변경을 놓친다:\n${empty}\nchcp 65001 뒤 cmake --fresh 로 새로 구성해(build.cmd 가 한다)")
endif()
