#pragma once
#include <cstdlib>
// 작업 환경 묶음(Issue #142 §4-2). 순수 코드: 묶음의 꼴, 모델 답 읽기, 길 나누기, 끝낼 때 되돌리기 판정, 저장한 위치 보정, 저장.
// Windows 쪽(창 놓기, 지금 화면 모으기)은 bundlewin.hpp 에 있다. 실제 동작은 2차의 실행기(TaskBook)로 한다.
#include <algorithm>
#include <filesystem>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "memory.hpp"
#include "waits.hpp"

namespace bundles {

struct Box { long left = 0, top = 0, right = 0, bottom = 0; };
inline long width(const Box& r) { return r.right - r.left; }
inline long height(const Box& r) { return r.bottom - r.top; }

// 끝낼 때 볼륨·밝기를 되돌릴 값. before: 묶음 실행 전 값, set: 묶음이 맞춘 뒤 읽은 값, now: 끝낼 때 읽은 값. 되돌리지 않으면 빈 값
inline std::optional<int> restoreTo(int before, int set, int now) {
    if (before < 0 || set < 0 || now < 0 || before == set) return std::nullopt;
    if (now - set > 1 || set - now > 1) return std::nullopt;  // 사용자가 그사이 바꿨다(1 차이는 장치의 반올림)
    return before;
}

// 저장한 위치가 지금 화면에서 반 넘게 보이지 않으면 주 모니터 작업 영역 안으로 옮긴다. works: 모든 모니터의 작업 영역
inline long overlap(const Box& a, const Box& b) {
    const long w = (a.right < b.right ? a.right : b.right) - (a.left > b.left ? a.left : b.left), h = (a.bottom < b.bottom ? a.bottom : b.bottom) - (a.top > b.top ? a.top : b.top);
    return w > 0 && h > 0 ? w * h : 0;
}
// 앱이 정한 최소 크기(minW·minH, 보이는 테두리) 때문에만 커졌는가(Issue #142 순서 2, 사용자 결정 7860312828).
// 왼쪽 위가 맞고, 축마다 크기가 맞거나 원한 크기가 최소보다 작아서 최소 크기로 놓였어야 한다. 그 밖의 어긋남은 실패다
inline bool atMinimum(const Box& want, const Box& got, long minW, long minH, long tol = 8) {
    auto axis = [tol](long w, long g, long m) { return labs(g - w) <= tol ? 0 : (w < m && labs(g - m) <= tol ? 1 : -1); };
    const int x = axis(width(want), width(got), minW), y = axis(height(want), height(got), minH);
    return labs(got.left - want.left) <= tol && labs(got.top - want.top) <= tol && x >= 0 && y >= 0 && x + y > 0;
}

inline Box fit(const Box& saved, const std::vector<Box>& works, const Box& primary) {
    const long area = width(saved) * height(saved);
    for (const Box& w : works) if (area > 0 && overlap(saved, w) * 2 >= area) return saved;
    const long w = width(saved) < width(primary) ? width(saved) : width(primary), h = height(saved) < height(primary) ? height(saved) : height(primary);
    long x = saved.left, y = saved.top;
    if (x < primary.left || x + w > primary.right) x = primary.left + (width(primary) - w) / 2;
    if (y < primary.top || y + h > primary.bottom) y = primary.top + (height(primary) - h) / 2;
    return {x, y, x + w, y + h};
}


constexpr size_t kMaxItems = 8;      // 묶음 하나에 담는 것(§4-2)
constexpr size_t kMaxBundles = 10;   // 저장하는 묶음
constexpr int kMaxTimerMin = 720;    // 타이머 상한: 기다리기의 12시간
constexpr size_t kMaxNameBytes = 40, kMaxTargetBytes = 200;
constexpr size_t kMaxFileBytes = 64 * 1024;

// 항목 하나. kind: launch(앱 실행·창 위치), open.folder, open.file, open.url, volume, brightness, timer(분).
// spot 은 앱 창의 자리: 빈 값(그대로), left, right, max, saved(box 는 그 창의 보이는 테두리, 지금 화면으로 만들 때만)
struct Item { std::string kind, target, spot; Box box; };
struct Bundle { std::string name; std::vector<Item> items; };

// 이름 비교: 빈칸·대소문자를 빼고 끝의 "모드"·"묶음"을 뗀다
inline std::string key(const std::string& name) {
    std::string k = pc::squash(name);
    for (const std::string tail : {"모드", "묶음"}) if (k.size() > tail.size() && k.compare(k.size() - tail.size(), tail.size(), tail) == 0) { k.resize(k.size() - tail.size()); break; }
    return k == "모드" || k == "묶음" ? std::string() : k;
}

// 모델 답(만들 때 1회). 첫 줄 name|이름, 그 뒤 항목 줄. 못 하는 부탁이면 none|이유
struct Plan { std::string name; std::vector<Item> items; bool error = false; std::string why, cannot; };
inline bool knownKind(const std::string& k) { for (const char* x : {"launch", "open.folder", "open.file", "open.url", "volume", "brightness", "timer"}) if (k == x) return true; return false; }
inline Plan parse(const std::string& answer) {
    Plan p;
    auto bad = [&p](const std::string& why) { p.error = true; p.why = why; p.items.clear(); return p; };
    std::istringstream in(answer);
    std::string line;
    while (std::getline(in, line)) {
        line = dot::trim(line);
        if (line.empty() || line.rfind("```", 0) == 0) continue;
        std::vector<std::string> f;
        for (size_t at = 0;;) { const size_t bar = line.find('|', at); f.push_back(dot::trim(line.substr(at, bar - at))); if (bar == std::string::npos) break; at = bar + 1; }
        if (f[0] == "none") { p.cannot = f.size() > 1 ? f[1] : std::string(); if (p.cannot.empty()) p.cannot = "그건 묶음으로 만들 수 없어."; return p; }
        if (f[0] == "name") { if (f.size() < 2 || f[1].empty()) return bad("name needs a value"); p.name = f[1]; continue; }
        if (!knownKind(f[0])) return bad("unknown item `" + f[0] + "`");
        Item it{f[0], f.size() > 1 ? f[1] : std::string(), f.size() > 2 ? f[2] : std::string(), {}};
        if (it.target.empty()) return bad(it.kind + " needs a value");
        if ((it.kind == "volume" || it.kind == "brightness") && !dot::percent(it.target)) return bad(it.kind + " needs 0-100");
        if (it.kind == "timer" && (!dot::digits(it.target) || std::stoi(it.target) < 1 || std::stoi(it.target) > kMaxTimerMin)) return bad("timer needs minutes 1-720");
        if (!it.spot.empty() && (it.kind != "launch" || (it.spot != "left" && it.spot != "right" && it.spot != "max"))) return bad("place is only left, right or max after launch");
        for (const Item& x : p.items) if (x.kind == it.kind && (x.kind == "volume" || x.kind == "brightness" || x.kind == "timer" || key(x.target) == key(it.target))) return bad("the same item twice");
        p.items.push_back(it);
    }
    if (p.name.empty()) return bad("the first line must be name|<name>");
    if (p.items.empty()) return bad("no items");
    if (p.items.size() > kMaxItems) return bad("at most 8 items");
    return p;
}

// 만들기 결정의 지시. 모델은 사용자가 말한 것만 옮긴다. 실제 앱·폴더·주소가 있는지는 앱이 본다
inline std::string instruction() {
    return "You turn one short Korean command that creates a named work-environment preset into lines. Answer ONLY the lines, nothing else.\n"
           "Line 1: name|<preset name exactly as the user wrote it, without the word 모드 or 묶음>\n"
           "Then 1 to 8 lines, one per thing the user listed, in the user's order:\n"
           "launch|<app name as the user wrote it>  : start that app (or use it if already open)\n"
           "launch|<app>|left  / |right  / |max  : also put its window on the left half, right half, or maximize it\n"
           "open.folder|<folder as written>  : open a folder\n"
           "open.file|<file as written>  : open a file\n"
           "open.url|<web address exactly as the user typed it>  : open a web address. Only an address the user typed, never one you know or guess\n"
           "volume|<0-100>  : set the PC volume\n"
           "brightness|<0-100>  : set the screen brightness\n"
           "timer|<minutes>  : end the preset after that many minutes (1-720). 1시간 = 60\n"
           "If the user asks for anything else (closing windows, moving or deleting files, typing, sending messages, a fixed time of day, repeating every day, ...), or names no item, answer exactly one line `none|<short reason in Korean>`.\n"
           "Examples:\n"
           "게임 모드 만들어 줘. 디스코드 켜고 볼륨 40 ->\nname|게임\nlaunch|디스코드\nvolume|40\n"
           "공부 묶음 만들어 줘: 메모장 왼쪽에, 크롬 오른쪽에, 밝기 30, 50분 타이머 ->\nname|공부\nlaunch|메모장|left\nlaunch|크롬|right\nbrightness|30\ntimer|50\n"
           "회의 모드 만들어서 example.com 열고 문서 폴더 열어 줘 ->\nname|회의\nopen.url|example.com\nopen.folder|문서\n"
           "퇴근 모드 만들어 줘. 창 다 닫고 PC 꺼 ->\nnone|창 닫기와 PC 끄기는 묶음에 넣을 수 없어.";
}

// `.` 명령을 묶음 쪽으로 가른다(코드로, 모델 호출 0). Named 는 이름일 수 있는 말이고, 저장한 묶음이 없으면 부르는 쪽이 전처럼 넘긴다
struct Route { enum Kind { None, Make, Capture, List, Delete, Named } kind = None; std::string name; bool end = false, mode = false; };
inline std::vector<std::string> words(const std::string& s) { std::vector<std::string> v; std::istringstream in(s); std::string w; while (in >> w) v.push_back(w); return v; }
inline std::string cutTail(std::string w, std::initializer_list<const char*> tails) {
    for (const std::string t : tails) if (w.size() > t.size() && w.compare(w.size() - t.size(), t.size(), t) == 0) return w.substr(0, w.size() - t.size());
    return w;
}
// "공부 모드로", "코딩모드", "공부 묶음을": 모드·묶음 앞의 말. 없으면 저장·만들기 앞의 "~로"
inline std::string nameIn(const std::string& body) {
    const auto v = words(body);
    for (size_t i = 0; i < v.size(); ++i)
        for (const std::string m : {"모드", "묶음"}) {
            const size_t at = v[i].find(m);
            if (at == std::string::npos) continue;
            if (at > 0) return v[i].substr(0, at);
            if (!i) return {};
            for (const char* k : {"회의", "강의", "논의", "협의", "토의", "심의", "문의", "합의"}) { const std::string n = k; if (v[i - 1].size() >= n.size() && v[i - 1].compare(v[i - 1].size() - n.size(), n.size(), n) == 0) return v[i - 1]; }  // "회의 모드"의 "의"는 조사가 아니다
            return cutTail(v[i - 1], {"의"});
        }
    for (size_t i = 1; i < v.size(); ++i)
        if (v[i].rfind("저장", 0) == 0 || v[i].rfind("만들", 0) == 0) { const std::string w = cutTail(v[i - 1], {"으로", "로"}); if (w != v[i - 1]) return w; }
    return {};
}
inline Route route(const std::string& body) {
    const std::string s = pc::squash(body);
    auto has = [&s](const char* k) { return s.find(k) != std::string::npos; };
    const bool named = has("모드") || has("묶음");
    Route r;
    for (const char* l : {"묶음", "묶음목록", "묶음보여줘", "묶음뭐있어", "모드목록", "저장한묶음", "저장한모드"}) if (s == l) { r.kind = Route::List; return r; }
    const bool save = has("저장") || has("만들");
    if (save && (has("지금이대로") || has("지금화면") || has("지금상태") || has("열린창") || has("켜진창") || has("이대로"))) { r.kind = Route::Capture; r.name = nameIn(body); return r; }
    // 만들기 말 안의 "지우·없애"(항목을 빼라는 말)는 지우기가 아니다. 저장한 묶음을 묻지 않고 지우므로 만들·저장 말이 없을 때만
    if (named && !save && (has("지워") || has("지우") || has("삭제") || has("없애"))) { r.kind = Route::Delete; r.name = nameIn(body); return r; }
    if (named && save) { r.kind = Route::Make; return r; }
    std::string rest = s;
    for (const char* t : {"끝내줘", "끝내", "끝났어", "끝", "종료", "그만", "시작해줘", "시작해", "시작", "켜줘", "실행해줘", "실행", "해줘"}) {
        const std::string tail = t;
        if (rest.size() > tail.size() && rest.compare(rest.size() - tail.size(), tail.size(), tail) == 0) { r.end = tail.find("끝") != std::string::npos || tail == "종료" || tail == "그만"; rest.resize(rest.size() - tail.size()); break; }
    }
    r.mode = rest.size() > 6 && (rest.compare(rest.size() - 6, 6, "모드") == 0 || rest.compare(rest.size() - 6, 6, "묶음") == 0);
    r.name = key(rest);
    if (!r.name.empty()) r.kind = Route::Named;
    return r;
}

// "2 3 빼고", "2번이랑 4번 빼고": 뺄 번호. "빼"가 없으면 빈 목록
inline std::vector<int> dropped(const std::string& body) {
    std::vector<int> out;
    const size_t cut = body.find("빼");
    if (cut == std::string::npos) return out;
    const std::string head = body.substr(0, cut);
    for (size_t i = 0; i < head.size();) {
        if (head[i] < '0' || head[i] > '9') { ++i; continue; }
        size_t j = i; while (j < head.size() && head[j] >= '0' && head[j] <= '9') ++j;
        if (j - i <= 2) out.push_back(std::stoi(head.substr(i, j - i)));
        i = j;
    }
    return out;
}
// 투명 모드의 이름("투명", "투명 모드", "/fm")인가(Issue #157)
inline bool fmName(const std::string& name) { const std::string k = key(name); return k == "투명" || k == "투명모드" || k == "/fm"; }
// 이미 있는 `.` 명령과 같은 이름은 받지 않는다: 짧은 명령(볼륨·음소거…), 기다리기·묶음·검색·알림의 말, 투명 모드, `/`로 시작하는 이름
inline bool reserved(const std::string& name) {
    const std::string k = key(name);
    if (k.empty() || k.size() > kMaxNameBytes || k[0] == '/' || fmName(k)) return true;
    for (const char* x : {"묶음", "목록", "볼륨", "소리", "음량", "밝기", "기다리는것", "기다리는거", "기다리기", "검색", "찾아봐", "알림", "알람", "지금", "이대로", "지금이대로"}) if (k == x) return true;
    int id = 0;
    return !dot::quick(k).steps.empty() || waits::listAsk(k, id) != waits::Ask::None || waits::asks(k);
}

// 저장 파일: "suzune-bundles 1\n" 뒤에 묶음마다 "b\t이름\n", 항목마다 "i\t종류\t대상\t자리\t왼\t위\t오른\t아래\n". DPAPI 로 잠근다(memfile, 기억·알림과 같다)
inline std::string flat(std::string s, size_t cap) {  // 칸 나눔 글자는 빈칸으로, UTF-8 글자 중간에서 자르지 않는다
    for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    if (s.size() <= cap) return s;
    size_t n = cap;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}
inline std::string writeBundles(const std::vector<Bundle>& v) {
    std::string out = "suzune-bundles 1\n";
    for (const Bundle& b : v) {
        out += "b\t" + flat(b.name, kMaxNameBytes) + "\n";
        for (const Item& i : b.items)
            out += "i\t" + flat(i.kind, 20) + "\t" + flat(i.target, kMaxTargetBytes) + "\t" + flat(i.spot, 10) + "\t" + std::to_string(i.box.left) + "\t" + std::to_string(i.box.top) + "\t" + std::to_string(i.box.right) + "\t" + std::to_string(i.box.bottom) + "\n";
    }
    return out;
}
inline bool readBundles(const std::string& text, std::vector<Bundle>& out) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "suzune-bundles 1") return false;
    out.clear();
    while (std::getline(in, line)) {
        std::vector<std::string> f;
        for (size_t at = 0;;) { const size_t t = line.find('\t', at); f.push_back(line.substr(at, t - at)); if (t == std::string::npos) break; at = t + 1; }
        if (f[0] == "b" && f.size() == 2 && !f[1].empty()) { out.push_back({f[1], {}}); continue; }
        if (f[0] != "i" || f.size() != 8 || out.empty() || !knownKind(f[1])) return false;
        Item it{f[1], f[2], f[3], {}};
        try { it.box = {std::stol(f[4]), std::stol(f[5]), std::stol(f[6]), std::stol(f[7])}; } catch (...) { return false; }
        out.back().items.push_back(it);
    }
    return out.size() <= kMaxBundles;
}

// 저장한 묶음. 캐릭터와 상관없이 사용자 폴더의 bundles.dat 하나다(파일이 없으면 메모리에만). 스스로 잠근다
class Store {
public:
    void useFile(const std::filesystem::path& f) { std::lock_guard<std::mutex> lk(mu_); file_ = f; items_.clear(); }
    std::string problem() { std::lock_guard<std::mutex> lk(mu_); return load(); }
    std::vector<Bundle> list() { std::lock_guard<std::mutex> lk(mu_); load(); return items_; }
    std::optional<Bundle> find(const std::string& name) {
        std::lock_guard<std::mutex> lk(mu_); load();
        for (const Bundle& b : items_) if (key(b.name) == key(name)) return b;
        return std::nullopt;
    }
    bool put(Bundle b, std::string& why) {  // 같은 이름이면 바꿔 쓴다
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return false;
        b.name = flat(b.name, kMaxNameBytes);
        for (Item& i : b.items) { i.target = flat(i.target, kMaxTargetBytes); i.spot = flat(i.spot, 10); }
        auto v = items_;
        auto at = std::find_if(v.begin(), v.end(), [&](const Bundle& x) { return key(x.name) == key(b.name); });
        if (at != v.end()) *at = b;
        else if (v.size() >= kMaxBundles) { why = "묶음은 10개까지야. `.묶음`으로 보고 하나 지운 뒤 다시 부탁해 줘."; return false; }
        else v.push_back(b);
        if (!save(v)) { why = kNotSaved; return false; }
        return true;
    }
    bool remove(const std::string& name, std::string& why) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return false;
        auto v = items_;
        const auto at = std::find_if(v.begin(), v.end(), [&](const Bundle& x) { return key(x.name) == key(name); });
        if (at == v.end()) { why = "그 이름의 묶음이 없어."; return false; }
        v.erase(at);
        if (!save(v)) { why = kNotSaved; return false; }
        return true;
    }
    static constexpr const char* kNotSaved = "묶음 파일에 쓰지 못했어. 폴더 권한과 디스크 공간을 확인해.";

private:
    std::string load() {
        if (file_.empty()) return {};
        std::string plain; std::vector<Bundle> v;
        const memfile::Read r = memfile::readFile(file_, kMaxFileBytes, plain);
        if (r == memfile::Read::None) { items_.clear(); return {}; }
        if (r == memfile::Read::Broken || !readBundles(plain, v)) { items_.clear(); return "묶음 파일(bundles.dat)을 읽지 못했어. 덮어쓰지 않았으니, 새로 쓰려면 그 파일을 옮기거나 지워 줘."; }
        items_ = std::move(v);
        return {};
    }
    bool save(const std::vector<Bundle>& v) {  // 쓴 뒤 다시 읽어 같을 때만 성공이다
        if (!file_.empty()) {
            const std::string plain = writeBundles(v); std::string back;
            if (!memfile::writeFile(file_, plain) || memfile::readFile(file_, kMaxFileBytes, back) != memfile::Read::Ok || back != plain) return false;
        }
        items_ = v;
        return true;
    }
    std::mutex mu_;
    std::filesystem::path file_;
    std::vector<Bundle> items_;
};
}  // namespace bundles
