#include "media.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>

#include <atomic>

using namespace winrt;
using namespace winrt::Windows::Media::Control;

namespace {
std::atomic<bool> g_pausedByUs{false};

fire_and_forget DoPause() {
    co_await resume_background();
    try {
        auto mgr = co_await GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
        auto session = mgr.GetCurrentSession();
        if (session && session.GetPlaybackInfo().PlaybackStatus() ==
                           GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing) {
            if (co_await session.TryPauseAsync()) g_pausedByUs = true;
        }
    } catch (...) {
    }
}

fire_and_forget DoResume() {
    co_await resume_background();
    try {
        auto mgr = co_await GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
        if (auto session = mgr.GetCurrentSession()) co_await session.TryPlayAsync();
    } catch (...) {
    }
}
}  // namespace

void PauseMediaIfPlaying() { DoPause(); }

void ResumeMediaIfWePaused() {
    if (g_pausedByUs.exchange(false)) DoResume();
}
