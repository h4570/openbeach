#pragma once

namespace obl::ui {

// How many worker threads may decode speculative (warm) sheets at once. One: the others stay asleep through calm frames, so
// they take neither cores nor memory bandwidth from the game's thread, and stay free for sheets near the view.
class SpriteWarmSlots {
public:
    static constexpr int kSlots = 1;

    bool Free() const { return m_taken < kSlots; }
    void Take() { ++m_taken; }
    void Release() { --m_taken; }

private:
    int m_taken = 0;
};

} // namespace obl::ui
