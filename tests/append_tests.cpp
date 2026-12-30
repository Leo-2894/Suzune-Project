// 있는 메모 끝에 더하기(Issue #175). 임시 폴더만 쓴다. 창·네트워크·모델 없음.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../src/dot.hpp"
#include "../src/files.hpp"
#include "../src/say.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
namespace fs = std::filesystem;
using pc::Failure; using pc::Status;
static std::string get(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void put(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

int main() {
    const fs::path base = fs::temp_directory_path() / L"suzune_append_test"; std::error_code ec; fs::remove_all(base, ec);
    const fs::path home = base / L"집"; fs::create_directories(home / L"막는 곳", ec); fs::create_directories(home / L"다른", ec);
    const std::wstring h = fs::canonical(home).wstring();
    auto fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, h}}, std::vector<std::wstring>{h + L"\\막는 곳"});
    pc::TaskBook b; b.use(fx);
    auto go = [&](const std::string& words, const std::string& input, bool dot = false, bool pre = false) { return b.propose("file.append", words, input, false, false, dot, pre); };
    auto both = [&](const char* file, const std::string& before, const std::string& text) { put(home / file, before); const pc::Task t = go(std::string(file) + " > " + text, std::string(file) + "에 " + text + " 추가해 줘"); return t.status == Status::Pending ? b.approve(t.id, 0) : t; };

    // 있는 파일을 바꾸는 일이라 분명히 부탁했어도, `.` 명령이어도, 계획을 승인했어도 늘 묻는다. 더할 글을 보인다
    put(home / L"장보기.txt", "우유\r\n");
    for (const pc::Task& t : {go("장보기 > 계란", "장보기에 계란 추가해 줘"), go("장보기 > 계란", ".장보기에 계란 추가", true), go("장보기 > 계란", ".장보기에 계란 추가", true, true)})
        CHECK(t.status == Status::Pending && has(t.why, "있는 파일의 내용을 바꾸는 일이라") && has(t.why, "더할 글: 계란") && !has(t.why, "우유") && has(t.target.label, "장보기.txt") && get(home / L"장보기.txt") == "우유\r\n");
    pc::Task t = b.approve(b.list().back().id, 0); CHECK(t.status == Status::Succeeded && get(home / L"장보기.txt") == "우유\r\n계란\r\n" && say::result(t) == "장보기 파일 끝에 글을 더했어.");
    CHECK(b.approve(t.id, 0).already && get(home / L"장보기.txt") == "우유\r\n계란\r\n");  // 두 번 눌러도 한 번만
    // 줄바꿈과 글자 방식은 파일에 있던 그대로다
    CHECK(both("a.txt", "하나", "둘").status == Status::Succeeded && get(home / "a.txt") == "하나\r\n둘" && both("b.md", "하나\n", "둘").status == Status::Succeeded && get(home / "b.md") == "하나\n둘\n" && both("c.txt", "", "둘").status == Status::Succeeded && get(home / "c.txt") == "둘");
    CHECK(both("d.txt", "\xEF\xBB\xBFx", "둘").status == Status::Succeeded && get(home / "d.txt") == "\xEF\xBB\xBFx\r\n둘");
    CHECK(both("e.txt", "\xC7\xD1\r\n", "한").status == Status::Succeeded && get(home / "e.txt") == "\xC7\xD1\r\n\xC7\xD1\r\n");  // 옛 한국어 방식(CP949)의 "한"
    const std::string wide("\xFF\xFEx\0", 4); CHECK(both("f.txt", wide, "한").status == Status::Succeeded && get(home / "f.txt") == wide + std::string("\r\0\n\0\x5C\xD5", 6));
    // 하지 않는 것: 적을 수 없는 글자, 글이 아닌 파일, 큰 파일, 다른 확장자, 폴더, 막는 곳, 없는 파일, 그사이 바뀐 파일
    t = both("g.txt", "\xC7\xD1", "\xF0\x9F\x98\x80"); CHECK(t.status == Status::Failed && has(t.why, "글자") && get(home / "g.txt") == "\xC7\xD1");
    t = both("h.txt", std::string("a\0b", 3), "둘"); CHECK(t.status == Status::Failed && get(home / "h.txt") == std::string("a\0b", 3));
    put(home / "big.txt", std::string(1100000, 'x')); put(home / "i.exe", "MZ"); put(home / L"막는 곳" / "j.txt", "j");
    for (const char* f : {"big.txt", "i.exe", "다른", "문서\\막는 곳\\j.txt", "없는파일"}) { t = go(std::string(f) + " > 글", std::string(f) + "에 글 추가해 줘"); CHECK(t.status == Status::Failed); }
    CHECK(go("a.txt > ", "a.txt에 추가해 줘").fail == Failure::NoTarget && go("그냥 글", "그냥 글 추가해 줘").fail == Failure::NoTarget && get(home / L"막는 곳" / "j.txt") == "j" && fs::file_size(home / "big.txt") == 1100000);
    put(home / "k.txt", "처음"); t = go("k.txt > 둘", "k.txt에 둘 추가해 줘"); put(home / "k.txt", "그사이 길게 바뀜"); t = b.approve(t.id, 0); CHECK(t.status == Status::Pending && get(home / "k.txt") == "그사이 길게 바뀜");  // 바뀐 것으로 다시 묻는다
    { const pc::Found f = fx->find(pc::Action::FileAppend, "k.txt > 둘"); put(home / "k.txt", "찾은 뒤에 바뀜"); const pc::Done d = fx->run(pc::Action::FileAppend, f.items.at(0)); CHECK(d.fail == Failure::NoTarget && get(home / "k.txt") == "찾은 뒤에 바뀜"); }  // 찾은 뒤 실행하기 전에 바뀐 것도
    { t = go("k.txt > 둘", "k.txt에 둘 추가해 줘"); const HANDLE k = CreateFileW((home / "k.txt").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); t = b.approve(t.id, 0); CHECK(t.status == Status::Failed && has(t.why, "쓰는 중")); CloseHandle(k); }
    put(home / L"다른" / "a.txt", "딴 것"); t = go("a.txt > 셋", "a.txt에 셋 추가해 줘"); CHECK(t.status == Status::Pending && t.choices.size() == 2);  // 같은 이름이 둘이면 고른다
    CHECK(has(pc::instruction(*fx), "file.append") && has(dot::instruction(), "file.append"));
    fs::remove_all(base, ec);
    std::printf(failures ? "append_tests: %d failures\n" : "append_tests ok\n", failures);
    return failures ? 1 : 0;
}
