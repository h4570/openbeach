#include "frame_limiter.h"

#include "core/config.h"
#include "core/frame_profiler.h"
#include "core/log.h"
#include "core/os.h"
#include "game/game/game_api.h"

#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <cmath>

namespace obl::platform {

namespace {

constexpr int kStatsIntervalSec = 30;
// Scripted tests (OBL_SCRIPT) read the rate back from `autotest:` lines and cannot wait 30 s per sample.
constexpr int kScriptStatsIntervalSec = 3;
constexpr Uint64 kNsPerSec = 1000000000;
// Animation frames arrive with a jitter of a millisecond or two: a frame that early still counts as due, so MaxFps at
// the display rate keeps every frame instead of every other one.
constexpr Uint64 kBrowserSlackNs = 2000000;

int g_statsIntervalSec = kStatsIntervalSec;
int g_statsReports;

game::GameFrame g_renderFrame;

float g_displayHz;
Uint64 g_frameNs;
bool g_synchronizedPresent;
Uint64 g_nextFrame;
Uint64 g_statsStart;
Uint64 g_overrunNs;
int g_statsFrames;

// SDL_DelayPrecise sleeps most of the wait and spins the last fraction, as accurate as the old high-resolution timer.
// In the browser the main loop runs once per animation frame and must not block: there is nothing to wait for.
void WaitUntil(Uint64 deadline)
{
#ifdef __EMSCRIPTEN__
    (void)deadline;
#else
    const Uint64 now = SDL_GetTicksNS();
    if (deadline > now) {
        OBL_PROFILE_SCOPE("limiter.wait");
        SDL_DelayPrecise(deadline - now);
    }
#endif
}

void RenderLimited(void* game)
{
    g_synchronizedPresent = false;
    g_renderFrame(game);

    Uint64 now = SDL_GetTicksNS();
    if (g_statsStart == 0) g_statsStart = now;
    const int maxFps = config::Get().maxFps;
    if (g_synchronizedPresent && g_displayHz > 0 && (maxFps == config::kMatchDisplayFps || maxFps >= std::lround(g_displayHz))) {
        // The present already waits for the display. A second clock can make us miss the next refresh.
        g_nextFrame = 0;
    } else {
        if (g_nextFrame == 0) g_nextFrame = now;
        g_nextFrame += g_frameNs;
        // After a slow frame, restart the schedule instead of running a burst to catch up.
        if (g_nextFrame + g_frameNs < now) {
            g_overrunNs += now - g_nextFrame;
            g_nextFrame = now;
        } else {
            WaitUntil(g_nextFrame);
        }
    }

    ++g_statsFrames;
    now = SDL_GetTicksNS();
    if (now - g_statsStart >= static_cast<Uint64>(g_statsIntervalSec) * kNsPerSec) {
        const double fps = g_statsFrames * static_cast<double>(kNsPerSec) / static_cast<double>(now - g_statsStart);
        OBL_LOG("frame limiter: %.1f FPS", fps);
        if (g_statsIntervalSec == kScriptStatsIntervalSec) {
            // The same rate without the time lost to overrun frames: it stays at the cap on a CPU-starved host
            // (where the wall-clock rate drops below it) and still shows a limiter that waits too long or not at all.
            const Uint64 elapsed = now - g_statsStart;
            const Uint64 paced = elapsed > g_overrunNs ? elapsed - g_overrunNs : 1;
            const double pacedFps = g_statsFrames * static_cast<double>(kNsPerSec) / static_cast<double>(paced);
            OBL_LOG("autotest: limiter-report limiter-n=%d limiter-fps=%.1f limiter-paced-fps=%.1f", ++g_statsReports, fps, pacedFps);
        }
        g_overrunNs = 0;
        g_statsStart = now;
        g_statsFrames = 0;
    }
}

} // namespace

bool BrowserFrameDue()
{
    // Unlimited, or before the first frame: the schedule starts there.
    if (g_nextFrame == 0) return true;
    return SDL_GetTicksNS() + kBrowserSlackNs >= g_nextFrame;
}

void UpdateFrameLimiterDisplay(SDL_Window* window)
{
    const int maxFps = config::Get().maxFps;
#ifdef __EMSCRIPTEN__
    (void)window;
    const double limit = maxFps; // Match display lets requestAnimationFrame run at its own rate.
#else
    const auto* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    g_displayHz = mode && mode->refresh_rate > 0 ? mode->refresh_rate : 0;
    const double limit =
            maxFps == config::kMatchDisplayFps ? (g_displayHz > 0 ? static_cast<double>(g_displayHz) : config::kDefaultMaxFps) : maxFps;
#endif
    const Uint64 frameNs = limit > 0 ? static_cast<Uint64>(kNsPerSec / limit) : 0;
    if (frameNs == g_frameNs) return;
    g_frameNs = frameNs;
    g_nextFrame = 0;
#ifndef __EMSCRIPTEN__
    // Only the desktop reports the rate: in the browser Match display leaves the animation frame alone.
    if (maxFps == config::kMatchDisplayFps) OBL_LOG("frame limiter: match display, %.3f FPS (reported %.3f Hz)", limit, g_displayHz);
#endif
}

bool ConfigureFrameLimiter(SDL_Window* window)
{
    UpdateFrameLimiterDisplay(window);
    const int maxFps = config::Get().maxFps;
    if (g_frameNs == 0) {
        // -1 is the browser build's default and 0 turns the cap off: requestAnimationFrame is the clock in either case.
        if (maxFps == config::kMatchDisplayFps)
            OBL_LOG("frame limiter: match display (animation frame)");
        else
            OBL_LOG("frame limiter: no software frame cap");
        return true;
    }

    if (os::HasEnv("OBL_SCRIPT")) g_statsIntervalSec = kScriptStatsIntervalSec;
    if (maxFps > 0) OBL_LOG("frame limiter: %d FPS (SDL time)", maxFps);
    return game::WrapGameRender(&RenderLimited, &g_renderFrame);
}

void MarkSynchronizedPresent()
{
    g_synchronizedPresent = true;
}

int FramePacingTargetFps()
{
    const auto& settings = config::Get();
    const int displayFps = static_cast<int>(std::lround(g_displayHz));
    if (settings.vsync && displayFps > 0 && (settings.maxFps <= 0 || settings.maxFps >= displayFps)) return displayFps;
    if (g_frameNs == 0) return 0;
    return static_cast<int>(std::lround(static_cast<double>(kNsPerSec) / g_frameNs));
}

} // namespace obl::platform
