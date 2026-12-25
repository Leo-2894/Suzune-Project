// 미디어 재생 세션(SMTC) 읽기·보내기(Issue #131 ②). C++/WinRT 는 C++20 코루틴 헤더가 필요해 이 파일만 C++20 으로 빌드한다(CMakeLists.txt).
// 부르는 쪽(syswin.hpp)이 MTA 스레드에서 부른다. 예외는 밖으로 내보내지 않는다.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef GetCurrentTime  // winrt 의 같은 이름 함수와 겹친다
#include <chrono>
#include <string>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include "smtc.hpp"

namespace smtc {

using namespace winrt::Windows::Media::Control;

static GlobalSystemMediaTransportControlsSession current() {
    const auto mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    return mgr ? mgr.GetCurrentSession() : nullptr;
}

bool read(bool& session, bool& playing, std::string& track) {
    session = playing = false; track.clear();
    try {
        const auto s = current();
        if (!s) return true;
        session = true;
        playing = s.GetPlaybackInfo().PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        if (const auto p = s.TryGetMediaPropertiesAsync().get()) track = winrt::to_string(p.Title()) + "\n" + winrt::to_string(p.Artist());
        return true;
    } catch (...) { session = playing = false; track.clear(); return false; }
}

bool send(int which) {  // 0 재생/멈춤, 1 다음, 2 이전
    try {
        const auto s = current();
        if (!s) return false;
        return which == 0 ? s.TryTogglePlayPauseAsync().get() : which == 1 ? s.TrySkipNextAsync().get() : s.TrySkipPreviousAsync().get();
    } catch (...) { return false; }
}

bool sessions(std::vector<Session>& out) {
    out.clear();
    try {
        const auto mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        if (!mgr) return false;
        for (const auto& s : mgr.GetSessions()) {
            Session x; x.app = winrt::to_string(s.SourceAppUserModelId());
            x.playing = s.GetPlaybackInfo().PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            const auto t = s.GetTimelineProperties();
            x.endSec = static_cast<int>((std::chrono::duration_cast<std::chrono::milliseconds>(t.EndTime() - t.StartTime()).count() + 500) / 1000);
            if (const auto p = s.TryGetMediaPropertiesAsync().get()) x.title = winrt::to_string(p.Title());
            out.push_back(x);
        }
        return true;
    } catch (...) { out.clear(); return false; }
}

bool pause(const std::string& app, const std::string& title) {
    try {
        const auto mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        if (mgr) for (const auto& s : mgr.GetSessions()) {
            if (winrt::to_string(s.SourceAppUserModelId()) != app) continue;
            const auto p = s.TryGetMediaPropertiesAsync().get();
            if (p && winrt::to_string(p.Title()) == title) return s.TryPauseAsync().get();
        }
        return false;
    } catch (...) { return false; }
}

static double seconds(winrt::Windows::Foundation::TimeSpan t) { return std::chrono::duration<double>(t).count(); }

// 답하지 않는 앱 하나 때문에 다른 앱까지 멈추지 않게, 2초 안에 답하지 않으면 그만둔다
template <class Op> static auto soon(const Op& op) {
    if (op.wait_for(std::chrono::seconds(2)) != winrt::Windows::Foundation::AsyncStatus::Completed) { op.Cancel(); throw winrt::hresult_canceled(); }
    return op.GetResults();
}

bool players(std::vector<Player>& out) {
    out.clear();
    try {
        const auto mgr = soon(GlobalSystemMediaTransportControlsSessionManager::RequestAsync());
        if (!mgr) return false;
        const auto cur = mgr.GetCurrentSession(); std::string app, title;
        if (cur) try { app = winrt::to_string(cur.SourceAppUserModelId()); if (const auto p = soon(cur.TryGetMediaPropertiesAsync())) title = winrt::to_string(p.Title()); } catch (...) {}
        bool marked = !cur;
        for (const auto& s : mgr.GetSessions()) {
            try {  // 읽는 사이에 닫힌 앱 하나 때문에 다른 앱까지 못 찾지 않는다
                Player x; x.app = winrt::to_string(s.SourceAppUserModelId());
                if (const auto p = soon(s.TryGetMediaPropertiesAsync())) { x.title = winrt::to_string(p.Title()); x.artist = winrt::to_string(p.Artist()); }
                const auto info = s.GetPlaybackInfo(); x.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                if (const auto r = info.PlaybackRate()) x.rate = r.Value();
                if (const auto c = info.Controls()) x.seekable = c.IsPlaybackPositionEnabled();
                const auto t = s.GetTimelineProperties(); x.pos = seconds(t.Position()); x.start = seconds(t.StartTime()); x.end = seconds(t.EndTime());
                if (t.LastUpdatedTime().time_since_epoch().count() > 0) x.age = (std::max)(0.0, seconds(winrt::clock::now() - t.LastUpdatedTime()));
                if (!marked && x.app == app && x.title == title) x.current = marked = true;
                out.push_back(x);
            } catch (...) {}
        }
        return true;
    } catch (...) { out.clear(); return false; }
}

bool act(const Player& who, int nth, Do what, double to) {
    try {
        const auto mgr = soon(GlobalSystemMediaTransportControlsSessionManager::RequestAsync());
        if (mgr) for (const auto& s : mgr.GetSessions()) {
            if (winrt::to_string(s.SourceAppUserModelId()) != who.app) continue;
            const auto p = soon(s.TryGetMediaPropertiesAsync());
            if ((p ? winrt::to_string(p.Title()) : std::string()) != who.title || (p ? winrt::to_string(p.Artist()) : std::string()) != who.artist || nth-- > 0) continue;
            switch (what) {
                case Do::Play: return soon(s.TryPlayAsync());
                case Do::Pause: return soon(s.TryPauseAsync());
                case Do::Next: return soon(s.TrySkipNextAsync());
                case Do::Prev: return soon(s.TrySkipPreviousAsync());
                case Do::Seek: return soon(s.TryChangePlaybackPositionAsync(static_cast<int64_t>(to * 10000000.0)));
            }
        }
        return false;
    } catch (...) { return false; }
}

}  // namespace smtc
