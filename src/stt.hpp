#pragma once
// 누르고 말하기의 받아쓰기(Issue #126 범위 1). 소리는 이 PC 안에서만 다룬다: 녹음은 임시 WAV 한 개로 whisper.cpp 에 넘기고 받아쓴 직후 지운다.
// 말 구간 감지(SpeechGate): 처음 짧게 방 소음을 재고 그보다 큰 소리 가운데 목소리(유성음)가 든 것만 말로 본다. 조용해지면 끝, 말이 없으면 포기, 최대 길이 상한.
// 조용하다가 문·타자 소리가 나도 말로 확정하지 않고 계속 듣는다(R1-1: 그 소리에서 Whisper 가 지은 문장이 보내지고 이어 한 말이 버려졌다).
// 실제 문틀·걸쇠·키의 울림도 목소리처럼 주기가 있어, 높이가 고르게 이어지고 음절에서 가장 큰 유성 조각만 센다(R2).
// 말소리가 없으면 받아쓰기 모델을 부르지 않는다(조용한 녹음에서 Whisper 가 "감사합니다" 같은 문장을 지어내기 때문).
// 받아쓴 글에서 소리 설명((끝), [음악])을 떼고, 영상 자막에서 배운 상투 문장만 버린다. 짧은 대답("응", "네", "아니")은 버리지 않는다.
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace stt {

namespace fs = std::filesystem;
constexpr int kRate = 16000;  // 16kHz 모노 16비트

struct GateConfig {
    int frameMs = 30;
    int calibMs = 300;        // 시작 직후 방 소음을 재는 시간
    int minSpeechMs = 120;    // 이만큼 이어진 큰 소리부터 말로 본다("응" 한 음절도 들어온다)
    int endSilenceMs = 900;   // 말 뒤 이만큼 조용하면 끝
    int noSpeechMs = 6000;    // 이 안에 말이 없으면 포기
    int maxMs = 15000;        // 최대 녹음 길이
    int prerollMs = 400;      // 말 시작 앞을 이만큼 더 넘긴다(첫 자음이 잘리지 않게)
    double factor = 3.0;      // 방 소음의 몇 배를 말로 볼지
    double minLevel = 100;    // 아주 조용한 방에서도 이보다 작은 소리는 말이 아니다(RMS, 16비트, 약 -50dBFS). 250 이면 작게 녹음된 말(FLEURS 최대 249)을 버렸다
    double maxFloor = 800;    // 누르자마자 말해 소음 재기에 말이 섞여도 문턱이 말보다 높아지지 않게(약 -32dBFS)
    // 큰 소리를 말로 확정하는 조건: 목소리(성대가 떠는 80~400Hz 주기)가 있는 조각이, 높이가 고르게, 이만큼 이어져야 한다.
    // 문·타자·씹는 소리는 주기가 없고, 문틀·걸쇠·키의 울림은 높이가 튀거나(여러 울림) 딱 소리보다 작아지며 잦아들어 세지 않는다.
    // 확정되지 않은 소리는 버리고 이어서 듣는다. ESC-50 실제 녹음(조정 fold 1·2, 확인 fold 3~5)으로 골랐다(docs/operations/voice-input.md)
    double voiced = 0.5;      // 조각의 정규화 자기상관 최댓값이 이 이상이면 유성
    int voicedFrames = 3;     // 이어지는 유성 조각 수("응" 한 음절도 넘는다)
    double weakVoiced = 0.35; // 생활 소음 속 목소리는 세기가 0.3~0.45 로 흐려진다(부엌 소음 10dB 남성). 이때는
    int weakFrames = 5;       // 고른 높이로 이만큼(150ms) 이어져야 한다. 잦아드는 울림은 그 전에 rise 에서 끊긴다
    double pitchJump = 0.08;  // 이웃 조각 주기의 비가 이 안(log, 약 8%)이어야 이어진 것으로 센다. 말은 30ms 에 5% 안쪽으로 움직인다
    double rise = 0.6;        // 유성 조각은 앞 150ms 의 가장 큰 조각의 이 배 이상이어야 한다(모음은 그 음절에서 가장 크다. 울림은 딱 소리 뒤에 작아진다)
    int recalMs = 1500;       // 확정되지 않은 큰 소리가 이만큼 이어지면 그 소리를 새 방 소음으로 본다(누른 뒤 켜진 선풍기·청소기). 구간 시작은 그대로 둔다
};

// 조각이 목소리처럼 주기적인지(0~1)와 그 주기(표본 수): 고역 강조 뒤 80~400Hz 주기 범위의 정규화 자기상관에서 가장 높은 봉우리.
// 낮은 울림(문 닫는 쿵)은 고역 강조로 줄고, 봉우리가 아닌 경계값은 세지 않는다.
struct Pitch { double strength = 0; size_t lag = 0; };
inline Pitch pitch(const int16_t* x, size_t n) {
    constexpr size_t lo = 40, hi = 200;  // 16kHz 에서 400Hz, 80Hz
    if (n < hi * 2) return {};
    std::vector<double> y(n - 1);
    for (size_t i = 1; i < n; ++i) y[i - 1] = x[i] - 0.95 * x[i - 1];
    std::vector<double> r(hi + 2, 0.0);
    for (size_t l = lo - 1; l <= hi + 1; ++l) {
        double s = 0, a = 0, b = 0;
        for (size_t i = 0; i + l < y.size(); ++i) { s += y[i] * y[i + l]; a += y[i] * y[i]; b += y[i + l] * y[i + l]; }
        r[l] = a > 0 && b > 0 ? s / std::sqrt(a * b) : 0;
    }
    Pitch best;
    for (size_t l = lo; l <= hi; ++l) if (r[l] >= r[l - 1] && r[l] >= r[l + 1] && r[l] > best.strength) best = {r[l], l};
    return best;
}
enum class Gate { Listening, Done, NoSpeech };

class SpeechGate {
public:
    explicit SpeechGate(GateConfig c = {}) : c_(c), frame_(static_cast<size_t>(kRate) * c.frameMs / 1000) {}

    Gate feed(const int16_t* s, size_t n) {
        for (size_t i = 0; i < n && state_ == Gate::Listening; ++i) {
            all_.push_back(s[i]);
            if (all_.size() % frame_ == 0) frame();
        }
        return state_;
    }
    Gate finish() {  // 소리가 끝났다(파일 끝·장치 멈춤)
        if (state_ == Gate::Listening) { state_ = confirmed_ ? Gate::Done : Gate::NoSpeech; end_ = all_.size(); }
        return state_;
    }
    Gate state() const { return state_; }
    bool tooLong() const { return tooLong_; }
    long long recordedMs() const { return static_cast<long long>(all_.size()) * 1000 / kRate; }
    long long endMs() const { return static_cast<long long>(end_) * 1000 / kRate; }  // 말 구간이 끝난 곳(호출 대기의 반응 시간)
    double noiseLevel() const { return floor_; }
    std::vector<int16_t> speech() const {  // 말 구간(앞 여유 포함). 말이 없었으면 빈 값
        if (!confirmed_) return {};
        const size_t pre = static_cast<size_t>(kRate) * c_.prerollMs / 1000;
        const size_t from = start_ > pre ? start_ - pre : 0;
        return std::vector<int16_t>(all_.begin() + static_cast<std::ptrdiff_t>(from), all_.begin() + static_cast<std::ptrdiff_t>((std::max)(end_, from)));
    }

private:
    void frame() {
        double sum = 0;
        for (size_t i = all_.size() - frame_; i < all_.size(); ++i) sum += static_cast<double>(all_[i]) * all_[i];
        const double rms = std::sqrt(sum / static_cast<double>(frame_));
        const long long at = recordedMs();
        if (at <= c_.calibMs) { floor_ = (std::min)(floor_, rms); return; }  // 가장 조용한 조각: 말하며 시작해도 음절 사이가 방 소음에 가깝다
        const bool loud = rms > (std::max)((std::min)(floor_, c_.maxFloor) * c_.factor, c_.minLevel);
        double loudest = 0;
        for (double r : recent_) loudest = (std::max)(loudest, r);
        std::rotate(recent_.begin(), recent_.begin() + 1, recent_.end()); recent_.back() = rms;
        Pitch p;
        if (loud && !confirmed_ && rms >= c_.rise * loudest) {
            const size_t win = (std::min)(all_.size(), frame_ * 2);
            p = pitch(all_.data() + all_.size() - win, win);
        }
        if (p.strength >= c_.voiced) {  // 이어지는 유성 조각: 이웃 조각과 높이가 거의 같아야 이어 센다
            steady_ = prevLag_ && std::abs(std::log(static_cast<double>(p.lag) / static_cast<double>(prevLag_))) <= c_.pitchJump ? steady_ + 1 : 1;
            prevLag_ = p.lag;
        } else { steady_ = 0; prevLag_ = 0; }
        if (p.strength >= c_.weakVoiced) {  // 소음에 흐려진 목소리: 더 길게 고르게 이어져야 센다
            weak_ = weakLag_ && std::abs(std::log(static_cast<double>(p.lag) / static_cast<double>(weakLag_))) <= c_.pitchJump ? weak_ + 1 : 1;
            weakLag_ = p.lag;
        } else { weak_ = 0; weakLag_ = 0; }
        if (!loud && !confirmed_) floor_ = (std::min)(floor_, rms);  // 이어지던 소리가 그쳐 조용해지면 올라간 문턱을 다시 내린다(R2: 마우스 연타 뒤 한 말을 놓쳤다)
        if (!started_) {  // 큰 소리를 기다린다. 유성 조각은 큰 소리가 시작된 조각부터 센다(짧은 "응")
            if (loud) { if (run_ == 0) { first_ = all_.size() - frame_; candMin_ = 1e18; } run_ += c_.frameMs; candMin_ = (std::min)(candMin_, rms); } else run_ = 0;
            if (run_ >= c_.minSpeechMs) { started_ = true; start_ = first_; end_ = all_.size(); quiet_ = 0; candFrom_ = at - run_; }
        } else {
            candMin_ = (std::min)(candMin_, rms);
        }
        if ((started_ || run_ > 0) && (steady_ >= c_.voicedFrames || weak_ >= c_.weakFrames)) confirmed_ = true;
        if (started_) {  // 큰 소리 구간: 말로 확정되기 전에 끝나면 버리고 다시 기다린다
            quiet_ = loud ? 0 : quiet_ + c_.frameMs;
            if (loud) end_ = all_.size();
            if (quiet_ >= c_.endSilenceMs) {
                if (confirmed_) { state_ = Gate::Done; return; }
                started_ = false; run_ = 0;  // 문 닫는 소리 같은 것: 버린다
            } else if (!confirmed_ && at - candFrom_ >= c_.recalMs) { floor_ = candMin_; candFrom_ = at; candMin_ = 1e18; }  // 이어지는 고른 소음은 새 방 소음. 소음 속 말이면 시작을 잃지 않게 구간은 그대로
        }
        if (!started_ && !confirmed_ && at >= c_.noSpeechMs) { state_ = Gate::NoSpeech; return; }  // 이어지는 큰 소리는 끝나거나 방 소음이 될 때까지 지켜본다
        if (at >= c_.maxMs) { state_ = confirmed_ ? Gate::Done : Gate::NoSpeech; tooLong_ = confirmed_; if (confirmed_) end_ = all_.size(); }
    }

    GateConfig c_;
    size_t frame_;
    std::vector<int16_t> all_;
    double floor_ = 1e18, candMin_ = 1e18;
    bool started_ = false, confirmed_ = false, tooLong_ = false;
    long long run_ = 0, quiet_ = 0, candFrom_ = 0;
    int steady_ = 0, weak_ = 0;
    size_t prevLag_ = 0, weakLag_ = 0;
    std::array<double, 5> recent_{};  // 앞 150ms 조각들의 RMS
    size_t first_ = 0, start_ = 0, end_ = 0;
    Gate state_ = Gate::Listening;
};

// ---- 받아쓴 글 다듬기 ----
// 소리 설명 괄호((끝), [음악], *웃음*), 음표, 줄 앞 대시를 떼고 공백을 하나로 모은다.
inline std::string clean(const std::string& t) {
    std::string o; int depth = 0; bool star = false;
    for (size_t i = 0; i < t.size(); ++i) {
        const char c = t[i];
        if (c == '(' || c == '[' || c == '{') { ++depth; continue; }
        if ((c == ')' || c == ']' || c == '}') && depth > 0) { --depth; continue; }
        if (c == '*') { star = !star; continue; }
        if (depth > 0 || star) continue;
        if (t.compare(i, 3, "\xE2\x99\xAA") == 0 || t.compare(i, 3, "\xE2\x99\xAB") == 0) { i += 2; continue; }  // ♪ ♫
        if (t.compare(i, 3, "\xEF\xBC\x88") == 0) { ++depth; i += 2; continue; }  // （
        if (t.compare(i, 3, "\xEF\xBC\x89") == 0) { if (depth > 0) --depth; i += 2; continue; }  // ）
        o += (c == '\r' || c == '\n' || c == '\t') ? ' ' : c;
    }
    std::string s; bool space = true;
    for (char c : o) {
        if (c == ' ') { if (!space) s += ' '; space = true; continue; }
        if (c == '-' && space) continue;  // 줄·문장 앞 대시("-감사합니다.")
        s += c; space = false;
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

inline std::string squashed(const std::string& s) {  // 비교용: 공백·문장부호를 빼고 ASCII 는 소문자
    std::string o;
    for (char c : s) {
        if (c == ' ' || c == '.' || c == ',' || c == '!' || c == '?' || c == '~' || c == '"' || c == '\'' || c == '-') continue;
        o += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return o;
}

// 조용한 녹음·잡음에서 Whisper 가 지어내는 문장(영상 자막에서 배운 상투구). 사용자가 앱에 부탁할 때 쓸 말이 아닌 것만 둔다.
// shortcut: 목록 방식이라 새로 보이는 지어낸 문장은 놓친다. 받아쓰기 시험(tools/voice)에서 나오면 늘린다.
inline bool invented(const std::string& cleaned) {
    const std::string q = squashed(cleaned);
    if (q.empty()) return true;
    for (const char* k : {"시청해주셔서", "시청해주신", "구독과좋아요", "구독좋아요", "좋아요와구독", "좋아요구독", "구독부탁", "구독버튼", "다음영상에서", "다음시간에만나", "자막제공", "자막by", "한글자막", "mbc뉴스", "kbs뉴스", "sbs뉴스", "ytn뉴스", "jtbc뉴스", "뉴스였습니다", "기자입니다"})
        if (q.find(k) != std::string::npos) return true;
    // 같은 문장이 두 번 이상 되풀이되면(4글자 이상) 지어낸 것이다. "네, 네."처럼 짧은 되풀이는 대답일 수 있어 둔다
    std::vector<std::string> parts; std::string cur;
    for (char c : cleaned) { if (c == '.' || c == '!' || c == '?') { if (!squashed(cur).empty()) parts.push_back(squashed(cur)); cur.clear(); } else cur += c; }
    if (!squashed(cur).empty()) parts.push_back(squashed(cur));
    if (parts.size() >= 2 && parts[0].size() >= 12 && std::all_of(parts.begin(), parts.end(), [&](const std::string& p) { return p == parts[0]; })) return true;
    return false;
}

// ---- 녹음 원천 ----
struct Source {  // 마이크 또는 시험용 녹음 파일
    virtual ~Source() = default;
    virtual std::string open() = 0;                         // 실패 이유(빈 문자열이면 열림)
    virtual size_t read(int16_t* buf, size_t max) = 0;      // 0 이면 끝
};

// 시험용(CI·이 PC 의 자동 시험): 16kHz 모노 16비트 WAV 를 마이크처럼 조각으로 넘긴다. 마이크를 열지 않는다.
class FileSource : public Source {
public:
    explicit FileSource(fs::path p, bool realTime = false) : path_(std::move(p)), realTime_(realTime) {}
    std::string open() override {
        std::ifstream f(path_, std::ios::binary);
        const std::string b((std::istreambuf_iterator<char>(f)), {});
        if (b.size() < 44 || b.compare(0, 4, "RIFF") != 0 || b.compare(8, 4, "WAVE") != 0) return "녹음 파일을 읽지 못했어.";
        size_t p = 12; uint16_t ch = 0, bits = 0; uint32_t rate = 0;
        while (p + 8 <= b.size()) {
            const uint32_t len = *reinterpret_cast<const uint32_t*>(b.data() + p + 4);
            if (b.compare(p, 4, "fmt ") == 0 && len >= 16) { ch = *reinterpret_cast<const uint16_t*>(b.data() + p + 10); rate = *reinterpret_cast<const uint32_t*>(b.data() + p + 12); bits = *reinterpret_cast<const uint16_t*>(b.data() + p + 22); }
            if (b.compare(p, 4, "data") == 0) {
                if (ch != 1 || rate != kRate || bits != 16) return "녹음 파일은 16kHz 모노 16비트여야 해.";
                const size_t n = (std::min<size_t>)(len, b.size() - p - 8) / 2;
                data_.assign(reinterpret_cast<const int16_t*>(b.data() + p + 8), reinterpret_cast<const int16_t*>(b.data() + p + 8) + n);
                return {};
            }
            p += 8 + len + (len & 1);
        }
        return "녹음 파일에 소리가 없어.";
    }
    size_t read(int16_t* buf, size_t max) override {
        const size_t n = (std::min)(max, data_.size() - at_);
        std::copy(data_.begin() + static_cast<std::ptrdiff_t>(at_), data_.begin() + static_cast<std::ptrdiff_t>(at_ + n), buf);
        at_ += n;
        if (realTime_ && n) std::this_thread::sleep_for(std::chrono::milliseconds(n * 1000 / kRate));
        return n;
    }
private:
    fs::path path_; bool realTime_; std::vector<int16_t> data_; size_t at_ = 0;
};

inline bool writeWav(const fs::path& p, const std::vector<int16_t>& s) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    const uint32_t data = static_cast<uint32_t>(s.size() * 2), riff = 36 + data, fmtLen = 16, rate = kRate, byteRate = kRate * 2;
    const uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    f.write("RIFF", 4); f.write(reinterpret_cast<const char*>(&riff), 4); f.write("WAVEfmt ", 8);
    f.write(reinterpret_cast<const char*>(&fmtLen), 4); f.write(reinterpret_cast<const char*>(&pcm), 2); f.write(reinterpret_cast<const char*>(&ch), 2);
    f.write(reinterpret_cast<const char*>(&rate), 4); f.write(reinterpret_cast<const char*>(&byteRate), 4); f.write(reinterpret_cast<const char*>(&align), 2); f.write(reinterpret_cast<const char*>(&bits), 2);
    f.write("data", 4); f.write(reinterpret_cast<const char*>(&data), 4); f.write(reinterpret_cast<const char*>(s.data()), data);
    return static_cast<bool>(f);
}

// ---- 듣기 한 번 ----
struct Heard { bool ok = false; std::string text, why; long long recordMs = -1, transcribeMs = -1; bool modelCalled = false; };
// 받아쓰기: WAV 경로와 힌트를 받아 글(UTF-8)을 돌려준다. 실패하면 err 를 채운다.
using Transcribe = std::function<std::string(const fs::path& wav, std::string& err)>;

inline Heard listen(Source& src, const Transcribe& transcribe, const fs::path& tempDir, const std::function<bool()>& cancelled = {}, GateConfig cfg = {}) {
    Heard h;
    if (std::string why = src.open(); !why.empty()) { h.why = why; return h; }
    SpeechGate gate(cfg);
    std::vector<int16_t> buf(kRate / 10);
    while (gate.state() == Gate::Listening) {
        if (cancelled && cancelled()) { h.why = "듣기를 멈췄어."; return h; }
        const size_t n = src.read(buf.data(), buf.size());
        if (n == 0) { gate.finish(); break; }
        gate.feed(buf.data(), n);
    }
    h.recordMs = gate.recordedMs();
    if (gate.state() == Gate::NoSpeech) { h.why = "못 들었어. 말소리가 없었어."; return h; }
    std::error_code ec; fs::create_directories(tempDir, ec);
    const fs::path wav = tempDir / ("suzune-voice-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()) + ".wav");
    if (!writeWav(wav, gate.speech())) { fs::remove(wav, ec); h.why = "임시 폴더에 녹음을 쓰지 못했어."; return h; }
    const auto t0 = std::chrono::steady_clock::now();
    std::string err; const std::string raw = transcribe(wav, err);
    h.modelCalled = true;
    h.transcribeMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    fs::remove(wav, ec);  // 받아쓴 직후 지운다(성공·실패 모두)
    if (!err.empty()) { h.why = err; return h; }
    h.text = clean(raw);
    if (invented(h.text)) { h.text.clear(); h.why = "못 들었어. 다시 말해 줘."; return h; }
    h.ok = true;
    return h;
}

// ---- whisper.cpp ----
inline std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

inline std::wstring quoteArg(const std::wstring& a) {  // 따옴표와 역슬래시는 받지 않는 값(경로·힌트)만 넣는다
    std::wstring o = L"\"";
    for (wchar_t c : a) if (c != L'"') o += c;
    while (o.size() > 1 && o.back() == L'\\') o.pop_back();
    return o + L"\"";
}

// whisper-cli 를 창 없이 돌려 받아쓴다. 언어는 한국어로 고정하고, 힌트(캐릭터 이름 같은 낱말)를 처음 글로 준다. 결과 txt 는 읽은 뒤 지운다.
// whisper-cli 는 모델 경로에 한글이 있으면 열지 못하고 죽는다(사용자 이름이 한글인 PC). 실행 폴더(cli 옆) 기준 상대 경로를 준다.
inline std::wstring modelArg(const fs::path& cli, const fs::path& model) {
    const fs::path rel = model.lexically_relative(cli.parent_path());
    return rel.empty() ? model.wstring() : rel.wstring();
}

// extra: 덧붙일 인자(호출 대기의 문법). 경로는 quoteArg 로 감싸 넘긴다
// cancel: 참이 되면 기다리지 않고 끝낸다(호출 대기를 끌 때)
inline std::string runWhisper(const fs::path& cli, const fs::path& model, const fs::path& wav, const std::string& hint, std::string& err, DWORD timeoutMs = 120000, unsigned maxThreads = 8, const std::wstring& extra = {}, const std::function<bool()>& cancel = {}) {
    const fs::path out = fs::path(wav).replace_extension();
    const unsigned threads = (std::max)(1u, (std::min)(maxThreads, std::thread::hardware_concurrency()));
    std::wstring cmd = quoteArg(cli.wstring()) + L" -m " + quoteArg(modelArg(cli, model)) + L" -l ko -nt -np -otxt -t " + std::to_wstring(threads) + L" -of " + quoteArg(out.wstring()) + L" -f " + quoteArg(wav.wstring()) + extra;
    std::string h; for (char c : hint) if (c != '"' && c != '\\' && c != '\r' && c != '\n') h += c;
    if (!h.empty()) cmd += L" --prompt " + quoteArg(wide(h.substr(0, 200)));
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    const std::wstring dir = cli.parent_path().wstring();
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) { err = "받아쓰기 프로그램을 실행하지 못했어."; return {}; }
    DWORD w = WAIT_TIMEOUT;
    for (ULONGLONG until = GetTickCount64() + timeoutMs;;) {
        const ULONGLONG t = GetTickCount64();
        w = WaitForSingleObject(pi.hProcess, static_cast<DWORD>(t >= until ? 0 : cancel ? (std::min)(until - t, 100ULL) : until - t));
        if (w != WAIT_TIMEOUT || GetTickCount64() >= until || (cancel && cancel())) break;
    }
    DWORD code = 1;
    if (w != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1); else GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    fs::path txt = out; txt += ".txt";
    std::ifstream f(txt, std::ios::binary); std::string text((std::istreambuf_iterator<char>(f)), {}); f.close();
    std::error_code ec; fs::remove(txt, ec);
    if (w != WAIT_OBJECT_0) { err = "받아쓰기가 너무 오래 걸려 멈췄어."; return {}; }
    if (code != 0) { err = "받아쓰기에 실패했어(코드 " + std::to_string(code) + ")."; return {}; }
    return text;
}

}  // namespace stt
