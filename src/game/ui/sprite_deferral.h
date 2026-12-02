#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <unordered_map>

namespace obl::ui {

// How long a draw may keep showing an actor's previous frame while the sheet it needs is decoded in the background. Counted per
// animation from the first draw that waited for it; past it the draw decodes the sheet itself.
class SpriteDeferral {
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    static constexpr std::chrono::milliseconds kBound{250};
    // A wait nobody asked about for this long is over (the actor left the view), and the next one starts afresh.
    static constexpr std::chrono::milliseconds kForget{2000};

    // Whether a draw may still wait for animation `index`.
    bool Wait(uint32_t index, TimePoint now)
    {
        const auto [it, added] = m_waits.try_emplace(index, Entry{now, now});
        if (!added && now - it->second.asked > kForget) it->second.since = now;
        it->second.asked = now;
        return now - it->second.since < kBound;
    }

    // The animation loaded.
    void Done(uint32_t index) { m_waits.erase(index); }

private:
    struct Entry {
        TimePoint since, asked;
    };
    std::unordered_map<uint32_t, Entry> m_waits;
};

// Idle mode: the time the pump may spend after a frame on sheets a draw waits for. Unlike spare-time prefetch it runs while the
// camera moves, and keeps a minimum in a long frame, since waiting only ends in decoding the whole sheet inside a frame.
inline std::chrono::microseconds SpriteUrgentBudget(std::chrono::microseconds elapsed)
{
    constexpr std::chrono::microseconds kFrame{28000}, kLeast{2000}, kMost{8000};
    return std::clamp(kFrame - elapsed, kLeast, kMost);
}

} // namespace obl::ui
