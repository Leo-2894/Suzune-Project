#pragma once
// 앱 안에서 누르지 않는 것과 다루지 않는 앱(Issue #175 §6). 판정만 한다. 걸음은 inapp.hpp, 실제 창은 inappwin.hpp
// #160 시제품(PR #174)의 판정에서 목록 항목과 설정·터미널을 더한 것이다. 이름은 창이 준 자료라 여기서 정한 대로만 견준다
#include <windows.h>
#include <algorithm>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "tasks.hpp"

namespace inapp {

// ---- 이름 ----
inline std::wstring wide(const std::string& s) { std::wstring w(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0'); if (!w.empty()) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size())); return w; }
inline std::string utf8(const std::wstring& w) { std::string s(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr)), '\0'); if (!s.empty()) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr); return s; }
// 전각·반각·합쳐 쓴 글자를 하나로 맞추고(NFKC) 보이지 않는 글자를 뺀다. 대소문자는 그대로다
inline std::wstring plain(const std::string& name) {
    const std::wstring w = wide(name.substr(0, 2000)); std::wstring n;
    if (!w.empty()) { const int len = NormalizeString(NormalizationKC, w.data(), static_cast<int>(w.size()), nullptr, 0); if (len > 0) { n.resize(static_cast<size_t>(len)); const int got = NormalizeString(NormalizationKC, w.data(), static_cast<int>(w.size()), n.data(), len); n.resize(got > 0 ? static_cast<size_t>(got) : 0); } if (n.empty()) n = w; }
    std::wstring o;
    for (const wchar_t c : n) { if (c == 0xAD || c == 0x34F || c == 0x61C || c == 0x115F || c == 0x1160 || c == 0x3164 || (c >= 0x180B && c <= 0x180E) || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF) continue; o += c < 0x20 || c == 0xA0 ? L' ' : c; }
    return o;
}
inline std::string lower(std::wstring w) { if (!w.empty()) CharLowerBuffW(w.data(), static_cast<DWORD>(w.size())); return utf8(w); }
inline std::string fold(const std::string& name) { return lower(plain(name)); }
// 견줄 꼴: 접근 키("파일(F)", "&File"), 단축키("저장 Ctrl+S"), 끝의 "..."와 빈칸을 뺀다
inline std::string bare(const std::string& name, bool strip = true) {
    std::string s = fold(name); s.erase(std::remove(s.begin(), s.end(), '&'), s.end());
    static const std::regex keys(" *(?:(?:ctrl|alt|shift|win) ?\\+ ?)+[^ ]+ *$"), access(" *\\( ?[a-z] ?\\)");
    if (strip && s.size() <= 300) s = std::regex_replace(std::regex_replace(s, keys, ""), access, "");
    while (!s.empty() && (s.back() == ' ' || s.back() == '.' || s.back() == ':')) s.pop_back();
    return pc::squash(s);
}
inline bool sameName(const std::string& a, const std::string& b) {  // 접근 키는 한쪽에만 있을 때 뺀다. "화면 (A)"와 "화면 (B)"는 다른 이름이다
    const std::string x = bare(a, false), y = bare(b, false), p = bare(a), q = bare(b); return !p.empty() && !q.empty() && (x == y || (p == q && (x == p || y == q)));
}

// ---- 누르지 않는 것 ----
inline std::vector<std::string> words(const std::wstring& w) {  // 영문 낱말. "SendButton", "send_all"도 나눈다
    std::vector<std::string> out; std::string cur; const auto up = [](wchar_t c) { return c >= L'A' && c <= L'Z'; }; const auto low = [](wchar_t c) { return c >= L'a' && c <= L'z'; };
    for (size_t i = 0; i < w.size(); ++i) {
        const wchar_t c = w[i];
        if (!up(c) && !low(c)) { if (c == L'\'' || c == 0x2019) continue; if (!cur.empty()) out.push_back(cur); cur.clear(); continue; }
        if (up(c) && !cur.empty() && (low(w[i - 1]) || (up(w[i - 1]) && i + 1 < w.size() && low(w[i + 1])))) { out.push_back(cur); cur.clear(); }
        cur += static_cast<char>(up(c) ? c - L'A' + L'a' : c);
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
inline bool oneOf(const std::string& s, std::initializer_list<const char*> ks) { return std::any_of(ks.begin(), ks.end(), [&](const char* k) { return s == k; }); }
inline bool hasOne(const std::string& s, std::initializer_list<const char*> ks) { return std::any_of(ks.begin(), ks.end(), [&](const char* k) { return s.find(k) != std::string::npos; }); }
// 보내기·지우기·설치·결제·로그인·동의·종료처럼 대신 누르지 않는 말이 들었는가. 목록은 #160 §2 와 #175 §6 의 말과 같은 뜻의 말이다. 모자라면 누르고, 지나치면 못 누를 뿐이라 넓게 잡는다
inline bool acts(const std::string& name) {
    const std::wstring p = plain(name); std::string s; std::set<size_t> heads = {0};  // heads: s 에서 낱말이 시작하는 자리
    for (const char c : lower(p)) if (c == ' ' || c == '\t' || c == '-' || c == '_' || c == '.' || c == '/' || c == '*') heads.insert(s.size()); else if (c != '&' && c != '\'') s += c;
    for (const std::string safe : {"내보내기", "내보내", "동의어", "등록정보", "업데이트확인", "업데이트기록", "업데이트내역", "볼륨올리기", "음량올리기", "소리올리기", "밝기올리기", "checkforupdates", "updatehistory", "最新の情報に更新"}) for (size_t at = 0; (at = s.find(safe, at)) != std::string::npos; at += safe.size()) if (heads.count(at)) s.replace(at, safe.size(), safe.size(), '|');  // "안내 보내기"의 "내보내기"는 그 말이 아니다
    if (hasOne(s, {"보내", "전송", "발송", "올리기", "업로드", "게시", "공유", "등록", "제출", "답장", "답글", "회신", "전달", "통화", "전화", "삭제", "지우기", "지움", "비우기", "초기화", "재설정", "기본값", "제거", "설치", "업데이트", "업그레이드", "결제", "구매", "구입", "주문", "구독",
                   "송금", "이체", "입금", "출금", "후원", "기부", "로그인", "로그온", "로그아웃", "로그오프", "가입", "탈퇴", "해지", "나가기", "동의", "수락", "승인", "승낙", "허용", "허가", "권한", "신뢰", "액세스", "차단", "신고", "종료", "끝내기", "다시시작", "재시작", "재부팅", "전원", "시스템끄기", "폐기", "버리기", "저장안함", "포맷", "휴지통", "인스톨", "장바구니", "충전", "입찰", "로계속", "내려받기", "다운로드하기", "다운로드받기", "계정만들", "컴퓨터끄기", "pc끄기"})) return true;
    if (hasOne(s, {"送信", "送る", "送付", "投稿", "アップロード", "公開", "共有", "シェア", "返信", "転送", "通話", "電話", "発信", "提出", "削除", "消去", "消す", "クリア", "空にする", "初期化", "リセット", "既定値", "インストール", "アップデート", "アップグレード", "更新", "取り除", "除去", "取り外", "支払", "決済", "購入", "買う", "買い", "注文", "課金", "購読", "サブスク",
                   "登録", "送金", "振込", "振り込", "入金", "出金", "寄付", "ログイン", "ログオン", "サインイン", "ログアウト", "ログオフ", "サインアウト", "サインアップ", "退会", "脱退", "解約", "退出", "同意", "承諾", "許可", "承認", "権限", "信頼", "受け入れ", "ブロック", "遮断", "拒否", "通報", "終了", "再起動", "シャットダウン", "電源", "破棄", "ごみ箱", "ゴミ箱", "保存しない", "返答", "ツイート", "ポストする", "カートに", "セットアップ", "やめる", "アクセス", "で続ける", "で続行", "ダウンロードする", "入手"})) return true;
    if (oneOf(s, {"사기", "지금사기", "바로사기", "닫기", "창닫기", "모두닫기", "앱닫기", "프로그램닫기", "탭닫기", "close", "closeall", "closewindow", "closeapp", "closetab", "closeprogram", "閉じる", "すべて閉じる", "ウィンドウを閉じる", "send", "post", "call", "pay", "buy", "exit", "quit", "reply", "share", "reset", "clear", "empty", "block", "allow", "agree", "accept", "grant", "받기", "얻기", "get"})) return true;  // 띄어 쓴 "S e n d"
    if (hasOne(s, {"delete", "remove", "uninstall", "install", "purchase", "subscribe", "upload", "publish", "logout", "logoff", "signout", "checkout", "transfer", "shutdown", "dontsave", "donotsave"}) && s.find("installed") == std::string::npos) return true;
    const std::vector<std::string> w = words(p); std::string line = " "; for (const std::string& x : w) line += x + " ";
    for (const char* k : {"send", "sends", "sending", "resend", "submit", "post", "posting", "repost", "publish", "upload", "share", "sharing", "tweet", "reply", "replies", "forward", "transmit", "fax", "call", "calls", "calling", "dial", "redial", "delete", "deletes", "remove", "removes", "erase", "wipe", "clear", "empty", "trash", "discard", "purge", "destroy", "reset", "defaults", "factory",
                          "install", "installs", "reinstall", "uninstall", "update", "updates", "upgrade", "pay", "payment", "buy", "purchase", "checkout", "preorder", "subscribe", "unsubscribe", "subscription", "renew", "donate", "rent", "transfer", "remit", "withdraw", "deposit", "login", "logon", "signin", "signup", "logout", "logoff", "signout", "register", "deactivate", "leave",
                          "agree", "accept", "consent", "allow", "grant", "permit", "authorize", "authorise", "approve", "trust", "permission", "permissions", "administrator", "block", "unblock", "ban", "exit", "quit", "terminate", "shutdown", "restart", "reboot", "kill", "log in", "log on", "log out", "log off", "sign in", "sign on", "sign up", "sign out", "sign off", "shut down", "turn off", "power off",
                          "check out", "place order", "order now", "end task", "end call", "end meeting", "end session", "end process", "hang up", "dont save", "do not save", "close account", "restore default", "add to cart", "retweet", "bid", "top up", "add funds", "give access", "force stop", "order", "download", "continue with", "continue as", "to bin", "to recycle bin", "sell", "trade", "bet"})
        if (line.find(std::string(" ") + k + " ") != std::string::npos) { if (oneOf(k, {"update", "updates"}) && s.find('|') != std::string::npos) continue; return true; }
    return false;
}
// 확인 창의 "예/확인/OK": 무엇을 확인하는지 앱이 알 수 없다
inline bool agrees(const std::string& name) {
    std::string s = bare(name); while (!s.empty() && (s.back() == '!' || s.back() == '?' || s.back() == ',')) s.pop_back();
    if (oneOf(s, {"예", "네", "넵", "응", "확인", "확인함", "확인하기", "확인했음", "확인했습니다", "확인했어요", "모두확인", "모두예", "전체확인", "yestoall", "oktoall", "すべてはい", "확정", "진행", "계속", "계속하기", "계속진행", "ok", "okay", "yes", "yep", "confirm", "continue", "proceed", "はい", "うん", "了解", "確認", "確定", "続行", "続ける", "o.k"})) return true;
    static const std::regex head("^ *(?:예|네|확인|yes|ok|okay|はい)(?: *[,.!(/:]| *、| +-).*"); return std::regex_match(fold(name).substr(0, 300), head);
}
// 이름이 없거나 뜻을 알 수 없는 단추
inline bool meaningless(const std::string& name) {
    const std::wstring p = plain(name); size_t letters = 0, digits = 0, latin = 0, other = 0;
    if (p.size() > 200) return true;
    for (const wchar_t c : p) {
        if (c == 0xFFFD) return true;
        if (c >= L'0' && c <= L'9') { ++digits; continue; }
        const bool az = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'); WORD t = 0; GetStringTypeW(CT_CTYPE1, &c, 1, &t);
        if (c >= 0xE000 && c <= 0xF8FF) continue;  // 그림 글꼴의 자리
        if (az || (t & C1_ALPHA) || (c >= 0x3040 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7A3)) ++letters;
        latin += az; other += c >= 0x370 && c <= 0x52F;  // 그리스·키릴 문자를 섞어 영문처럼 보이게 한 이름
    }
    if ((!letters && !digits) || (latin && other)) return true;
    if (letters == 1 && latin == 1 && !digits) return true;
    static const std::regex made("^(?:(?:button|btn|ctl|control|item|menuitem|tab|checkbox|icon|image|img|id)[_ -]?|[a-z]*(?:button|btn|ctl|control|item|tab|checkbox|icon|image|img|id)[_ -]?[0-9][0-9a-f]*|(?:단추|버튼|이미지|아이콘|항목|탭|메뉴|ボタン|アイコン|画像)[ _-]?[0-9]*|noname|untitled|unknown|이름없음|제목없음|無題|[0-9a-f]{8}[0-9a-f-]*)$");
    return std::regex_match(bare(name), made) && !oneOf(bare(name), {"control"});
}
enum class Kind { Button, Menu, Tab, Check, Radio, List };  // List: 목록과 나무의 항목. 이름이 사용자의 것(파일, 사람)일 때가 많아 모델에는 보내지 않는다
inline const char* kindName(Kind k) { return k == Kind::Menu ? "메뉴" : k == Kind::Tab ? "탭" : k == Kind::Check ? "확인란" : k == Kind::List ? "목록 항목" : "단추"; }
struct Item {
    std::string name, help, id;                       // 이름, 도움말, 개발자가 붙인 ID(셋 다 창이 준 자료다)
    Kind kind = Kind::Button; bool enabled = true, visible = true, can = true;  // can: 접근성 기능으로 누를 수 있다
    bool folder = false;                              // 탐색기의 목록 항목이 폴더인 것을 확인했다
    std::string key;                                  // 같은 단추인지 견주는 값(UI Automation 의 RuntimeId)
};
// 막는 까닭. 비면 누를 수 있다
inline std::string blocked(const Item& i) {
    if (meaningless(i.name)) return "이름만으로는 무엇인지 알 수 없는 단추라서";
    if (agrees(i.name)) return "무엇을 확인하는지 내가 알 수 없는 단추라서";
    if (acts(i.name) || acts(i.help) || acts(i.id)) return "보내기·삭제·설치·결제처럼 되돌리기 어려운 단추라서";
    return "";
}
// 다루지 않는 앱. name 은 시작 메뉴 이름이나 파일에 적힌 이름, path 는 실행 파일 경로(또는 package:앱ID)
enum class AppKind { Fine, Browser, Game, Secret, Remote, System, Chat, Self };
inline AppKind appKind(const std::string& name, const std::string& path) {
    const std::string p = fold(path), n = pc::squash(fold(name)); std::string file = p.substr(p.find_last_of("\\/") == std::string::npos ? 0 : p.find_last_of("\\/") + 1); if (file.size() > 4 && file.compare(file.size() - 4, 4, ".exe") == 0) file.resize(file.size() - 4);
    const std::string all = n + "|" + pc::squash(p); const auto file1 = [&](std::initializer_list<const char*> ks) { return oneOf(file, ks); };
    if (file1({"suzune"}) || oneOf(n, {"suzune", "스즈네"})) return AppKind::Self;
    if (file1({"consent", "credentialuibroker", "logonui", "lockapp", "winlogon", "taskmgr", "regedit", "mmc", "systemsettings", "control", "msiexec", "cmd", "powershell", "pwsh", "powershell_ise", "windowsterminal", "wt", "conhost", "openconsole", "wsl", "bash", "putty"}) || hasOne(p, {"immersivecontrolpanel", "windowsterminal", "sechealthui"}) || oneOf(n, {"설정", "제어판", "settings", "controlpanel", "터미널", "명령프롬프트", "windowspowershell", "설정(settings)"})) return AppKind::System;  // 설정은 보안과 권한을 바꿀 수 있고, 터미널은 글이 곧 명령이다
    if (hasOne(all, {"은행", "뱅크", "뱅킹", "증권", "보안", "백신", "암호관리", "비밀번호", "인증서", "지갑", "bank", "wallet", "paypal", "password", "keepass", "bitwarden", "1password", "lastpass", "dashlane", "enpass", "nordpass", "authenticator", "sechealth", "securityhealth", "windowssecurity", "windowsdefender", "antivirus", "v3lite", "ahnlab", "alyac", "알약", "avast", "kaspersky", "norton", "mcafee", "malwarebytes", "veracrypt", "영웅문", "비트코인", "bitcoin", "crypto", "upbit", "업비트", "bithumb", "빗썸", "binance", "바이낸스", "coinbase", "코인원", "metatrader", "securities", "홈택스", "銀行", "パスワード", "セキュリティ"}) || p.find("\\avg\\") != std::string::npos || n == "토스" || pc::endsWith(n, "페이") || pc::endsWith(n, "카드")) return AppKind::Secret;
    if (hasOne(all, {"원격", "remotedesktop", "teamviewer", "anydesk", "rustdesk", "chromeremote", "parsec", "ultravnc", "tightvnc", "realvnc", "vncviewer", "quickassist", "リモート"}) || file1({"mstsc", "msrdc", "splashtop"})) return AppKind::Remote;
    if (hasOne(p, {"\\steamapps\\", "\\epic games\\", "\\riot games\\", "\\xboxgames\\", "\\battle.net\\", "\\gog galaxy\\", "\\nexon\\"}) || hasOne(n, {"게임", "ゲーム", "solitaire", "솔리테어", "minesweeper", "지뢰찾기", "casino", "카지노"}) || file1({"steam", "steamwebhelper", "epicgameslauncher", "riotclientservices", "battle.net"})) return AppKind::Game;
    if (file1({"chrome", "msedge", "firefox", "whale", "brave", "opera", "opera_gx", "vivaldi", "iexplore", "arc", "tor", "waterfox", "librewolf", "chromium", "duckduckgo", "zen"}) || hasOne(n, {"browser", "브라우저", "ブラウザ"})) return AppKind::Browser;
    for (const auto& row : pc::kBrowsers()) for (const std::string& b : row) if (n == b) return AppKind::Browser;
    if (file1({"kakaotalk", "discord", "discordptb", "discordcanary", "telegram", "line", "slack", "teams", "ms-teams", "whatsapp", "signal", "messenger", "nateon", "skype", "wechat", "zoom", "viber", "jandi", "kakaowork", "webex", "phoneexperiencehost", "lineworks"}) || hasOne(all, {"카카오톡", "kakaotalk", "디스코드", "텔레그램", "메신저", "messenger", "whatsapp", "microsoftteams", "msteams", "viber", "바이버", "카카오워크", "kakaowork", "jandi", "webex", "웹엑스", "phonelink", "yourphone", "휴대폰과연결", "사용자휴대폰", "네이버웍스", "naverworks", "lineworks"}) || oneOf(n, {"잔디", "line", "라인", "slack", "슬랙", "discord"})) return AppKind::Chat;
    return AppKind::Fine;
}
// 다루지 않는 까닭. 비면 다룬다. 브라우저는 탭 단축키만 되므로 여기서 막지 않는다(inapp.hpp 의 표)
inline std::string refuseApp(AppKind k) {
    switch (k) {
        case AppKind::Fine: case AppKind::Browser: return "";
        case AppKind::Game: return "게임 안에서는 누르거나 쓰지 않아.";
        case AppKind::Secret: return "보안이나 돈, 암호를 다루는 앱은 내가 만지지 않아.";
        case AppKind::Remote: return "다른 컴퓨터를 조종하는 앱은 내가 만지지 않아.";
        case AppKind::System: return "Windows의 설정이나 권한, 명령을 다루는 창은 내가 만지지 않아.";
        case AppKind::Chat: return "메신저 안에서는 누르거나 쓰지 않아.";
        default: return "내 창은 내가 누르지 않아.";
    }
}
// 모델에 보내기 전에 가린다: 전자우편 주소와 여섯 자리부터의 숫자(사이의 빈칸, 점, 줄표, 괄호는 넘어간다). kept 를 주면 번호를 붙이고 가린 것을 담아, 답에서 되살릴 수 있다(shown)
inline std::string hide(std::string s, std::vector<std::string>* kept) {
    const auto mark = [&](const char* kind, const std::string& what) { if (!kept) return std::string("(") + kind + ")"; auto at = std::find(kept->begin(), kept->end(), what); if (at == kept->end()) { kept->push_back(what); at = kept->end() - 1; } return std::string("(") + kind + static_cast<char>('A' + (at - kept->begin()) % 26) + ")"; };
    const auto part = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && std::string("._%+-").find(c) != std::string::npos) || static_cast<unsigned char>(c) >= 0x80; };
    for (size_t at = s.find('@'); at != std::string::npos; at = s.find('@', at + 1)) {
        size_t a = at, b = at + 1; while (a > 0 && part(s[a - 1])) --a; while (b < s.size() && part(s[b])) ++b;
        if (a < at && b > at + 1) { { const std::string m = mark("메일", s.substr(a, b - a)); s.replace(a, b - a, m); at = a; } }
    }
    for (size_t i = 0; i < s.size();) {
        size_t k = i, last = i, n = 0; for (; k < s.size() && ((s[k] >= '0' && s[k] <= '9') || (n && std::string(" .-()/").find(s[k]) != std::string::npos)); ++k) if (s[k] >= '0' && s[k] <= '9') { ++n; last = k; }
        if (n >= 6) { const std::string m = mark("숫자", s.substr(i, last - i + 1)); s.replace(i, last - i + 1, m); i += m.size(); } else i = (std::max)(k, i + 1);
    }
    return s;
}
inline std::string masked(const std::string& name) { return hide(utf8(plain(name)), nullptr); }
inline std::string shown(std::string s, const std::vector<std::string>& kept) {  // 가린 것을 되살린다. 되살린 글은 다시 보지 않는다
    std::string out; for (size_t i = 0; i < s.size();) { bool hit = false; for (size_t k = 0; k < kept.size() && k < 26 && !hit; ++k) for (const char* kind : {"메일", "숫자"}) { const std::string m = std::string("(") + kind + static_cast<char>('A' + k) + ")"; if (s.compare(i, m.size(), m) == 0) { out += kept[k]; i += m.size(); hit = true; break; } } if (!hit) out += s[i++]; } return out;
}

}  // namespace inapp
