#pragma once

struct SDL_Window;

namespace obl::platform {

// Caps rendering at [Display] MaxFps using SDL time. Simulation time advances independently.
bool ConfigureFrameLimiter(SDL_Window* window);
// Re-resolves the cap after the window moves to a different display or the mode changes.
void UpdateFrameLimiterDisplay(SDL_Window* window);
// A renderer paced this frame on the display's refresh.
void MarkSynchronizedPresent();

// Initial target for the profiler, based on the settings and the window's current display.
int FramePacingTargetFps();

// The browser cannot wait (docs/architecture/browser-build.md): its main loop runs at the display rate and skips the
// frames that would come before MaxFps allows the next one. True with no limit.
bool BrowserFrameDue();

} // namespace obl::platform
