cmake_minimum_required(VERSION 3.20)
project(Suzune VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/W4 /WX /utf-8 /EHsc)
endif()

add_executable(suzune src/main.cpp)
# /debug 파일에 적는 버전과 빌드 SHA. git 이 없거나 SHA 를 못 얻으면 정의하지 않고 코드가 "unknown" 을 쓴다. SHA 는 구성(configure) 시점 값이다.
target_compile_definitions(suzune PRIVATE SUZUNE_VERSION="${PROJECT_VERSION}")
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} OUTPUT_VARIABLE SUZUNE_GIT_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE SUZUNE_GIT_RC)
if(SUZUNE_GIT_RC EQUAL 0 AND SUZUNE_GIT_SHA)
  target_compile_definitions(suzune PRIVATE SUZUNE_BUILD_SHA="${SUZUNE_GIT_SHA}")
endif()
target_link_libraries(suzune PRIVATE ws2_32 bcrypt winhttp)
# 웹 UI 파일을 실행 파일 옆에 둔다. 서버는 실행 파일 기준 web/ 에서 읽는다.
add_custom_command(TARGET suzune POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/web $<TARGET_FILE_DIR:suzune>/web
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/personas $<TARGET_FILE_DIR:suzune>/personas)

enable_testing()
add_executable(chat_tests tests/chat_tests.cpp)
target_compile_definitions(chat_tests PRIVATE PERSONAS_DIR="${CMAKE_SOURCE_DIR}/personas" WEB_DIR="${CMAKE_SOURCE_DIR}/web")  # 배포하는 인격 파일이 읽히는지 검사한다
add_test(NAME chat_tests COMMAND chat_tests)
