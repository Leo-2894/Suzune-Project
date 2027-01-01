cmake_minimum_required(VERSION 3.20)
project(Suzune VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  # /Zc:preprocessor: VS 2022(19.4x)의 기본 전처리기는 매크로 안의 raw 문자열을 깨뜨린다(Issue #93, GitHub Actions에서 드러났다)
  # /bigobj: 앱 헤더를 함께 짓는 파일은 디버그 빌드에서 구역 수 상한(C1128)을 넘는다. 컴파일러 판마다 구역 수가 달라 CI에서만 넘기도 하므로 모든 대상에 준다(PR #150 R1-2, #154)
  add_compile_options(/W4 /WX /utf-8 /EHsc /Zc:preprocessor /bigobj)
endif()
# 배포용 빌드(Issue #105): installer/package.ps1 이 -DSUZUNE_DIST=ON -DCMAKE_BUILD_TYPE=Release 로 쓴다.
# C/C++ 런타임을 실행 파일에 넣어 Visual C++ 재배포 패키지가 없는 PC 에서도 뜬다. build.cmd 의 빌드는 전과 같다.
option(SUZUNE_DIST "Installer build: link the C/C++ runtime into the executable" OFF)
if(SUZUNE_DIST)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

# WebView2 SDK(Microsoft.Web.WebView2 NuGet 패키지). 빌드(구성) 때 고정 버전을 받아 SHA-256 을 확인하고 정적 로더로 링크한다. 저장소에는 올리지 않는다.
# 앱이 실행 중에 받는 것은 사용자가 확인한 음성 설치뿐이다(Issue #103). 출처·버전·해시·라이선스: docs/operations/webview2-shell.md, THIRD_PARTY.md
set(WEBVIEW2_VERSION 1.0.4314.35)
set(WEBVIEW2_SHA256 90778deb1b77e36292828b4b5833c9255c27533f40e0ddd55891ae718944edc4)
set(WEBVIEW2_URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${WEBVIEW2_VERSION}/microsoft.web.webview2.${WEBVIEW2_VERSION}.nupkg)
set(WEBVIEW2_DIR ${CMAKE_BINARY_DIR}/_deps/webview2-${WEBVIEW2_VERSION})
if(NOT EXISTS ${WEBVIEW2_DIR}/build/native/include/WebView2.h OR NOT EXISTS ${WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib)
  set(WEBVIEW2_PKG ${CMAKE_BINARY_DIR}/_deps/webview2-${WEBVIEW2_VERSION}.nupkg)
  message(STATUS "WebView2 SDK ${WEBVIEW2_VERSION} 을 받아 SHA-256 을 확인해")
  # file(DOWNLOAD ... EXPECTED_HASH)의 불일치는 FATAL 이 아니라 일반 오류라 구성이 끝까지 돌며 그 파일을 풀어 버린다(실측으로 확인). 그래서 받은 뒤 SHA-256 을 직접 비교해
  # 다르면 파일을 지우고 FATAL_ERROR 로 바로 멈춘다. 압축 해제는 해시가 맞은 파일에만 실행된다.
  file(DOWNLOAD ${WEBVIEW2_URL} ${WEBVIEW2_PKG} TLS_VERIFY ON STATUS WEBVIEW2_DL)
  list(GET WEBVIEW2_DL 0 WEBVIEW2_DL_CODE)
  if(NOT WEBVIEW2_DL_CODE EQUAL 0)
    file(REMOVE ${WEBVIEW2_PKG})
    message(FATAL_ERROR "WebView2 SDK 를 받지 못했어: ${WEBVIEW2_DL} (${WEBVIEW2_URL})")
  endif()
  file(SHA256 ${WEBVIEW2_PKG} WEBVIEW2_ACTUAL_SHA256)
  if(NOT WEBVIEW2_ACTUAL_SHA256 STREQUAL WEBVIEW2_SHA256)
    file(REMOVE ${WEBVIEW2_PKG})
    message(FATAL_ERROR "WebView2 SDK 의 SHA-256 이 달라. 기대=${WEBVIEW2_SHA256} 실제=${WEBVIEW2_ACTUAL_SHA256} (${WEBVIEW2_URL})")
  endif()
  file(REMOVE_RECURSE ${WEBVIEW2_DIR})
  file(ARCHIVE_EXTRACT INPUT ${WEBVIEW2_PKG} DESTINATION ${WEBVIEW2_DIR} PATTERNS build/native/include/* build/native/x64/* LICENSE.txt NOTICE.txt)
endif()

add_executable(suzune WIN32 src/main.cpp src/smtc.cpp)
# C++/WinRT(미디어 재생 세션)는 C++20 코루틴 헤더가 필요해 이 파일만 C++20 으로 빌드한다(Issue #131 ②)
set_source_files_properties(src/smtc.cpp PROPERTIES COMPILE_OPTIONS /std:c++20)
target_include_directories(suzune PRIVATE ${WEBVIEW2_DIR}/build/native/include)
# /debug 파일에 적는 버전과 빌드 SHA. git 이 없거나 SHA 를 못 얻으면 정의하지 않고 코드가 "unknown" 을 쓴다. SHA 는 구성(configure) 시점 값이다.
target_compile_definitions(suzune PRIVATE SUZUNE_VERSION="${PROJECT_VERSION}")
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} OUTPUT_VARIABLE SUZUNE_GIT_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE SUZUNE_GIT_RC)
if(SUZUNE_GIT_RC EQUAL 0 AND SUZUNE_GIT_SHA)
  target_compile_definitions(suzune PRIVATE SUZUNE_BUILD_SHA="${SUZUNE_GIT_SHA}")
endif()
target_link_libraries(suzune PRIVATE ws2_32 bcrypt winhttp ${WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib version wtsapi32 advapi32 ole32 oleaut32 shell32 user32 shlwapi gdi32 windowscodecs dwmapi userenv winmm wbemuuid windowsapp normaliz)
# 웹 UI 파일을 실행 파일 옆에 둔다. 서버는 실행 파일 기준 web/ 에서 읽는다.
# 스즈네 인격은 내장 목록에서 빠졌다(Issue #79, 수작업 기준본은 docs/reference/). 이전 빌드가 남긴 복사본을 지운다.
add_custom_command(TARGET suzune POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/web $<TARGET_FILE_DIR:suzune>/web
  COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:suzune>/personas/suzune.txt
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/personas $<TARGET_FILE_DIR:suzune>/personas
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/prompts $<TARGET_FILE_DIR:suzune>/prompts
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/tools/kokoro $<TARGET_FILE_DIR:suzune>/kokoro)

enable_testing()
# 일본어 더빙: 번역 호출·취소·실패 구분과 작업자 프로세스. 가짜 HTTP 계층과 가짜 작업자(이 검사 실행 파일 자신)만 쓴다. 실제 호출·실제 런타임 없음.
add_executable(dub_tests tests/dub_tests.cpp)
target_link_libraries(dub_tests PRIVATE ws2_32 winhttp)
target_compile_definitions(dub_tests PRIVATE PERSONAS_DIR="${CMAKE_SOURCE_DIR}/personas" REFERENCE_PERSONA="${CMAKE_SOURCE_DIR}/docs/reference/suzune-persona.txt")
add_test(NAME dub_tests COMMAND dub_tests)
set_tests_properties(dub_tests PROPERTIES TIMEOUT 60)
# 답과 일본어를 한 호출로(Issue #158): 127.0.0.1 의 가짜 서버와 가짜 음성 엔진만 쓴다
add_executable(onecall_tests tests/onecall_tests.cpp)
target_link_libraries(onecall_tests PRIVATE ws2_32 bcrypt winhttp advapi32 ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv wbemuuid crypt32 normaliz)
target_compile_definitions(onecall_tests PRIVATE REFERENCE_PERSONA="${CMAKE_SOURCE_DIR}/docs/reference/suzune-persona.txt" INSTRUCTION_SHA="7480e4cde75a7232abb512e9ddfdb008d2e0f109646b9d8adf79fa5d20fcaa63")
add_test(NAME onecall_tests COMMAND onecall_tests)
set_tests_properties(onecall_tests PROPERTIES TIMEOUT 90)
# 문장마다 보이고 말하기(Issue #168): 위와 같은 가짜 서버와 가짜 음성 엔진만 쓴다
add_executable(sentence_tests tests/sentence_tests.cpp tests/quiet.cpp)
target_link_libraries(sentence_tests PRIVATE ws2_32 bcrypt winhttp advapi32 ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv wbemuuid crypt32 normaliz)
target_compile_definitions(sentence_tests PRIVATE REFERENCE_PERSONA="${CMAKE_SOURCE_DIR}/docs/reference/suzune-persona.txt")
add_test(NAME sentence_tests COMMAND sentence_tests)
set_tests_properties(sentence_tests PROPERTIES TIMEOUT 90)
# 음성 설치(Issue #103): 임시 폴더와 가짜 내려받기만 쓴다. 실제 네트워크·런타임 없음.
add_executable(voiceinstall_tests tests/voiceinstall_tests.cpp)
target_compile_definitions(voiceinstall_tests PRIVATE KOKORO_DIR="${CMAKE_SOURCE_DIR}/tools/kokoro")
target_link_libraries(voiceinstall_tests PRIVATE bcrypt winhttp)
add_test(NAME voiceinstall_tests COMMAND voiceinstall_tests)
set_tests_properties(voiceinstall_tests PROPERTIES TIMEOUT 60)
add_executable(stt_tests tests/stt_tests.cpp)  # 받아쓰기 기반(Issue #126). 합성한 소리만 쓰고 마이크·모델은 쓰지 않는다
target_link_libraries(stt_tests PRIVATE winmm)
add_test(NAME stt_tests COMMAND stt_tests)
add_executable(namecall_tests tests/namecall_tests.cpp)  # 이름 호출 판정(Issue #126 범위 2). 받아쓴 글만 쓴다
add_test(NAME namecall_tests COMMAND namecall_tests)
add_executable(dot_tests tests/dot_tests.cpp)  # `.` 명령·1차 동작 표·승인 규칙(Issue #131 ①). 가짜 실행기와 세는 공급자만 쓴다
add_test(NAME dot_tests COMMAND dot_tests)
add_executable(calendar_tests tests/calendar_tests.cpp)  # 구글 달력에 넣는 화면(Issue #175 바퀴 3). 가짜 실행기만 쓴다. 브라우저를 열지 않는다
add_test(NAME calendar_tests COMMAND calendar_tests)
add_executable(rates_tests tests/rates_tests.cpp)  # 환율처럼 지금 값을 알아야 하는 물음(Issue #175 바퀴 3). 가짜 모델·실행기만 쓴다
add_test(NAME rates_tests COMMAND rates_tests)
add_executable(tell_tests tests/tell_tests.cpp)  # `.` 명령의 캐릭터 답과 기록·맥락(Issue #131 결정 7726925383). 가짜 전송·실행기만 쓴다
add_test(NAME tell_tests COMMAND tell_tests)
add_executable(apply_tests tests/apply_tests.cpp)  # 응용 명령 보강(Issue #131 결정 7734443826). 실제 검사 함수 + 임시 폴더 + 메모리 속 장치
target_link_libraries(apply_tests PRIVATE ole32 shell32 user32 dwmapi userenv advapi32 normaliz)
add_test(NAME apply_tests COMMAND apply_tests)
add_executable(youtube_tests tests/youtube_tests.cpp)  # 작업 틀과 유튜브에서 찾아 틀기(Issue #139 순서 2). 가짜 화면·미디어·모델만 쓴다
target_link_libraries(youtube_tests PRIVATE ole32 shell32 user32 dwmapi userenv advapi32 normaliz)
add_test(NAME youtube_tests COMMAND youtube_tests)
set_tests_properties(youtube_tests PROPERTIES TIMEOUT 90)
add_executable(docs_tests tests/docs_tests.cpp)  # 문서 찾아서 요약하고 이어 묻기(Issue #139 순서 3). 임시 폴더의 지어낸 문서와 가짜 모델만 쓴다
target_link_libraries(docs_tests PRIVATE ole32 shell32 user32 dwmapi userenv advapi32 normaliz)
add_test(NAME docs_tests COMMAND docs_tests)
set_tests_properties(docs_tests PROPERTIES TIMEOUT 90)
add_executable(youtube_check EXCLUDE_FROM_ALL tools/youtube-check/main.cpp src/smtc.cpp)  # 실제 브라우저로 재는 개발용 도구(제품·CI 밖). 짓는 법: tools/youtube-check/README.md
target_link_libraries(youtube_check PRIVATE powrprof ws2_32 bcrypt winhttp advapi32 ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv wbemuuid windowsapp crypt32 normaliz)
add_executable(docs_check EXCLUDE_FROM_ALL tools/docs-check/main.cpp)  # 지어낸 문서와 실제 모델로 재는 개발용 도구(제품·CI 밖). 짓는 법: tools/docs-check/README.md
target_link_libraries(docs_check PRIVATE ws2_32 bcrypt winhttp advapi32 ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv crypt32 normaliz)
add_executable(standby_tests tests/standby_tests.cpp)  # 호출 대기(Issue #126 범위 2). 합성한 소리와 가짜 받아쓰기만 쓴다
add_test(NAME standby_tests COMMAND standby_tests)
add_executable(proactive_tests tests/proactive_tests.cpp)  # 먼저 말 걸기(Issue #126 범위 3). 시계를 흉내 낸 값만 쓴다
add_test(NAME proactive_tests COMMAND proactive_tests)
add_executable(alarm_tests tests/alarm_tests.cpp)  # 저장되는 알림(Issue #131 §6). 흉내 낸 시계와 임시 폴더만 쓴다(실제 알림 파일을 건드리지 않는다)
add_test(NAME alarm_tests COMMAND alarm_tests)
add_executable(chore_tests tests/chore_tests.cpp)  # 매일 할 일 챙기기(Issue #139 §4-3). alarm_tests 와 같은 방식이다
add_test(NAME chore_tests COMMAND chore_tests)
add_executable(bundle_tests tests/bundle_tests.cpp)  # 작업 환경 묶음(Issue #142 §4-2). 흉내 낸 실행기·창·소리·모델만 쓴다
add_test(NAME bundle_tests COMMAND bundle_tests)
add_executable(tidy_tests tests/tidy_tests.cpp)  # 폴더 정리와 되돌리기(Issue #142 §4-3, A3-06). 임시 폴더의 시험용 파일만 옮긴다. 앱 강제 종료는 자기 자식 프로세스로 흉내 낸다
target_link_libraries(tidy_tests PRIVATE shell32 ole32 advapi32 normaliz bcrypt crypt32)
add_test(NAME tidy_tests COMMAND tidy_tests)
set_tests_properties(tidy_tests PROPERTIES TIMEOUT 300)
add_executable(place_tests tests/place_tests.cpp)  # 말한 화면 열어 주기(Issue #144 v17). 흉내 낸 실행기·모델만 쓴다. 브라우저를 열지 않고 사이트에 연결하지 않는다
target_link_libraries(place_tests PRIVATE shell32 ole32 advapi32 normaliz bcrypt crypt32)
add_test(NAME place_tests COMMAND place_tests)
add_executable(bundle_live_tests tests/bundle_live_tests.cpp)  # 묶음의 실제 창 놓기. 시험이 만든 창만 옮긴다(window 라벨)
target_link_libraries(bundle_live_tests PRIVATE ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv advapi32 windowsapp)
add_test(NAME bundle_live_tests COMMAND bundle_live_tests)
add_executable(wait_tests tests/wait_tests.cpp)  # 기다렸다가 이어서 하기(Issue #142 §4-1). 흉내 낸 폴더·프로세스·배터리·시계만 쓴다
add_test(NAME wait_tests COMMAND wait_tests)
add_executable(wait_live_tests tests/wait_live_tests.cpp)  # 기다리기의 실제 값 읽기: 임시 폴더의 실제 파일과 창 없는 프로세스(ping). 창·소리 없음
target_link_libraries(wait_live_tests PRIVATE shell32 ole32 user32 wtsapi32)
add_test(NAME wait_live_tests COMMAND wait_live_tests)
add_executable(chat_tests tests/chat_tests.cpp)
target_compile_definitions(chat_tests PRIVATE PERSONAS_DIR="${CMAKE_SOURCE_DIR}/personas" REFERENCE_PERSONA="${CMAKE_SOURCE_DIR}/docs/reference/suzune-persona.txt" WEB_DIR="${CMAKE_SOURCE_DIR}/web")  # 배포하는 인격 파일이 읽히는지 검사한다
add_test(NAME chat_tests COMMAND chat_tests)
# Issue #93: 입력 감지 확장, 답 점검, 다시 받기. 가짜 HTTP 계층만 쓴다. 측정 문항 파일을 읽는다.
add_executable(answercheck_tests tests/answercheck_tests.cpp)
target_compile_definitions(answercheck_tests PRIVATE PROBE_DIR="${CMAKE_SOURCE_DIR}/tools/persona-gen-eval")
add_test(NAME answercheck_tests COMMAND answercheck_tests)
set_tests_properties(answercheck_tests PROPERTIES TIMEOUT 60)
# 중요한 대화 기억: 저장 지시·거절·저장소·암호화 파일·요청 구성·/mem. 임시 폴더와 가짜 값, 가짜 HTTP 계층만 쓴다.
add_executable(memory_tests tests/memory_tests.cpp)
add_test(NAME memory_tests COMMAND memory_tests)
set_tests_properties(memory_tests PROPERTIES TIMEOUT 60)
# PC 작업과 승인(Issue #121): 기본 거부·승인·만료·대상 재확인·제안 줄. 가짜 실행기와 가짜 HTTP 계층만 쓴다(실제 앱 실행·창 읽기·검색 없음).
add_executable(task_tests tests/task_tests.cpp)
target_compile_definitions(task_tests PRIVATE WEB_DIR="${CMAKE_SOURCE_DIR}/web")
add_test(NAME task_tests COMMAND task_tests)
set_tests_properties(task_tests PROPERTIES TIMEOUT 60)
add_executable(takeback_tests tests/takeback_tests.cpp)  # 부탁했다가 거둔 말(Issue #164). 가짜 실행기만 쓴다
target_link_libraries(takeback_tests PRIVATE normaliz)
add_test(NAME takeback_tests COMMAND takeback_tests)
# 앱 실행·창 전면화(Issue #121 ②)의 이름 맞추기·관리자 권한 판정. 앱을 실행하거나 창을 바꾸지 않는다(시스템 실행 파일의 매니페스트만 읽는다).
add_executable(pcwin_tests tests/pcwin_tests.cpp)
target_link_libraries(pcwin_tests PRIVATE ole32 shell32 user32 dwmapi userenv)
add_test(NAME pcwin_tests COMMAND pcwin_tests)
set_tests_properties(pcwin_tests PROPERTIES TIMEOUT 60)
# 소리·밝기·미디어·시스템 정보 실행기(Issue #131 ②). 가짜 장치와 장치 없음 경로만 쓴다(이 PC 의 소리·밝기·재생을 바꾸지 않는다).
add_executable(sysctl_tests tests/sysctl_tests.cpp src/smtc.cpp)
target_link_libraries(sysctl_tests PRIVATE ole32 oleaut32 wbemuuid windowsapp)
add_test(NAME sysctl_tests COMMAND sysctl_tests)
# 설치된 앱 하나의 소리·재생, 설정 화면, 스팀 게임(Issue #144 v18 §6). 가짜 PC만 쓴다.
add_executable(appctl_tests tests/appctl_tests.cpp)
target_link_libraries(appctl_tests PRIVATE shell32 ole32 advapi32 normaliz)
add_test(NAME appctl_tests COMMAND appctl_tests)
set_tests_properties(appctl_tests PROPERTIES TIMEOUT 60)
# 열기·찾기·파일 정리와 사용자 폴더 경계(Issue #131 ③). 임시 폴더를 허용 폴더로 넣어 실제 파일로 시험한다(열기는 가짜 함수로 기록만 한다).
add_executable(append_tests tests/append_tests.cpp)  # 있는 메모 끝에 더하기(Issue #175). 임시 폴더만 쓴다
target_link_libraries(append_tests PRIVATE shell32 ole32 advapi32 normaliz)
add_test(NAME append_tests COMMAND append_tests)
add_executable(ask_tests tests/ask_tests.cpp)  # 분명히 시킨 일은 바로, 그 밖은 묻기(Issue #175 바퀴 1). 가짜 실행기만 쓴다
target_link_libraries(ask_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 ole32 advapi32 normaliz)
add_test(NAME ask_tests COMMAND ask_tests)
add_executable(talk_tests tests/talk_tests.cpp)  # 나눈 이야기를 파일로(Issue #175). 가짜 모델과 임시 폴더만 쓴다
target_link_libraries(talk_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 ole32 advapi32 normaliz)
add_test(NAME talk_tests COMMAND talk_tests)
add_executable(deep_tests tests/deep_tests.cpp)  # 딥 서치(Issue #177). 가짜 공급자와 가짜 연결만 쓴다
target_link_libraries(deep_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 ole32 advapi32 normaliz)
add_test(NAME deep_tests COMMAND deep_tests)
add_executable(price_tests tests/price_tests.cpp)  # 최저가 찾기(Issue #177 순서 2). 가짜 공급자와 가짜 연결만 쓴다
target_link_libraries(price_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 ole32 advapi32 normaliz)
add_test(NAME price_tests COMMAND price_tests)
add_executable(write_tests tests/write_tests.cpp)  # 글을 적어 새 파일로 저장하기(Issue #175). 임시 폴더만 쓴다
target_link_libraries(write_tests PRIVATE shell32 ole32 advapi32 normaliz)
add_test(NAME write_tests COMMAND write_tests)
add_executable(files_tests tests/files_tests.cpp)
target_link_libraries(files_tests PRIVATE shell32 ole32 advapi32 normaliz)
add_test(NAME files_tests COMMAND files_tests)
set_tests_properties(files_tests PROPERTIES TIMEOUT 60)
add_executable(point_tests tests/point_tests.cpp)  # "방금 그 창", "그거"(Issue #175). 가짜 창과 파일만 쓴다
target_link_libraries(point_tests PRIVATE ole32 shell32 user32 advapi32 normaliz)
add_test(NAME point_tests COMMAND point_tests)
add_executable(inapp_tests tests/inapp_tests.cpp)  # 앱 안에서 하기의 규칙과 걸음(Issue #175 §6). 가짜 창과 가짜 모델만 쓴다
target_link_libraries(inapp_tests PRIVATE shell32 ole32 user32 advapi32 normaliz)
add_test(NAME inapp_tests COMMAND inapp_tests)
add_executable(inapp_live_tests tests/inapp_live_tests.cpp)  # 지어낸 창 30개(LV-09). 자기가 만든 창에만 키를 보낸다(window 라벨)
target_link_libraries(inapp_live_tests PRIVATE ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv advapi32 normaliz)
add_test(NAME inapp_live_tests COMMAND inapp_live_tests)
set_tests_properties(inapp_live_tests PROPERTIES TIMEOUT 300)
add_executable(pair_tests tests/pair_tests.cpp)  # 창 둘을 나란히 놓기(Issue #175). 가짜 창만 쓴다
target_link_libraries(pair_tests PRIVATE ole32 shell32 user32 advapi32 normaliz)
add_test(NAME pair_tests COMMAND pair_tests)
add_executable(zip_tests tests/zip_tests.cpp)  # 압축하기와 풀기(Issue #175). 임시 폴더의 지어낸 파일만 쓴다
target_link_libraries(zip_tests PRIVATE shell32 ole32 advapi32 normaliz)
add_test(NAME zip_tests COMMAND zip_tests)
set_tests_properties(zip_tests PROPERTIES TIMEOUT 120)
# 실제 클립보드 읽기(Issue #131 ④ §5). 클립보드를 덮어써서 window 라벨로 CI 에서만 돈다(사용자 PC 에서는 ctest -LE window 로 빠진다).
add_executable(clipset_tests tests/clipset_tests.cpp)  # 글을 클립보드에 넣기(Issue #175). 가짜 클립보드만 쓴다
target_link_libraries(clipset_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 ole32 advapi32 normaliz)
add_test(NAME clipset_tests COMMAND clipset_tests)
add_executable(clip_live_tests tests/clip_live_tests.cpp)
add_test(NAME clip_live_tests COMMAND clip_live_tests)
set_tests_properties(clip_live_tests PROPERTIES TIMEOUT 60)
set_tests_properties(sysctl_tests PROPERTIES TIMEOUT 60)
# 실제 앱 실행·창 전면화(Issue #121 PC-06). 시작 메뉴의 앱을 실제로 열고, 연 창만 닫는다. 시험 전부터 열려 있던 앱은 건드리지 않고 건너뛴다.
add_executable(pcwin_live_tests tests/pcwin_live_tests.cpp)
target_link_libraries(pcwin_live_tests PRIVATE ole32 shell32 user32 dwmapi userenv advapi32 ws2_32)
add_test(NAME pcwin_live_tests COMMAND pcwin_live_tests)
set_tests_properties(pcwin_live_tests PROPERTIES TIMEOUT 420)
# 캐릭터 목록·선택·전환·분리. 임시 폴더의 팩과 가짜 HTTP 계층만 쓴다(다시 시작 검사는 이 검사 실행 파일을 새 프로세스로 띄운다).
add_executable(state_tests tests/state_tests.cpp)  # 이름 읽는 법, PC 상태, 못 하는 일(Issue #162). 지어낸 이름과 흉내 낸 값만 쓴다. 실제 읽기는 창 없이 한 번 잰다
target_link_libraries(state_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32)
add_test(NAME state_tests COMMAND state_tests)
set_tests_properties(state_tests PROPERTIES TIMEOUT 60)
add_executable(watch_tests tests/watch_tests.cpp)  # 지켜보기의 규칙(Issue #159). 흉내 낸 값과 시계만 쓴다
target_link_libraries(watch_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 normaliz)
add_test(NAME watch_tests COMMAND watch_tests)
set_tests_properties(watch_tests PROPERTIES TIMEOUT 60)
add_executable(watch_chat_tests tests/watch_chat_tests.cpp)  # 지켜보기를 대화와 명령으로 쓰기(Issue #159). 가짜 모델과 가짜 PC 만 쓴다
target_link_libraries(watch_chat_tests PRIVATE ws2_32 winhttp crypt32 bcrypt user32 gdi32 shell32 normaliz)
add_test(NAME watch_chat_tests COMMAND watch_chat_tests)
set_tests_properties(watch_chat_tests PROPERTIES TIMEOUT 60)
add_executable(character_tests tests/character_tests.cpp)
target_compile_definitions(character_tests PRIVATE PERSONAS_DIR="${CMAKE_SOURCE_DIR}/personas" REFERENCE_PERSONA="${CMAKE_SOURCE_DIR}/docs/reference/suzune-persona.txt" WEB_DIR="${CMAKE_SOURCE_DIR}/web")
target_link_libraries(character_tests PRIVATE shell32)
add_test(NAME character_tests COMMAND character_tests)
set_tests_properties(character_tests PROPERTIES TIMEOUT 60)
# 상태 오버레이의 순수 로직(잔액 해석·조회 주기·토큰 합계·행 구성·단축키 해석). 가짜 HTTP·가짜 시계만 쓴다.
add_executable(overlay_tests tests/overlay_tests.cpp)
add_test(NAME overlay_tests COMMAND overlay_tests)
# /fm 투명 모드의 순수 로직(전환 상태·복귀·배치·명령·단축키 해석)
add_executable(fm_tests tests/fm_tests.cpp)
add_test(NAME fm_tests COMMAND fm_tests)
# /fm 창 쪽의 겹침(재배치 중의 전환 요청). 실제 창을 쓴다(검사 동안 시험 창이 잠깐 보인다).
add_executable(fm_window_tests tests/fm_window_tests.cpp)
target_link_libraries(fm_window_tests PRIVATE user32 gdi32 ole32 windowscodecs dwmapi)
add_test(NAME fm_window_tests COMMAND fm_window_tests)
set_tests_properties(fm_window_tests PROPERTIES TIMEOUT 60)
# 투명 모드의 배경만 비치는지: 실제 앱(모의 모드)을 띄워 화면의 점 색으로 본다. 실제 마우스와 키 입력을 보낸다.
add_executable(fm_clear_live_tests tests/fm_clear_live_tests.cpp)
target_link_libraries(fm_clear_live_tests PRIVATE user32 gdi32)
add_dependencies(fm_clear_live_tests suzune)
add_test(NAME fm_clear_live_tests COMMAND fm_clear_live_tests)
set_tests_properties(fm_clear_live_tests PROPERTIES TIMEOUT 180)
# 두 스레드가 동시에 창 순서를 바꿔도 항상 위가 남지 않는지(실제 창. 검사 동안 작은 빈 창이 잠깐 보인다).
add_executable(zorder_tests tests/zorder_tests.cpp)
target_link_libraries(zorder_tests PRIVATE user32 gdi32)
add_test(NAME zorder_tests COMMAND zorder_tests)
set_tests_properties(zorder_tests PROPERTIES TIMEOUT 60)
# 항상 위 해제가 끝내 안 될 때 나중에 다시 푸는지(Issue #93). 숨긴 창만 써서 화면에 보이지 않는다.
add_executable(zorder_release_tests tests/zorder_release_tests.cpp)
target_link_libraries(zorder_release_tests PRIVATE user32 gdi32)
add_test(NAME zorder_release_tests COMMAND zorder_release_tests)
set_tests_properties(zorder_release_tests PROPERTIES TIMEOUT 60)
# /fm 과 실제 오버레이: 끄면 오버레이의 항상 위가 매번 돌아오는지(실제 창. 검사 동안 시험 창이 잠깐씩 보인다).
add_executable(fm_overlay_tests tests/fm_overlay_tests.cpp)
target_link_libraries(fm_overlay_tests PRIVATE user32 gdi32 ole32 windowscodecs dwmapi)
add_test(NAME fm_overlay_tests COMMAND fm_overlay_tests)
set_tests_properties(fm_overlay_tests PROPERTIES TIMEOUT 300)
# 시험 앱에 실제 입력을 보내는 시험 도구(제품이 아니다)와 그 안전 조건 검사. 검사는 가짜 OS 만 쓰고 실제 입력을 보내지 않는다.
add_executable(suzune_input tools/input/main.cpp)
target_link_libraries(suzune_input PRIVATE user32 imm32)
add_executable(input_driver_tests tests/input_driver_tests.cpp)
add_test(NAME input_driver_tests COMMAND input_driver_tests)
# 메신저가 깜빡임 신호를 보내는지 보는 작은 프로그램(제품이 아니다, Issue #159 순서 0)과 스스로 깜빡이는 창으로 하는 확인(window 라벨)
add_executable(flash_probe tools/flash-probe/main.cpp)
target_link_libraries(flash_probe PRIVATE user32)
add_executable(flash_live_tests tests/flash_live_tests.cpp)
target_link_libraries(flash_live_tests PRIVATE user32)
add_dependencies(flash_live_tests flash_probe)
add_test(NAME flash_live_tests COMMAND flash_live_tests)
set_tests_properties(flash_live_tests PROPERTIES TIMEOUT 60)
add_executable(watchwin_live_tests tests/watchwin_live_tests.cpp)  # 지켜보기가 실제 창에서 하는 일(Issue #159). 자기 복사본을 시험 창으로 켠다
target_link_libraries(watchwin_live_tests PRIVATE ole32 shell32 user32 dwmapi userenv advapi32 ws2_32 gdi32 winhttp crypt32 bcrypt normaliz version)
add_test(NAME watchwin_live_tests COMMAND watchwin_live_tests)
set_tests_properties(watchwin_live_tests PROPERTIES TIMEOUT 120)
# 막힌 센서 호출에서도 종료가 끝나는지(실제 창·스레드. 검사 동안 오버레이 창이 잠깐 보인다). 멈추면 60초에 실패한다.
add_executable(overlay_window_tests tests/overlay_window_tests.cpp)
target_link_libraries(overlay_window_tests PRIVATE user32 gdi32)
add_test(NAME overlay_window_tests COMMAND overlay_window_tests)
set_tests_properties(overlay_window_tests PROPERTIES TIMEOUT 60)
# 전송 계층 시간 제한 검사: 이 PC 의 로컬 서버(127.0.0.1)만 쓴다. 외부 서버나 Ollama 를 부르지 않는다.
add_executable(transport_tests tests/transport_tests.cpp)
target_link_libraries(transport_tests PRIVATE ws2_32 winhttp)
add_test(NAME transport_tests COMMAND transport_tests)
# ChatGPT 공급자·연결(Issue #77): 가짜 인증·API 계층과 127.0.0.1 콜백만 쓴다. 실제 ChatGPT·Ollama 를 부르지 않는다.
add_executable(chatgpt_tests tests/chatgpt_tests.cpp)
target_compile_definitions(chatgpt_tests PRIVATE PERSONAS_DIR="${CMAKE_SOURCE_DIR}/personas" REFERENCE_PERSONA="${CMAKE_SOURCE_DIR}/docs/reference/suzune-persona.txt" PROMPTS_DIR="${CMAKE_SOURCE_DIR}/prompts" EVAL_CHECKLIST="${CMAKE_SOURCE_DIR}/tools/persona-gen-eval/checklist.json")
add_test(NAME chatgpt_tests COMMAND chatgpt_tests)
set_tests_properties(chatgpt_tests PROPERTIES TIMEOUT 60)
# 비서 실전 시험(Issue #175). live_trial 은 개발용 도구라 설치본에 넣지 않는다(쓰는 법: tools/live-trial/README.md). CI 는 짓기만 하고 돌리지 않는다.
set(TRIAL_LIBS ws2_32 bcrypt winhttp advapi32 ole32 oleaut32 shell32 shlwapi user32 dwmapi userenv wbemuuid windowsapp crypt32 normaliz wtsapi32 gdi32 version)
add_executable(live_trial tools/live-trial/main.cpp src/smtc.cpp)
target_link_libraries(live_trial PRIVATE ${TRIAL_LIBS})
# 딥 서치 재기(Issue #177). deep_trial 도 개발용이라 설치본에 넣지 않는다(쓰는 법: tools/deep-trial/README.md)
add_executable(deep_trial tools/deep-trial/main.cpp src/smtc.cpp)
target_link_libraries(deep_trial PRIVATE ${TRIAL_LIBS})
find_program(NODE_EXE node)
if(NODE_EXE)  # 예시 시험지 하나를 가짜 답만으로 돌려 기록을 본다. 진짜 요청은 없다
  add_test(NAME deep_trial_check COMMAND ${NODE_EXE} ${CMAKE_SOURCE_DIR}/tools/deep-trial/check.test.js $<TARGET_FILE:deep_trial> ${CMAKE_BINARY_DIR}/deep-trial-check)
  set_tests_properties(deep_trial_check PROPERTIES TIMEOUT 60)
endif()
add_executable(trial_tests tests/trial_tests.cpp src/smtc.cpp)
target_link_libraries(trial_tests PRIVATE ${TRIAL_LIBS})
add_test(NAME trial_tests COMMAND trial_tests)
add_test(NAME trial_live_tests COMMAND trial_tests --live)
set_tests_properties(trial_tests trial_live_tests PROPERTIES TIMEOUT 60)
# 실제 창을 만드는 시험은 window 라벨을 붙인다(Issue #93): 화면이 보이는 PC 에서 알리고 돌리거나, 돌릴 수 없는 환경에서 ctest -LE window 로 빼고 뺀 이름을 남긴다.
set_tests_properties(inapp_live_tests trial_live_tests flash_live_tests watchwin_live_tests bundle_live_tests fm_window_tests fm_clear_live_tests zorder_tests fm_overlay_tests overlay_window_tests pcwin_live_tests clip_live_tests PROPERTIES LABELS window)
# 모든 시험은 오류 창을 띄우지 않는다(Issue #91 SH-08): 실패는 종료 코드로만 남는다.
foreach(test calendar_tests inapp_tests inapp_live_tests ask_tests clipset_tests talk_tests deep_tests price_tests append_tests write_tests pair_tests zip_tests trial_tests watchwin_live_tests watch_chat_tests watch_tests takeback_tests flash_live_tests appctl_tests onecall_tests state_tests place_tests bundle_tests point_tests tidy_tests bundle_live_tests dub_tests voiceinstall_tests stt_tests namecall_tests standby_tests proactive_tests alarm_tests chore_tests wait_tests wait_live_tests apply_tests youtube_tests docs_tests dot_tests chat_tests answercheck_tests memory_tests character_tests overlay_tests fm_tests fm_window_tests fm_clear_live_tests zorder_tests zorder_release_tests fm_overlay_tests input_driver_tests overlay_window_tests transport_tests chatgpt_tests task_tests pcwin_tests pcwin_live_tests sysctl_tests files_tests clip_live_tests)
  target_sources(${test} PRIVATE tests/quiet.cpp)
endforeach()
# 헤더 의존성이 실제로 기록됐는지(Issue #93). 빌드 환경 자체의 검사라 Ninja 에서만 돈다.
if(CMAKE_GENERATOR STREQUAL "Ninja")
  add_test(NAME header_deps COMMAND ${CMAKE_COMMAND} -DNINJA=${CMAKE_MAKE_PROGRAM} -DBUILD_DIR=${CMAKE_BINARY_DIR} -P ${CMAKE_SOURCE_DIR}/tests/header_deps.cmake)
endif()
