// 간단한 셈(Issue #175 바퀴 2). 계산기라는 말이 없는데 모델이 계산기 앱 안에서 하겠다고 하면, 앱을 열지도 묻지도 않고 여기서 풀어 답한다.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>
#include "inapp.hpp"

namespace sums {

// 모델이 적은 셈("7350원 곱하기 4")을 식으로. 모르는 말이 하나라도 있으면 빈 글이다
// shortcut: 아는 말은 사칙, %, 천·만·억뿐이다. 제곱근이나 말로만 적은 수("삼만 원")는 풀지 못한다고 말한다. 자주 나오면 말을 더한다
inline std::string expression(const std::string& task) {
    struct Word { const char* text; const char* to; };
    static const Word words[] = {{"더하기", "+"}, {"빼기", "-"}, {"곱하기", "*"}, {"나누기", "/"}, {"계산하기", ""}, {"계산", ""}, {"×", "*"}, {"÷", "/"}, {"−", "-"}, {"의", "*"}, {"+", "+"}, {"-", "-"}, {"*", "*"}, {"/", "/"}, {"^", "^"}, {"(", "("}, {")", ")"}, {"=", ""}, {" ", ""}};
    static const Word tails[] = {{"원짜리", ""}, {"원", ""}, {"개", ""}, {"명", ""}, {"권", ""}, {"병", ""}, {"장", ""}};      // 수 바로 뒤의 세는 말
    static const Word joins[] = {{"에서", "|"}, {"에", "|"}, {"을", "|"}, {"를", "|"}, {"으로", ""}, {"로", ""}, {" ", ""}};  // "50000에서 29400 빼기"
    if (task.size() > 200) return {};
    const auto take = [&](size_t& i, const auto& table) -> const char* { for (const Word& w : table) if (const size_t n = std::strlen(w.text); task.compare(i, n, w.text) == 0) { i += n; return w.to; } return nullptr; };
    std::vector<std::string> out; bool number = false, joined = false;
    for (size_t i = 0; i < task.size();) {
        if (task[i] >= '0' && task[i] <= '9') {
            if (number && !joined) return {};  // "7 18"을 한 수로 붙이지 않는다
            const size_t a = i; while (i < task.size() && ((task[i] >= '0' && task[i] <= '9') || ((task[i] == '.' || task[i] == ',') && i + 1 < task.size() && task[i + 1] >= '0' && task[i + 1] <= '9'))) ++i;
            std::string n = task.substr(a, i - a); size_t at = i; while (at < task.size() && task[at] == ' ') ++at;
            for (const Word& w : {Word{"퍼센트", "/100"}, Word{"프로", "/100"}, Word{"%", "/100"}, Word{"천", "*1000"}, Word{"만", "*10000"}, Word{"억", "*100000000"}}) if (task.compare(at, std::strlen(w.text), w.text) == 0) { n = "(" + n + w.to + ")"; i = at + std::strlen(w.text); break; }
            at = i; if (at < task.size() && task[at] == ' ') ++at; if (take(at, tails)) i = at;
            out.push_back(n); number = true;
            for (const char* j; i < task.size() && (j = take(i, joins)) != nullptr;) if (*j) out.push_back(j);
            joined = out.back() == "|"; continue;
        }
        const char* to = take(i, words); if (!to) return {};
        if (*to) { out.push_back(to); number = *to == ')'; joined = false; }
    }
    if (out.size() == 5 && out[3] == "|") out.erase(out.begin() + 3);
    if (out.size() == 4 && out[1] == "|" && out[3].size() == 1 && std::strchr("+-*/", out[3][0])) out = {out[0], out[3], out[2]};  // 셈하는 말이 뒤에 온 꼴
    std::string s; bool op = false; for (const std::string& t : out) { if (t == "|") return {}; s += t; op = op || t.find_first_of("+-*/^") != std::string::npos; }
    return op ? inapp::sumOf(s) : std::string();
}
// 식의 값. 곱셈과 나눗셈이 먼저다. 식이 온전하지 않거나 0으로 나누면 빈 값
class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {}
    std::optional<double> run() { const double v = sum(); return bad_ || i_ != s_.size() || !std::isfinite(v) ? std::nullopt : std::optional<double>(v); }
private:
    bool eat(char c) { if (i_ >= s_.size() || s_[i_] != c) return false; ++i_; return true; }
    double sum() { double v = product(); for (;;) { if (eat('+')) v += product(); else if (eat('-')) v -= product(); else return v; } }
    double product() { double v = power(); for (;;) { if (eat('*')) v *= power(); else if (eat('/')) v /= power(); else return v; } }
    double power() { if (eat('-')) return -power(); const double v = atom(); return eat('^') ? std::pow(v, power()) : v; }
    double atom() {
        if (++deep_ > 100) { bad_ = true; return 0; }
        if (eat('(')) { const double v = sum(); if (!eat(')')) bad_ = true; return v; }
        const size_t a = i_; while (i_ < s_.size() && ((s_[i_] >= '0' && s_[i_] <= '9') || s_[i_] == '.')) ++i_;
        if (a == i_ || s_[a] == '.') bad_ = true; return std::strtod(s_.substr(a, i_ - a).c_str(), nullptr);
    }
    const std::string s_; size_t i_ = 0; int deep_ = 0; bool bad_ = false;
};
struct Answer { std::string said, shown; };  // said: 캐릭터의 말, shown: 안내 줄의 식
inline Answer solve(const std::string& task) {
    const std::string e = expression(task); const std::optional<double> v = e.empty() ? std::nullopt : Parser(e).run();
    if (!v || std::fabs(*v) >= 1e15) return {"그 셈은 바로 풀지 못했어. 계산기에서 해 달라고 하면 물어보고 할게.", {}};
    char b[64]; std::snprintf(b, sizeof b, "%.6f", *v); std::string n = b; while (n.back() == '0') n.pop_back(); if (n.back() == '.') n.pop_back(); if (n == "-0") n = "0";
    const std::string about = std::fabs(std::strtod(n.c_str(), nullptr) - *v) > 1e-9 * (std::max)(1.0, std::fabs(*v)) ? "약 " : "";
    const size_t first = n[0] == '-'; for (size_t at = (std::min)(n.find('.'), n.size()); at > first + 3;) n.insert(at -= 3, ",");
    return {"답은 " + about + n + (std::strchr("2459", n.back()) ? "야." : "이야."), "계산: " + e + " = " + about + n};
}
constexpr const char* kNote = "사용자가 물은 셈을 숫자와 + - * / ( ) 만 쓴 식 한 줄로 쓴다. 답을 계산하지 않고 다른 말을 붙이지 않는다. 셈을 묻는 말이 아니거나 필요한 수가 빠졌으면 none 만 쓴다.";
// 모델이 할 수 있는 일이 없다고 한 말이 셈인가. 계산기를 말했거나 수가 없으면 아니다
inline bool refused(const std::string& why, bool inApp, const std::string& input) {
    const std::string in = pc::squash(input), w = pc::squash(why);
    return input.find_first_of("0123456789") != std::string::npos && in.find("계산기") == std::string::npos && in.find("calc") == std::string::npos && (w.find("계산") != std::string::npos || w.find("calc") != std::string::npos || (inApp && in.find("얼마") != std::string::npos));
}
// 모델의 글에 그 답이 이미 있는가. 풀지 못한 셈이면 수가 하나라도 있으면 답한 것으로 본다
inline bool told(const std::string& text, const Answer& a) {
    if (a.shown.empty()) return text.find_first_of("0123456789") != std::string::npos;
    const auto bare = [](std::string s) { s.erase(std::remove(s.begin(), s.end(), ','), s.end()); return s; }; const std::string t = bare(text), n = bare(a.shown.substr(a.shown.rfind(' ') + 1));
    const auto digit = [&](size_t i) { return i < t.size() && t[i] >= '0' && t[i] <= '9'; };
    for (size_t p = t.find(n); p != std::string::npos; p = t.find(n, p + 1)) if (!(p && (digit(p - 1) || t[p - 1] == '.')) && !digit(p + n.size()) && !(p + n.size() < t.size() && t[p + n.size()] == '.' && digit(p + n.size() + 1))) return true;
    return false;
}
// 모델이 고른 일(words)이 계산기 앱의 셈인데 사용자는 앱을 말하지도 가리키지도 않았는가. 그러면 셈할 글을 돌려준다
inline std::string plain(const std::string& words, const std::string& input) {
    const size_t a = words.find('>'), b = words.rfind('>'); if (a == std::string::npos) return {};
    const std::string said = pc::squash(words.substr(0, a)), app = pc::squash(words.substr(0, b)), in = pc::squash(input);
    if (app.find("계산기") == std::string::npos && app.find("calc") == std::string::npos) return {};
    for (const std::string& k : {std::string("계산기"), std::string("calc"), std::string("거기"), std::string("여기"), std::string("그창"), std::string("이창"), std::string("그앱"), std::string("이앱"), said}) if (!k.empty() && in.find(k) != std::string::npos) return {};
    return pc::trimmed(words.substr(b + 1));
}

}  // namespace sums
