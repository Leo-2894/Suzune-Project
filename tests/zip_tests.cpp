// 압축하기와 풀기(Issue #175). 임시 폴더의 지어낸 파일만 쓴다. 창·네트워크·모델 없음.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include "../src/files.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
namespace fs = std::filesystem;
using pc::Action; using pc::Failure; using pc::Found; using pc::Done;
static std::string get(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void put(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
static size_t count(const fs::path& d) { size_t n = 0; for (const auto& e : fs::recursive_directory_iterator(d)) { (void)e; ++n; } return n; }

struct Raw { std::string name, body; bool utf8 = true; uint32_t size = 0, attrs = 0, flags = 0; uint16_t method = 0; bool badCrc = false; };  // size 0 이면 실제 크기
static std::string raw(const std::vector<Raw>& v) {  // 나쁜 묶음까지 만드는 시험용 쓰기(그대로 담기)
    zip::Bytes b, dir; uint32_t n = 0;
    for (const Raw& r : v) {
        const uint32_t at = static_cast<uint32_t>(b.size()), size = r.size ? r.size : static_cast<uint32_t>(r.body.size()), crc = zip::crc32(0, reinterpret_cast<const unsigned char*>(r.body.data()), r.body.size()) ^ (r.badCrc ? 1u : 0u);
        const auto common = [&](zip::Bytes& o) { zip::le(o, 20, 2); zip::le(o, (r.utf8 ? 0x800u : 0u) | r.flags, 2); zip::le(o, r.method, 2); zip::le(o, 0, 2); zip::le(o, 0x21, 2); zip::le(o, crc, 4); zip::le(o, static_cast<uint32_t>(r.body.size()), 4); zip::le(o, size, 4); zip::le(o, static_cast<uint32_t>(r.name.size()), 2); zip::le(o, 0, 2); };
        zip::le(b, 0x04034b50, 4); common(b); b.insert(b.end(), r.name.begin(), r.name.end()); b.insert(b.end(), r.body.begin(), r.body.end());
        zip::le(dir, 0x02014b50, 4); zip::le(dir, 20, 2); common(dir); zip::le(dir, 0, 2); zip::le(dir, 0, 2); zip::le(dir, 0, 2); zip::le(dir, r.attrs, 4); zip::le(dir, at, 4); dir.insert(dir.end(), r.name.begin(), r.name.end()); ++n;
    }
    const uint32_t from = static_cast<uint32_t>(b.size()); b.insert(b.end(), dir.begin(), dir.end());
    zip::le(b, 0x06054b50, 4); zip::le(b, 0, 4); zip::le(b, n, 2); zip::le(b, n, 2); zip::le(b, static_cast<uint32_t>(dir.size()), 4); zip::le(b, from, 4); zip::le(b, 0, 2);
    return {b.begin(), b.end()};
}

int main() {
    const fs::path base = fs::temp_directory_path() / L"suzune_zip_test"; std::error_code ec;
    fs::remove_all(base, ec); const fs::path home = base / L"집", out = base / L"밖"; fs::create_directories(home, ec); fs::create_directories(out, ec);
    const std::wstring h = fs::canonical(home).wstring();
    auto fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, h}}, std::vector<std::wstring>{h + L"\\막는 곳"});
    auto go = [&](Action a, const std::string& w) { const Found f = fx->find(a, w); if (f.fail != Failure::None) return Done{f.fail, f.why}; CHECK(f.items.size() == 1); return fx->run(a, f.items[0]); };

    // ---- 줄이고 다시 풀기: 글, 되풀이, 줄지 않는 것, 빈 것, 토막 경계 ----
    {
        std::mt19937 rnd(7); std::string noise(3000000, 0), text, same(2500000, 'a'); for (char& c : noise) c = static_cast<char>(rnd()); while (text.size() < 2200000) text += "가나다 " + std::to_string(rnd() % 1000) + (rnd() % 9 ? " " : "\n");
        for (const std::string& s : {std::string(), std::string("x"), std::string("abcabcabc"), text, same, noise, noise.substr(0, 70000) + text.substr(0, 1100000)}) {
            std::string z, back; zip::Writer w([&](const unsigned char* p, size_t n) { z.append(reinterpret_cast<const char*>(p), n); return true; });
            bool ok = w.open("a", false, 0, 0x21); for (size_t at = 0; at < s.size(); at += 1 << 20) ok = ok && w.write(reinterpret_cast<const unsigned char*>(s.data()) + at, (std::min)(s.size() - at, static_cast<size_t>(1 << 20)));
            CHECK(ok && w.close() && w.end()); CHECK(z.size() < s.size() + s.size() / 1000 + 200);
            if (s == text) CHECK(z.size() < s.size() / 2);
            const zip::ReadAt read = [&](uint64_t at, unsigned char* p, size_t n) { if (at + n > z.size()) return false; std::memcpy(p, z.data() + at, n); return true; };
            std::vector<zip::Entry> v; CHECK(zip::list(z.size(), read, v, 10) && v.size() == 1 && v[0].size == s.size());
            CHECK(zip::extract(z.size(), read, v[0], [&](const unsigned char* p, size_t n) { back.append(reinterpret_cast<const char*>(p), n); return true; }) && back == s);
            if (s == text) for (int i = 0; i < 300; ++i) {  // 아무 바이트나 망가뜨려도 멈추거나 거짓이다(넘쳐 쓰지 않는다)
                std::string bad = z; bad[rnd() % bad.size()] ^= static_cast<char>(1 + rnd() % 255); const std::string keep = z; z = bad; size_t got = 0;
                if (zip::list(z.size(), read, v, 10)) for (const zip::Entry& e : v) if (i < 40) zip::extract(z.size(), read, e, [&](const unsigned char*, size_t n) { got += n; return got <= s.size(); });
                z = keep; zip::list(z.size(), read, v, 10);
            }
        }
    }
    // ---- 적힌 크기보다 커지면 그 자리에서 멈춘다. 아직 나오지 않은 글을 가리키면 거짓 ----
    {
        const std::string s(5000000, 'a'); std::string z; zip::Writer w([&](const unsigned char* p, size_t n) { z.append(reinterpret_cast<const char*>(p), n); return true; });
        CHECK(w.open("a", false, 0, 0x21) && w.write(reinterpret_cast<const unsigned char*>(s.data()), s.size()) && w.close() && w.end());
        const zip::ReadAt read = [&](uint64_t at, unsigned char* p, size_t n) { if (at + n > z.size()) return false; std::memcpy(p, z.data() + at, n); return true; };
        std::vector<zip::Entry> v; CHECK(zip::list(z.size(), read, v, 10)); v.at(0).size = 100000; size_t got = 0;
        CHECK(!zip::extract(z.size(), read, v[0], [&](const unsigned char*, size_t n) { got += n; return true; }) && got <= 100000);
        const unsigned char early[] = {0x03, 0x02, 0x00}; size_t at = 0; const zip::Sink any = [](const unsigned char*, size_t) { return true; };  // 첫 부호가 "한 글자 앞에서 셋"
        CHECK(!zip::Inflater([&] { return at < 3 ? static_cast<int>(early[at++]) : -1; }, any).run());
    }
    // ---- 폴더 압축: 숨김·링크·막는 곳은 넣지 않는다. 다시 풀면 같다. Windows 의 tar 와도 서로 읽힌다 ----
    {
        const fs::path d = home / L"여행 사진"; fs::create_directories(d / L"하위" / L"빈 폴더", ec);
        put(d / L"글.txt", "안녕"); put(d / L"하위" / L"b.md", std::string(200000, 'b')); put(d / L"0.txt", ""); put(d / L"숨김.txt", "비밀"); SetFileAttributesW((d / L"숨김.txt").c_str(), FILE_ATTRIBUTE_HIDDEN);
        put(out / L"바깥.txt", "OUT"); _wsystem((L"cmd /c mklink /J \"" + (d / L"이음").wstring() + L"\" \"" + out.wstring() + L"\" >nul 2>nul").c_str()); CHECK(fs::exists(d / L"이음" / L"바깥.txt"));
        const Done z = go(Action::FileZip, "여행 사진"); CHECK(z.fail == Failure::None && has(z.detail, "여행 사진.zip") && has(z.detail, "2개는 뺐어") && fs::exists(home / L"여행 사진.zip"));
        const Done u = go(Action::FileUnzip, "여행 사진.zip"); const fs::path to = home / L"여행 사진 (2)" / L"여행 사진";  // 같은 이름의 폴더가 있어 번호를 붙인다
        CHECK(u.fail == Failure::None && get(to / L"글.txt") == "안녕" && get(to / L"하위" / L"b.md") == std::string(200000, 'b') && fs::exists(to / L"0.txt") && fs::is_directory(to / L"하위" / L"빈 폴더"));
        CHECK(!fs::exists(to / L"숨김.txt") && !fs::exists(to / L"이음") && get(d / L"글.txt") == "안녕" && get(out / L"바깥.txt") == "OUT");
        CHECK(std::abs(std::chrono::duration_cast<std::chrono::seconds>(fs::last_write_time(to / L"글.txt") - fs::last_write_time(d / L"글.txt")).count()) <= 2);
        fs::create_directories(base / L"t"); const std::wstring tar = L"cd /d \"" + (base / L"t").wstring() + L"\" && %SystemRoot%\\System32\\tar.exe ";
        const bool ko = GetACP() == 949;  // tar.exe 는 명령의 글을 시스템 코드 페이지로 읽어서, 명령에 적는 한국어 이름은 한국어 Windows 에서만 넘길 수 있다
        if (ko) {
            CHECK(_wsystem((tar + L"-xf \"..\\집\\여행 사진.zip\"").c_str()) == 0 && get(base / L"t" / L"여행 사진" / L"글.txt") == "안녕" && get(base / L"t" / L"여행 사진" / L"하위" / L"b.md").size() == 200000);
            CHECK(_wsystem((tar + L"-a -cf \"..\\집\\tar.zip\" \"여행 사진\"").c_str()) == 0);
            const Done t = go(Action::FileUnzip, "tar"); CHECK(t.fail == Failure::None && get(home / L"tar" / L"여행 사진" / L"글.txt") == "안녕" && get(home / L"tar" / L"여행 사진" / L"하위" / L"b.md").size() == 200000);  // 확장자를 빼고 말해도 찾는다
        } else std::printf("건너뜀: 명령에 한국어 이름을 적는 tar.exe 견주기(시스템 코드 페이지 %u)\n", GetACP());
        // 명령에는 영어 이름만 적고 한국어 이름은 폴더 안에 둔다. 한국어 Windows 가 아니면 tar.exe 가 그 이름을 다루지 못할 수 있어, 그때만 그 한 줄을 건너뛴다
        const auto same = [&](const fs::path& at, const char* what) {
            CHECK(get(at / L"a.txt") == "hello" && get(at / L"sub" / L"b.md") == std::string(200000, 'b')); const bool inner = get(at / L"글.txt") == "안녕";
            if (!inner && !ko) std::printf("건너뜀: %s에서 폴더 안의 한국어 이름(시스템 코드 페이지 %u)\n", what, GetACP()); else CHECK(inner);
        };
        fs::create_directories(home / L"trip" / L"sub", ec); put(home / L"trip" / L"a.txt", "hello"); put(home / L"trip" / L"글.txt", "안녕"); put(home / L"trip" / L"sub" / L"b.md", std::string(200000, 'b'));
        CHECK(go(Action::FileZip, "trip").fail == Failure::None); fs::copy_file(home / L"trip.zip", base / L"t" / L"trip.zip", ec);
        const int opened = _wsystem((tar + L"-xf trip.zip").c_str()); CHECK(opened == 0 || !ko); same(base / L"t" / L"trip", "앱이 묶고 tar.exe 가 푼 것");
        fs::remove_all(base / L"t" / L"trip", ec); fs::copy(home / L"trip", base / L"t" / L"trip", fs::copy_options::recursive, ec);
        const auto back = [&] {
            const int made = _wsystem((tar + L"-a -cf win.zip --options zip:hdrcharset=UTF-8 trip").c_str()); CHECK(made == 0 || !ko);
            fs::copy_file(base / L"t" / L"win.zip", home / L"win.zip", fs::copy_options::overwrite_existing, ec); return go(Action::FileUnzip, "win.zip");
        };
        Done w = back(); if (w.fail != Failure::None && !ko) { fs::remove(base / L"t" / L"trip" / L"글.txt", ec); w = back(); }  // tar.exe 가 이름을 "?"로 적으면 앱은 그 묶음을 풀지 않는다
        CHECK(w.fail == Failure::None); same(home / L"win" / L"trip", "tar.exe 가 묶고 앱이 푼 것");
        for (const wchar_t* n : {L"trip", L"trip.zip", L"win", L"win.zip"}) fs::remove_all(home / n, ec);  // 뒤의 시험이 수를 센다
        RemoveDirectoryW((d / L"이음").c_str());
    }
    // ---- 파일 하나, 같은 이름, 둘 곳과 새 이름, 하지 않는 것 ----
    {
        put(home / L"a.txt", "A"); put(home / L"a.zip", "이미 있음"); fs::create_directories(home / L"보관", ec); fs::create_directories(home / L"막는 곳", ec); put(home / L"막는 곳" / L"c.txt", "C");
        CHECK(go(Action::FileZip, "a.txt").fail == Failure::None && get(home / L"a.zip") == "이미 있음" && fs::exists(home / L"a (2).zip"));
        CHECK(go(Action::FileZip, "문서\\a.txt > 보관").fail == Failure::None && fs::exists(home / L"보관" / L"a.zip"));
        CHECK(go(Action::FileZip, "a.txt > 백업").fail == Failure::None && fs::exists(home / L"백업.zip") && go(Action::FileZip, "a.txt > 백업.zip").fail == Failure::None && fs::exists(home / L"백업 (2).zip"));
        CHECK(go(Action::FileUnzip, "백업.zip > 보관").fail == Failure::None && get(home / L"보관" / L"백업" / L"a.txt") == "A");
        for (const char* w : {"없는 것", "문서", "문서\\막는 곳\\c.txt", "문서\\막는 곳", "문서\\..\\밖\\바깥.txt", "a.txt > ..", "a.txt > a/b"}) CHECK(go(Action::FileZip, w).fail != Failure::None);
        CHECK(go(Action::FileZip, "보관 > 문서\\보관").fail != Failure::None);  // 그 폴더 안에는 만들지 않는다
        CHECK(has(go(Action::FileUnzip, "문서\\a.txt").detail, "zip 파일만") && go(Action::FileUnzip, "백업.zip > 없는 폴더").fail == Failure::NoTarget && has(go(Action::FileUnzip, "문서\\a.zip").detail, "망가져서"));
        const Found f = fx->find(Action::FileZip, "문서\\a.txt"); put(files::wide(f.items.at(0).to), "그사이"); CHECK(fx->run(Action::FileZip, f.items[0]).fail != Failure::None && get(files::wide(f.items[0].to)) == "그사이");
        { HANDLE k = CreateFileW((home / L"a.txt").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); const size_t n = count(home); CHECK(has(go(Action::FileZip, "문서\\a.txt").detail, "쓰는 중") && count(home) == n); CloseHandle(k); }
    }
    // ---- 나쁜 묶음은 하나도 풀지 않고 아무것도 남기지 않는다 ----
    {
        const std::string cp949 = "\xC7\xD1\xB1\xDB.txt";  // "한글.txt"
        put(home / L"옛.zip", raw({{cp949, "옛", false}})); CHECK(go(Action::FileUnzip, "옛.zip").fail == Failure::None && get(home / L"옛" / L"한글.txt") == "옛");
        put(home / L"빗금.zip", raw({{"안\\b.txt", "B"}})); CHECK(go(Action::FileUnzip, "빗금.zip").fail == Failure::None && get(home / L"빗금" / L"안" / L"b.txt") == "B");
        const std::vector<std::pair<std::vector<Raw>, const char*>> bad = {
            {{{"ok.txt", "1"}, {"../밖/나감.txt", "x"}}, "폴더 밖"}, {{{"ok.txt", "1"}, {"..\\나감.txt", "x"}}, "폴더 밖"}, {{{"/abs.txt", "x"}}, "폴더 밖"}, {{{"C:/abs.txt", "x"}}, "폴더 밖"}, {{{"a.txt:숨은.exe", "x"}}, "폴더 밖"},
            {{{"안/../../나감.txt", "x"}}, "폴더 밖"}, {{{"//server/a.txt", "x"}}, "폴더 밖"}, {{{"con.txt", "x"}}, "폴더 밖"}, {{{"끝점.", "x"}}, "폴더 밖"}, {{{"\xFF\xFE.txt", "x"}}, "폴더 밖"},
            {{{"link", "C:/Windows", true, 0, 0xA1FF0000u}}, "폴더 밖"}, {{{"a.txt", "1"}, {"A.TXT", "2"}}, "두 번"}, {{{"a.txt", "1", true, 0, 0, 1}}, "암호"}, {{{"a.txt", "1", true, 0, 0, 0, 9}}, "모르는 방식"},
            {{{"a.txt", "1", true, 3u << 30}}, "너무 커서"}, {{{"a.txt", "1", true, 500u << 20}}, "너무 커서"}, {{{"ok.txt", "1"}, {"a.txt", "12", true, 1}}, "망가졌"}, {{{"a.txt", "12", true, 5}}, "망가졌"}, {{{"ok/ok.txt", "1"}, {"a.txt", "1", true, 0, 0, 0, 0, true}}, "망가졌"}, {{{"a", "1"}, {"a/b.txt", "2"}}, "폴더를 만들지"}, {{}, "비어"}};
        for (const auto& [v, why] : bad) {
            put(home / L"bad.zip", raw(v)); const size_t n = count(base); const Done d = go(Action::FileUnzip, "bad.zip");
            if (d.fail == Failure::None || !has(d.detail, why) || count(base) != n) { std::printf("  %s: %s\n", why, d.detail.c_str()); CHECK(false); }
        }
        fx->zipFiles = 2; put(home / L"bad.zip", raw({{"1", "1"}, {"2", "2"}, {"3", "3"}})); CHECK(has(go(Action::FileUnzip, "bad.zip").detail, "너무 커서") && has(go(Action::FileZip, "문서\\여행 사진").detail, "너무 커서")); fx->zipFiles = 10000;
        fx->zipBytes = 1000; CHECK(has(go(Action::FileZip, "문서\\여행 사진").detail, "너무 커서")); fx->zipBytes = 2ull << 30;
        fx->zipMs = 0; Sleep(20); const size_t n = count(base); put(home / L"큰.txt", std::string(3 << 20, 'x')); CHECK(has(go(Action::FileZip, "큰.txt").detail, "오래 걸려서") && count(base) == n + 1); fx->zipMs = 110000;
        put(home / L"받음.zip", raw({{"r.txt", "R"}})); put((home / L"받음.zip").wstring() + L":Zone.Identifier", "[ZoneTransfer]\r\nZoneId=3\r\n");
        CHECK(go(Action::FileUnzip, "받음.zip").fail == Failure::None && has(get((home / L"받음" / L"r.txt").wstring() + L":Zone.Identifier"), "ZoneId=3"));  // 인터넷에서 받은 파일이라는 표시
    }
    // ---- 승인과 말 ----
    {
        using namespace pc; put(home / L"혼자.txt", "1"); TaskBook b; b.use(fx);
        auto st = [&](const char* a, const char* w, const char* in, bool voice = false, bool dot = false) { return b.propose(a, w, in, false, voice, dot).status; };
        CHECK(st("file.zip", "혼자.txt", "혼자.txt 압축해 줘") == Status::Succeeded && st("file.zip", "혼자.txt", "혼자.txt 압축", false, true) == Status::Succeeded && st("file.unzip", "옛.zip", "옛.zip 압축 풀어 줘") == Status::Succeeded);
        CHECK(st("file.zip", "혼자.txt", "혼자.txt 압축해 줘", true) == Status::Pending && st("file.zip", "혼자.txt", "압축은 어떻게 하는 거야?") == Status::Pending && st("file.zip", "혼자.txt", "혼자.txt 압축하지 마") == Status::Pending && st("file.unzip", "옛.zip", "혼자.txt 압축 풀어 줘") == Status::Pending);
        CHECK(has(instruction(*fx), "file.zip") && !has(instruction(Executor{}), "file.zip"));
    }
    fs::remove_all(base, ec);
    std::printf(failures ? "zip_tests: %d failures\n" : "zip_tests ok\n", failures);
    return failures ? 1 : 0;
}
