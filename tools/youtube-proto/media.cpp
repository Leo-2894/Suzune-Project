// 시제품(Issue #139 순서 0): 제품의 src/smtc.cpp 는 "지금 세션" 하나만 읽어 다른 앱과 구분할 수 없다. 여기서는 세션마다 앱·제목·길이를 읽는다.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef GetCurrentTime
#include <chrono>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include "media.hpp"

namespace media {
using namespace winrt::Windows::Media::Control;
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
}
