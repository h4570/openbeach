#pragma once

#include <algorithm>

namespace obl::ui {

// Count presented frames so a hitch does not spend the zoom's settling time.
class SpritePrefetchPause {
public:
    void NoteCameraMotion(bool zoomChanged)
    {
        m_motionFrames = kMotionFrames;
        if (zoomChanged) m_zoomFrames = kZoomFrames;
    }

    void NoteForegroundDecode()
    {
        // A sprite needed by the new view was still cold. Give subsequent draws time to settle.
        if (m_zoomFrames > 0) m_zoomFrames = std::max(m_zoomFrames, kMotionFrames);
    }

    bool AdvanceFrame()
    {
        const bool paused = m_motionFrames > 0 || m_zoomFrames > 0;
        if (m_motionFrames > 0) --m_motionFrames;
        if (m_zoomFrames > 0) --m_zoomFrames;
        return paused;
    }

private:
    static constexpr int kMotionFrames = 8;
    // Give the new zoom level about half a second at 60 Hz to draw its newly visible sprites.
    static constexpr int kZoomFrames = 30;
    int m_motionFrames = 0;
    int m_zoomFrames = 0;
};

} // namespace obl::ui
