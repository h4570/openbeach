#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <iosfwd>
#include <span>
#include <string_view>
#include <vector>

namespace obl::profile {

using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Duration = Clock::duration;

// Zone names are static strings. Each event is inclusive of its children.
struct Event {
    const char* name;
    Time start;
    Duration elapsed;
};

struct ZoneTotal {
    std::string_view name;
    Duration elapsed;
};

struct Frame {
    Time start;
    Duration elapsed;
    std::vector<ZoneTotal> totals;
    std::vector<Event> events;
    bool truncated = false;
};

struct Summary {
    size_t frames = 0;
    size_t hitches = 0;
    Duration p50{}, p95{}, p99{}, max{};
};

inline constexpr size_t kHistoryFrames = 300;
inline constexpr int kMaxTraceFrames = 600;

class Recorder {
public:
    using Now = Time (*)();

    explicit Recorder(Now now = &Clock::now) : m_now(now) {}

    void BeginFrame();
    void EndFrame();
    const Frame& FinishFrame(); // Finish without adding to the rolling history.
    void CancelFrame();
    void Add(Event event);
    Time ReadClock() const { return m_now(); }
    void CaptureTrace(bool capture) { m_captureTrace = capture; }

    const std::deque<Frame>& Frames() const { return m_frames; }
    Summary Summarize(Duration threshold) const;

private:
    Now m_now;
    Frame m_current{};
    std::deque<Frame> m_frames;
    bool m_inFrame = false;
    bool m_captureTrace = false;
};

std::vector<ZoneTotal> ZoneTotals(const Frame& frame);
Summary SummarizeFrames(std::vector<Duration> times, Duration threshold);
Duration HitchThreshold(int hitchMs, int maxFps);
void WriteTrace(std::ostream& out, const std::deque<Frame>& frames, std::span<const Event> worker);

struct Options {
    int hitchMs = 0; // 0 uses twice the frame cap's period (60 Hz if uncapped)
    int maxFps = 60;
    int summarySec = 10;
    int traceFrames = 0; // 0 disables trace capture
};

inline std::atomic<bool> g_enabled{false};
inline thread_local Recorder* g_frame = nullptr;

void Start(const Options& options, const std::filesystem::path& tracePath);
void Stop();

class FrameScope {
public:
    FrameScope();
    ~FrameScope();
    FrameScope(const FrameScope&) = delete;
    FrameScope& operator=(const FrameScope&) = delete;

    void Finish();

private:
    bool m_active;
};

class Scope {
public:
    explicit Scope(const char* name) : m_name(name)
    {
        m_recorder = g_frame;
        if (m_recorder) m_start = m_recorder->ReadClock();
    }

    Scope(Recorder& recorder, const char* name) : m_recorder(&recorder), m_name(name), m_start(recorder.ReadClock()) {}

    ~Scope()
    {
        if (m_recorder) m_recorder->Add({m_name, m_start, m_recorder->ReadClock() - m_start});
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    Recorder* m_recorder = nullptr;
    const char* m_name;
    Time m_start{};
};

// The sprite worker has its own bounded event buffer. Its time does not count towards the main thread's zone totals.
class WorkerScope {
public:
    explicit WorkerScope(const char* name);
    ~WorkerScope();
    WorkerScope(const WorkerScope&) = delete;
    WorkerScope& operator=(const WorkerScope&) = delete;

private:
    const char* m_name = nullptr;
    Time m_start{};
};

} // namespace obl::profile

#define OBL_PROFILE_SCOPE_NAME_(line) oblProfileScope##line
#define OBL_PROFILE_SCOPE_NAME(line) OBL_PROFILE_SCOPE_NAME_(line)
#define OBL_PROFILE_SCOPE(name) ::obl::profile::Scope OBL_PROFILE_SCOPE_NAME(__LINE__)(name)
