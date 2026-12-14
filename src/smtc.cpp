// 미디어 재생 세션(SMTC) 읽기·보내기(Issue #131 ②). C++/WinRT 는 C++20 코루틴 헤더가 필요해 이 파일만 C++20 으로 빌드한다(CMakeLists.txt).
// 부르는 쪽(syswin.hpp)이 MTA 스레드에서 부른다. 예외는 밖으로 내보내지 않는다.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef GetCurrentTime  // winrt 의 같은 이름 함수와 겹친다
#include <string>
#include <winrt/Windows.Foundation.h>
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

}  // namespace smtc
