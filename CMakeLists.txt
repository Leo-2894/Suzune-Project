cmake_minimum_required(VERSION 3.20)
project(Suzune CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/W4 /WX /utf-8 /EHsc)
endif()

add_executable(suzune src/main.cpp)
target_link_libraries(suzune PRIVATE ws2_32 bcrypt winhttp)
# 웹 UI 파일을 실행 파일 옆에 둔다. 서버는 실행 파일 기준 web/ 에서 읽는다.
add_custom_command(TARGET suzune POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/web $<TARGET_FILE_DIR:suzune>/web)

enable_testing()
add_executable(chat_tests tests/chat_tests.cpp)
add_test(NAME chat_tests COMMAND chat_tests)
