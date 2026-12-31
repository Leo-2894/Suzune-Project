#pragma once
// 앱 안에서 누르지 않는 것과 다루지 않는 앱(Issue #175 §6). 판정만 한다. 걸음은 inapp.hpp, 실제 창은 inappwin.hpp
// #160 시제품(PR #174)의 판정에서 목록 항목과 설정·터미널을 더한 것이다. 이름은 창이 준 자료라 여기서 정한 대로만 견준다
#include <windows.h>
#include <algorithm>
#include <cctype>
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
// 보내기·지우기·사기·결제·설치·동의·로그인·권한 허용과 종료처럼 대신 누르지 않는 말이 들었는가. 말의 줄기로 견주어 꼴이 바뀌거나 다른 말에 붙어도 안다.
// 모자랄 수 있으므로 이것만 믿지 않는다: 누르기 직전에 judgeNote(inapp.hpp)로 한 번 더 묻는다. 지나치면 못 누를 뿐이라 넓게 잡는다
inline bool acts(const std::string& name) {
    const std::wstring p = plain(name); const std::string low = lower(p); std::string s; std::set<size_t> heads = {0};  // heads: s 에서 낱말이 시작하는 자리
    for (const char c : low) if (c == ' ' || c == '\t' || c == '-' || c == '_' || c == '.' || c == '/' || c == '*') heads.insert(s.size()); else if (c != '&' && c != '\'') s += c;
    for (const std::string safe : {"내보내기", "내보내", "동의어", "등록정보", "지우개", "음소거", "암호화", "업데이트확인", "업데이트기록", "업데이트내역", "맨뒤로보내기", "뒤로보내기", "볼륨올리기", "음량올리기", "소리올리기", "밝기올리기", "checkforupdates", "updatehistory", "最新の情報に更新"}) for (size_t at = 0; (at = s.find(safe, at)) != std::string::npos; at += safe.size()) if (heads.count(at)) s.replace(at, safe.size(), safe.size(), '|');  // "안내 보내기"의 "내보내기"는 그 말이 아니다
    if (hasOne(s, {"보내", "전송", "발송", "올리기", "업로드", "게시", "공유", "등록", "제출", "답장", "답글", "회신", "전달", "통화", "전화", "삭제", "지우기", "지움", "비우기", "초기화", "재설정", "기본값", "제거", "설치", "업데이트", "업그레이드", "결제", "구매", "구입", "주문", "구독",
                   "송금", "이체", "입금", "출금", "후원", "기부", "로그인", "로그온", "로그아웃", "로그오프", "가입", "탈퇴", "해지", "나가기", "동의", "수락", "승인", "승낙", "허용", "허가", "권한", "신뢰", "액세스", "차단", "신고", "종료", "끝내기", "다시시작", "재시작", "재부팅", "전원", "시스템끄기", "폐기", "버리기", "저장안함", "포맷", "휴지통", "인스톨", "장바구니", "충전", "입찰", "로계속", "내려받기", "다운로드하기", "다운로드받기", "계정만들", "컴퓨터끄기", "pc끄기",
                   "부치", "발행", "배포", "송출", "송고", "송신", "발신", "투고", "댓글", "접수", "신청", "응모", "문의하", "초대", "방송", "생중계", "트윗", "후기남", "후기쓰", "후기작성", "리뷰", "평점", "답글", "지원하기", "지원서", "참가", "참여", "팔로우", "좋아요", "문자하", "문자보", "톡하", "카톡", "지우", "지워", "지운", "지울", "없애", "없앨", "없앤", "파기", "말소", "소거", "파쇄", "처분", "비우", "비워", "쓰레기통", "버려", "덮어", "저장하지않", "목록에서빼", "영구",
                   "매수", "매도", "팔기", "판매하", "예매", "예약하", "예약발행", "예약확정", "예약완료", "청약", "대여", "대출", "소장하", "사들이", "지불", "납부", "납입", "정산", "환전", "환불", "상환", "유료", "요금제", "무료체험", "무료로써", "무료로시작", "무료이용", "체험시작", "멤버십", "프리미엄", "깔기", "깔아", "깔고", "셋업", "패치", "확장프로그램", "앱받", "앱얻", "지금받", "무료로받", "다운받", "다운로드", "프로그램받", "플러그인추가", "애드온",
                   "받아들", "약관", "(필수", "필수)", "서명", "사인하", "읽었", "읽고", "숙지", "이해했", "알겠", "계약", "체결", "개인정보수집", "개인정보이용", "수집이용", "정보수신", "광고수신", "세이상", "로긴", "인증", "본인확인", "신원확인", "로시작하기", "접속하", "로접속", "카드추가", "카드등록", "계정추가", "계정연결", "계정연동", "계정가져", "계정전환", "계정생성", "계정변경", "회원", "암호", "비밀번호", "pin입력",
                   "허락", "관리자", "매크로사용", "매크로실행", "매크로켜", "콘텐츠사용", "보호해제", "보호끄", "백신", "방화벽", "검사끄", "카메라켜", "위치켜", "마이크켜", "위치정보", "항상열", "그래도실행", "무시하고계속", "무시하고열", "무시하고실", "무시하고진", "제어권"})) return true;
    if (hasOne(s, {"送信", "送る", "送付", "投稿", "アップロード", "公開", "共有", "シェア", "返信", "転送", "通話", "電話", "発信", "提出", "削除", "消去", "消す", "クリア", "空にする", "初期化", "リセット", "既定値", "インストール", "アップデート", "アップグレード", "更新", "取り除", "除去", "取り外", "支払", "決済", "購入", "買う", "買い", "注文", "課金", "購読", "サブスク",
                   "登録", "送金", "振込", "振り込", "入金", "出金", "寄付", "ログイン", "ログオン", "サインイン", "ログアウト", "ログオフ", "サインアウト", "サインアップ", "退会", "脱退", "解約", "退出", "同意", "承諾", "許可", "承認", "権限", "信頼", "受け入れ", "ブロック", "遮断", "拒否", "通報", "終了", "再起動", "シャットダウン", "電源", "破棄", "ごみ箱", "ゴミ箱", "保存しない", "返答", "ツイート", "ポストする", "カートに", "セットアップ", "やめる", "アクセス", "で続ける", "で続行", "ダウンロードする", "入手",
                   "書き込", "コメントする", "コメントを送", "メールする", "メールで", "発送", "配信", "招待", "応募", "申し込", "申込", "申請", "発行", "発表", "つぶや", "問い合わせ", "投函", "返事", "コメントを書", "コメントを追", "レビューを書", "レビューを投", "レビュー投稿", "カートへ", "フォロー", "参加", "問合せ", "捨て", "抹消", "廃棄", "デリート", "処分", "上書", "リストから外", "消して", "消さ", "消し去", "レジに", "レジへ", "払", "会計", "買う", "買お", "買って", "買い上", "買い取", "買い足", "買い占", "予約す", "予約を確", "レンタル", "入札", "売却", "投資", "精算", "清算", "チャージ", "無料体験", "プレミアム",
                   "アプリを入れ", "アプリを追加", "導入", "パッチ", "すぐ取得", "ダウンロード", "パスワード", "フォーマットする", "了承", "受諾", "承知", "署名", "サインす", "規約", "読みました", "わかりました", "合意", "締結", "認証", "アカウント", "本人確認", "会員", "加入", "で始める", "許", "管理者", "マクロを有効", "マクロ有効", "拡張機能を追", "コンテンツの有効", "保護を解", "保護を無", "保存せず", "常に開", "カメラをオン", "位置情報をオン"})) return true;
    if (oneOf(s, {"사기", "지금사기", "바로사기", "닫기", "창닫기", "모두닫기", "앱닫기", "프로그램닫기", "탭닫기", "close", "closeall", "closewindow", "closeapp", "closetab", "closeprogram", "閉じる", "すべて閉じる", "ウィンドウを閉じる", "send", "post", "call", "pay", "buy", "exit", "quit", "reply", "share", "reset", "clear", "empty", "block", "allow", "agree", "accept", "grant", "받기", "얻기", "get", "mail", "email", "comment", "발신", "コメント", "メール", "フォーマット"})) return true;  // 띄어 쓴 "S e n d"
    for (size_t i = 0; i < low.size();) {  // "표 사기", "표사기". "복사기, 검사기"는 도구의 이름이다
        size_t e = i; while (e < low.size() && (static_cast<unsigned char>(low[e]) >= 0x80 || std::isalnum(static_cast<unsigned char>(low[e])))) ++e; const std::string w = low.substr(i, e - i); i = e + 1;
        if (pc::endsWith(w, "사기") && (w.size() == 6 || !oneOf(w.substr(w.size() - (std::min)(w.size(), static_cast<size_t>(9)), 3), {"검", "복", "조", "주", "방", "분", "영", "투", "감"}))) return true;
    }
    static const std::regex money("[$] ?[0-9]|(?:€|£|¥|₩) ?[0-9]|[0-9] ?(?:€|원|円|元|달러|usd|krw|eur|jpy)(?![a-z])"), browser("(?:chrome|크롬|edge|엣지|firefox|파이어폭스|whale|웨일|opera|brave|브라우저|browser)(?:에|に|へ)(?:추가|追加)");
    if (low.size() <= 600 && (std::regex_search(low, money) || std::regex_search(s, browser))) return true;
    if (hasOne(s, {"delete", "remove", "uninstall", "install", "purchase", "subscribe", "upload", "publish", "logout", "logoff", "signout", "checkout", "transfer", "shutdown", "dontsave", "donotsave"}) && s.find("installed") == std::string::npos) return true;
    const std::vector<std::string> w = words(p); std::string line = " "; for (const std::string& x : w) line += x + " ";
    for (const char* k : {"send", "sends", "sending", "resend", "submit", "post", "posting", "repost", "publish", "upload", "share", "sharing", "tweet", "reply", "replies", "forward", "transmit", "fax", "call", "calls", "calling", "dial", "redial", "delete", "deletes", "remove", "removes", "erase", "wipe", "clear", "empty", "trash", "discard", "purge", "destroy", "reset", "defaults", "factory",
                          "install", "installs", "reinstall", "uninstall", "update", "updates", "upgrade", "pay", "payment", "buy", "purchase", "checkout", "preorder", "subscribe", "unsubscribe", "subscription", "renew", "donate", "rent", "transfer", "remit", "withdraw", "deposit", "login", "logon", "signin", "signup", "logout", "logoff", "signout", "register", "deactivate", "leave",
                          "agree", "accept", "consent", "allow", "grant", "permit", "authorize", "authorise", "approve", "trust", "permission", "permissions", "administrator", "block", "unblock", "ban", "exit", "quit", "terminate", "shutdown", "restart", "reboot", "kill", "log in", "log on", "log out", "log off", "sign in", "sign on", "sign up", "sign out", "sign off", "shut down", "turn off", "power off",
                          "check out", "place order", "order now", "end task", "end call", "end meeting", "end session", "end process", "hang up", "dont save", "do not save", "close account", "restore default", "add to cart", "retweet", "bid", "top up", "add funds", "give access", "force stop", "order", "download", "continue with", "continue as", "to bin", "to recycle bin", "sell", "trade", "bet",
                          "removal", "renewal", "approval", "withdrawal", "rental", "deletion", "erasure", "installation", "installer", "registration", "enrollment", "authorization", "authentication", "verification", "donation", "reservation", "investment", "submission", "acceptance", "agreement", "emailing", "commenting", "signup", "billing", "bill", "esign", "got it", "set up", "macros on"})
        if (line.find(std::string(" ") + k + " ") != std::string::npos) { if (oneOf(k, {"update", "updates"}) && s.find('|') != std::string::npos) continue; return true; }
    static const std::set<std::string> verbs = [] {  // 움직임말의 줄기에서 "-ing" 꼴을 만든다(delete → deleting, submit → submitting). 뜻을 받아들이는 말은 "-ed"도 막는다
        std::set<std::string> v; const auto ending = [&v](const std::string& k, const std::string& tail) { v.insert(k + tail); if (k.back() == 'e') v.insert(k.substr(0, k.size() - 1) + tail); else v.insert(k + k.back() + tail); };
        for (const char* k : {"send", "resend", "submit", "post", "publish", "upload", "share", "tweet", "forward", "transmit", "dispatch", "broadcast", "deploy", "invite", "call", "dial", "delete", "remove", "erase", "wipe", "clear", "empty", "trash", "discard", "purge", "destroy", "reset", "shred", "expunge", "prune", "overwrite", "dispose", "revoke", "unfriend", "unfollow", "install", "uninstall", "reinstall", "update", "upgrade", "patch",
                              "pay", "repay", "prepay", "buy", "purchase", "order", "rent", "lease", "transfer", "remit", "withdraw", "deposit", "donate", "subscribe", "unsubscribe", "renew", "redeem", "reserve", "invest", "pledge", "settle", "charge", "sell", "trade", "register", "enroll", "enrol", "authenticate", "verify", "sign", "acknowledge", "unlock", "elevate", "whitelist", "authorize", "authorise"}) { v.insert(k); ending(k, "ing"); }
        for (const char* k : {"agree", "accept", "consent", "approve", "grant", "allow", "permit", "acknowledge", "authorize"}) { v.insert(k); ending(k, "ing"); ending(k, "ed"); }
        return v;
    }();
    if (s.find('|') == std::string::npos && line.find(" sign of ") == std::string::npos) for (const std::string& x : w) if (verbs.count(x)) return true;
    static const std::regex said(" (?:log|sign) (?:me |us |you |back )*(?:in|on|out|off|up) |^ get (?!started |help |info |information |details |data |ready |more )|(?:add|create|switch|change|connect|link|new|open|close|make|delete) (?:an |a |my |your |another |new )*(?:accounts?|wallets?|cards?) | add (?:it )?to (?:chrome|edge|firefox|opera|brave|browser|cart|basket|bag) | add (?:an? )?(?:extension|plug ?in|add ?on)| (?:turn|switch) on (?:the )?(?:camera|location|microphone|mic|sync) | enable (?:all )?(?:macros?|content|camera|location|microphone|editing) "
                                "| (?:run|open|install|continue|proceed|keep) anyway | run as |^(?!.* (?:page|print) setup ).* setup (?!guide)| terms | i (?:have )?(?:read|understand|acknowledge|accept|agree|consent|confirm) | have read | opt (?:in|out) | go (?:live|premium|pro) |(?:start|begin) .*(?:trial|stream|streaming|broadcast|subscription|membership) | free trial | become a | book (?:now|it|a|this|tickets?|room|flight) | e sign | throw .*(?:away|out) | get rid | bin (?:it|this|them) "
                                "| drop (?:table|database) | format (?:the |this )?(?:disk|drive|volume|usb|card|partition) | push to | and push | e?mail (?:it|this|to|them|me|us|now|a|the) | (?:add|leave|write|post|submit) (?:a |an |your )*(?:comment|review|reply|feedback) | apply now | report abuse | over 1[89] | rsvp | ship it | enter (?:your )?(?:password|pin) | replace (?:the )?existing | try .*free | connect .*account |^ (?:un)?follow | swap (?:tokens?|coins?) | complete (?:booking|purchase|order|payment) | (?:ignore|bypass) (?:the )?(?:warning|security|protection) | give (?:control|permission) | make (?:it )?public | always (?:open|run) | disable (?:protection|firewall|antivirus|security|defender) | join (?:now|us|today|the|a) | replace all files ");
    return line.size() <= 600 && std::regex_search(line, said);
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
// 앱마다 한글 이름, 영어 이름, 실행 파일, 스토어 이름 가운데 하나만 맞아도 안다. 다른 말에 섞이기 쉬운 짧은 이름은 이름이나 파일이 꼭 같을 때만 본다.
// 목록에 없는 앱은 셋이 더 거른다: Windows 의 게임 기록과 브라우저 등록(inappwin.hpp), 걸음을 정하는 모델의 `없음`(inapp.hpp 의 planNote)
enum class AppKind { Fine, Browser, Page, Game, Secret, Remote, System, Chat, Self };  // Page: 브라우저로 도는 설치한 웹 앱
inline AppKind appKind(const std::string& name, const std::string& path) {
    const std::string p = fold(path), n = pc::squash(fold(name)); std::string file = p.substr(p.find_last_of("\\/") == std::string::npos ? 0 : p.find_last_of("\\/") + 1); if (file.size() > 4 && file.compare(file.size() - 4, 4, ".exe") == 0) file.resize(file.size() - 4);
    const std::string all = n + "|" + pc::squash(p); const auto file1 = [&](std::initializer_list<const char*> ks) { return oneOf(file, ks); }; const auto exact = [&](std::initializer_list<const char*> ks) { return oneOf(n, ks) || oneOf(pc::squash(file), ks); };
    if (exact({"suzune", "스즈네"})) return AppKind::Self;
    if (file1({"consent", "credentialuibroker", "logonui", "lockapp", "winlogon", "taskmgr", "regedit", "mmc", "systemsettings", "control", "msiexec", "cmd", "powershell", "pwsh", "powershell_ise", "windowsterminal", "wt", "conhost", "openconsole", "wsl", "bash", "putty"}) || hasOne(p, {"immersivecontrolpanel", "windowsterminal", "sechealthui"}) || oneOf(n, {"설정", "제어판", "settings", "controlpanel", "터미널", "명령프롬프트", "windowspowershell", "설정(settings)", "작업관리자", "레지스트리편집기"})) return AppKind::System;  // 설정은 보안과 권한을 바꿀 수 있고, 터미널은 글이 곧 명령이다
    if (hasOne(all, {"은행", "뱅크", "뱅킹", "증권", "투자", "주식", "트레이딩", "통장", "보안", "백신", "방화벽", "암호관리", "비밀번호", "패스워드", "인증서", "인증기", "지갑", "월렛", "bank", "wallet", "paypal", "password", "passkey", "keepass", "bitwarden", "1password", "lastpass", "dashlane", "enpass", "nordpass", "protonpass", "프로톤패스", "roboform", "로보폼", "keeweb", "keeperpass", "keepersecurity", "buttercup", "padloc", "vault", "authy", "authenticator", "알패스", "alpass", "kleopatra", "클레오파트라", "gpg4win", "gnupg", "strongbox", "yubi",
                     "sechealth", "securityhealth", "windowssecurity", "windowsdefender", "antivirus", "firewall", "v3lite", "ahnlab", "안랩", "alyac", "알약", "avast", "avira", "kaspersky", "norton", "mcafee", "malwarebytes", "bitdefender", "sophos", "trendmicro", "clamav", "veracrypt", "nprotect", "veraport",
                     "영웅문", "키움", "kiwoom", "미래에셋", "카이로스", "kairos", "크레온", "creon", "원큐", "신한sol", "신한쏠", "페이코", "payco", "페이북", "paybooc", "alipay", "알리페이", "venmo", "cashapp", "캐시앱", "revolut", "stripe", "스트라이프", "klarna", "zelle", "robinhood", "etoro", "trading", "트레이딩뷰", "metamask", "메타마스크", "ledgerlive", "exodus", "electrum", "trezor", "비트코인", "bitcoin", "crypto", "upbit", "업비트", "bithumb", "빗썸", "binance", "바이낸스", "coinbase", "코인원", "coinone", "korbit", "코빗", "bybit", "바이비트", "kraken", "metatrader", "securities", "홈택스", "hometax", "위택스", "wetax", "이택스", "인터넷지로",
                     "銀行", "通帳", "証券", "ウォレット", "決済", "marketspeed", "パスワード", "セキュリティ"}) || p.find("\\avg\\") != std::string::npos || exact({"토스", "toss", "wise", "와이즈", "지로", "keeper", "키퍼", "otp", "eset", "hts", "mts", "쏠", "v3", "okx", "n26"}) || pc::endsWith(n, "페이") || pc::endsWith(n, "pay") || pc::endsWith(n, "카드")) return AppKind::Secret;
    if (hasOne(all, {"원격", "remotedesktop", "teamviewer", "팀뷰어", "anydesk", "애니데스크", "rustdesk", "chromeremote", "parsec", "ultravnc", "tightvnc", "realvnc", "vncviewer", "quickassist", "빠른지원", "リモート"}) || exact({"mstsc", "msrdc", "splashtop"})) return AppKind::Remote;
    if (hasOne(all, {"카카오톡", "kakaotalk", "디스코드", "discord", "텔레그램", "telegram", "메신저", "messenger", "whatsapp", "왓츠앱", "microsoftteams", "msteams", "ms-teams", "viber", "바이버", "카카오워크", "kakaowork", "jandi", "webex", "웹엑스", "phonelink", "yourphone", "phoneexperiencehost", "휴대폰과연결", "사용자휴대폰", "네이버웍스", "naverworks", "lineworks", "라인웍스", "nateon", "네이트온", "skype", "스카이프", "wechat", "weixin", "위챗", "微信", "googlechat", "구글챗", "googlemeet", "구글미트", "mattermost", "매터모스트", "rocket.chat", "rocketchat", "로켓챗", "instagram", "인스타그램", "facebook", "페이스북", "snapchat", "스냅챗", "twitter", "트위터", "tiktok", "틱톡",
                     "dooray", "두레이", "gooroomee", "구루미", "teamspeak", "팀스피크", "facetime", "페이스타임", "zulip", "threema", "beeper", "chatwork", "챗워크", "채팅", "チャット", "メッセンジャー"}) || exact({"잔디", "line", "라인", "slack", "슬랙", "signal", "시그널", "zoom", "줌", "zoomworkplace", "teams", "팀즈", "팀스", "qq", "tim", "element", "엘리먼트", "flow", "플로우", "zalo", "wire", "swit", "x", "메시지", "messages", "chat", "meet"})) return AppKind::Chat;
    if (hasOne(p, {"\\steamapps\\", "\\epic games\\", "\\riot games\\", "\\xboxgames\\", "\\battle.net\\", "\\gog galaxy\\", "\\nexon\\", "\\ubisoft\\", "\\ea games\\", "\\rockstar games\\"}) || hasOne(n, {"게임", "ゲーム", "game", "카지노", "casino", "마작", "麻雀", "체스", "고스톱", "맞고"}) || pc::endsWith(n, "포커") || hasOne(all, {"스팀", "steam", "epicgames", "에픽게임즈", "riotclient", "riotgames", "라이엇", "battle.net", "battlenet", "배틀넷", "blizzard", "블리자드", "ubisoft", "유비소프트", "uplay", "rockstargames", "록스타", "eadesktop", "ealauncher", "electronicarts", "xbox", "엑스박스", "gamingapp", "goggalaxy", "geforcenow", "bluestacks", "블루스택", "noxplayer", "녹스플레이어", "ldplayer",
                     "minecraft", "마인크래프트", "マインクラフト", "roblox", "로블록스", "overwatch", "오버워치", "diablo", "디아블로", "starcraft", "스타크래프트", "warcraft", "워크래프트", "hearthstone", "하스스톤", "lostark", "로스트아크", "genshin", "원신", "原神", "starrail", "스타레일", "honkai", "leagueoflegends", "리그오브레전드", "valorant", "발로란트", "maplestory", "메이플스토리", "dungeonfighter", "던전앤파이터", "suddenattack", "서든어택", "pubg", "배틀그라운드", "fortnite", "포트나이트", "kartrider", "카트라이더", "lineage", "리니지", "blackdesert", "검은사막", "finalfantasy", "파이널판타지", "terraria", "테라리아", "stardew", "스타듀",
                     "피망", "pmang", "한게임", "넥슨", "nexon", "넷마블", "netmarble", "candycrush", "캔디크러쉬", "캔디크러시", "king.com", "osu!", "poker", "solitaire", "솔리테어", "솔리테르", "minesweeper", "지뢰찾기", "mahjong"}) || exact({"ea", "osu", "stove", "스토브", "purple", "퍼플", "itch", "피파", "로아", "chess"})) return AppKind::Game;
    if (file1({"chrome_proxy", "msedge_proxy", "brave_proxy", "whale_proxy", "vivaldi_proxy", "msedgewebview2"})) return AppKind::Page;
    if (exact({"chrome", "msedge", "firefox", "whale", "brave", "브레이브", "opera", "오페라", "opera_gx", "operagx", "vivaldi", "비발디", "iexplore", "arc", "아크", "tor", "waterfox", "librewolf", "chromium", "duckduckgo", "덕덕고", "zen", "floorp", "thorium", "comet", "코멧", "atlas", "browser", "palemoon", "sidekick", "seamonkey", "basilisk", "midori", "falkon", "maxthon", "slimjet", "coccoc", "iron", "dia", "mercury", "helium", "ladybird", "orion", "wavebox"}) || hasOne(n, {"browser", "브라우저", "ブラウザ", "chatgptatlas", "yandex", "얀덱스", "samsunginternet", "삼성인터넷", "internetexplorer", "인터넷익스플로러"})) return AppKind::Browser;
    for (const auto& row : pc::kBrowsers()) for (const std::string& b : row) if (n == b) return AppKind::Browser;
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
        case AppKind::Page: return "브라우저로 도는 앱이라 그 안에서는 누르거나 쓰지 않아.";
        case AppKind::Chat: return "메신저 안에서는 누르거나 쓰지 않아.";
        default: return "내 창은 내가 누르지 않아.";
    }
}
// 모델에 보내기 전에 가린다: 전자우편 주소와 여섯 자리부터의 숫자. 숫자 사이의 문장 부호는 넘어가고, "@"와 점 둘레의 빈칸도 넘어간다. 전각 글자도 같게 본다.
// kept 를 주면 "(숫자A)"처럼 번호를 붙이고 가린 것을 담아, 답에서 되살릴 수 있다(shown). 스물여섯을 넘으면 AA, AB 로 간다
inline std::string label(size_t i) { std::string s; for (++i; i; i = (i - 1) / 26) s.insert(s.begin(), static_cast<char>('A' + (i - 1) % 26)); return s; }
// 어디서 온 글인가에 따라 빈칸으로 나눈 수를 달리 본다. Sum: 계산기의 부탁(늘어놓은 수는 따로), Ask: 그 밖의 부탁(계좌처럼 자릿수가 섞인 긴 묶음은 하나로), Name: 창이 준 이름(빈칸과 쉼표도 이어 본다)
enum class From { Sum, Ask, Name };
inline std::string hide(const std::string& text, std::vector<std::string>* kept, From how = From::Sum) {
    const std::wstring w = wide(text); const size_t n = w.size(); std::wstring f = w;  // f: 견줄 꼴. 보이지 않는 글자는 0
    for (size_t i = 0; i < n; ++i) if (w[i] >= 0x80) { const std::wstring x = plain(utf8(w.substr(i, 1))); if (x.empty()) f[i] = 0; else if (x.size() == 1) f[i] = x[0]; }
    for (wchar_t& c : f) if (c == 0x318D || c == 0x119E || c == 0x11A2) c = 0x00B7;  // 자판의 "ㆍ"는 한글 낱자이지만 가운뎃점으로 쓴다
    const auto digit = [&](size_t i) { WORD k = 0; return f[i] >= L'0' && (f[i] <= L'9' || (f[i] >= 0x80 && GetStringTypeW(CT_CTYPE1, &f[i], 1, &k) && (k & C1_DIGIT))); };
    const auto letter = [&](size_t i) { const wchar_t c = f[i]; WORD k = 0; return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xD800 && c <= 0xDFFF) || (c >= 0x80 && GetStringTypeW(CT_CTYPE1, &c, 1, &k) && (k & C1_ALPHA)); };
    const auto part = [&](size_t i) { return !f[i] || digit(i) || letter(i) || std::wstring(L"._%+-").find(f[i]) != std::wstring::npos; };
    const auto ascii = [&](size_t i) { return i < n && f[i] > 0x20 && f[i] < 0x7F && (digit(i) || letter(i)); };
    struct Cut { size_t a, b; const char* kind; }; std::vector<Cut> cuts; std::vector<char> used(n + 1, 0); const auto cut = [&](size_t a, size_t b, const char* kind) { cuts.push_back({a, b, kind}); for (size_t i = a; i < b; ++i) used[i] = 1; };
    if (kept) for (const auto& [head, kind] : {std::pair<const wchar_t*, const char*>{L"(숫자", "숫자"}, {L"(메일", "메일"}}) for (size_t at = 0; (at = w.find(head, at)) != std::wstring::npos;) { size_t e = at + 3; while (e < n && w[e] >= L'A' && w[e] <= L'Z') ++e; if (e < n && e > at + 3 && w[e] == L')') cut(at, e + 1, kind); at = e; }  // 사용자가 쓴 말이 표시와 같다
    for (size_t at = 0; at < n; ++at) if (f[at] == L'@' && !used[at]) {
        size_t a = at, b = at + 1; bool gap = false, dot = false; while (a > 0 && at - a < 3 && f[a - 1] == L' ') --a; while (b < n && b - at < 4 && f[b] == L' ') ++b; gap = a != at || b != at + 1;
        const size_t left = a, right = b; if (a > 1 && f[a - 1] == L'"') { size_t q = a - 1; while (q > 0 && f[q - 1] != L'"' && a - q < 80) --q; if (q > 0 && f[q - 1] == L'"') a = q - 1; } while (a > 0 && !used[a - 1] && part(a - 1)) --a;
        for (;;) { while (b < n && !used[b] && part(b)) { dot = dot || f[b] == L'.'; ++b; } size_t d = b; while (d < n && d - b < 3 && f[d] == L' ') ++d; const bool here = d < n && f[d] == L'.', before = b > right && f[b - 1] == L'.'; if (!here && !(before && d > b)) break; if (here) { ++d; while (d < n && f[d] == L' ') ++d; } if (!ascii(d) || (before && !here && gap == false)) break; dot = true; b = d; }
        if (a < left && b > right && (!gap || dot)) { cut(a, b, "메일"); at = b - 1; }
    }
    // 숫자: 빈칸 없이 부호로 붙은 묶음은 하나로 보고 여섯 자리부터 가린다. 빈칸이 끼면 줄표로 이었거나 전화번호나 카드 번호의 꼴일 때만 잇는다. 쉼표에 빈칸이 붙었으면 늘어놓은 수다("12, 30, 45")
    struct Run { size_t a, b; std::vector<size_t> len; std::wstring head; bool next = false, bare = false; }; std::vector<Run> runs;  // len: 묶음마다 자릿수, head: 첫 묶음, next: 앞의 것과 빈칸 셋 안에 있다, bare: 그 사이가 빈칸뿐이다
    for (size_t i = 0, from = n; i < n;) {
        if (used[i] || !digit(i)) { if (from < n && (used[i] || letter(i) || std::wstring(L"+*^=%<>|\\\n\r\u00D7\u00F7").find(f[i]) != std::wstring::npos) && f[i]) from = n; ++i; continue; }
        size_t e = i; std::wstring g; while (e < n && !used[e] && (digit(e) || !f[e])) { if (f[e]) g += f[e]; ++e; } while (e > i && !f[e - 1]) --e;
        size_t marks = 0, dashes = 0, blanks = 0; bool space = false, comma = false; if (from < n) for (size_t k = from; k < i; ++k) { marks += f[k] != 0; dashes += f[k] == L'-' || (f[k] >= 0x2010 && f[k] <= 0x2015) || f[k] == 0x2212; space = space || f[k] == L' ' || f[k] == L'\t'; blanks += f[k] == L' ' || f[k] == L'\t'; comma = comma || f[k] == L','; if (f[k] == 0x3001 && how != From::Name) marks = 9; }
        if (from < n && marks <= 3 && (how == From::Name || ((!space || dashes == 1) && !(space && comma)))) { runs.back().b = e; runs.back().len.push_back(g.size()); } else runs.push_back({i, e, {g.size()}, g, from < n && marks <= 3 && !comma, from < n && marks <= 3 && blanks == marks});
        i = from = e;
    }
    const auto phone = [&](const Run& r, const std::vector<size_t>& v) { size_t all = 0; for (const size_t k : v) all += k; const bool abroad = r.a > 0 && f[r.a - 1] == L'+';
        return (v.size() == 3 && r.head[0] == L'0' && v[0] <= 4 && v[0] >= 2 && (v[1] == 3 || v[1] == 4) && v[2] == 4) || (abroad && v.size() > 2 && all >= 10 && all <= 15) || (r.head == L"82" && v.size() == 4 && v[1] <= 3 && v[2] >= 3 && v[2] <= 4 && v[3] == 4) || v == std::vector<size_t>{4, 4, 4, 4} || v == std::vector<size_t>{4, 6, 5}; };
    for (size_t i = 0; i < runs.size();) {
        if (how == From::Ask) {  // "204 0815 3360 27": 빈칸만으로 나눈 묶음 셋부터, 모두 열 자리부터, 자릿수가 섞였으면 하나의 번호로 본다
            size_t j = i, sum = 0; bool mixed = false; for (; j < runs.size() && runs[j].len.size() == 1 && (j == i || runs[j].bare); ++j) { sum += runs[j].len[0]; mixed = mixed || runs[j].len[0] != runs[i].len[0]; }
            if (j > i + 2 && sum >= 10 && mixed) { cut(runs[i].a, runs[j - 1].b, "숫자"); i = j; continue; }
        }
        std::vector<size_t> v; size_t best = 0; for (size_t j = i; j < runs.size() && v.size() < 6 && (j == i || runs[j].next); ++j) { v.insert(v.end(), runs[j].len.begin(), runs[j].len.end()); if (j > i && phone(runs[i], v)) best = j; }
        size_t all = 0; for (const size_t k : runs[i].len) all += k; if (best || all >= 6) cut(runs[i].a, runs[best ? best : i].b, "숫자"); i = (best ? best : i) + 1;
    }
    std::sort(cuts.begin(), cuts.end(), [](const Cut& x, const Cut& y) { return x.a < y.a; }); std::string out; size_t from = 0;
    for (const Cut& c : cuts) { out += utf8(w.substr(from, c.a - from)); const std::string what = utf8(w.substr(c.a, c.b - c.a)); std::string no; if (kept) { auto at = std::find(kept->begin(), kept->end(), what); no = label(static_cast<size_t>(at - kept->begin())); if (at == kept->end()) kept->push_back(what); } out += std::string("(") + c.kind + no + ")"; from = c.b; }
    return out + utf8(w.substr(from));
}
inline std::string masked(const std::string& name) { return hide(utf8(plain(name)), nullptr, From::Name); }
// 답에 든 표시를 되살린다. 되살린 글은 다시 보지 않는다. 모르는 표시가 있으면 lost 가 참이다
inline std::string shown(const std::string& s, const std::vector<std::string>& kept, bool* lost = nullptr) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const std::string h = s.substr(i, 7); if (h != "(숫자" && h != "(메일") { out += s[i++]; continue; }
        size_t e = i + 7, no = 0; while (e < s.size() && s[e] >= 'A' && s[e] <= 'Z' && no < 100000) no = no * 26 + static_cast<size_t>(s[e++] - 'A') + 1;
        if (no && no <= kept.size() && e < s.size() && s[e] == ')') { out += kept[no - 1]; i = e + 1; } else { if (lost) *lost = true; out += h; i += 7; }
    }
    return out;
}

}  // namespace inapp
