#include "core/frame_profiler.h"

#include "core/log.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace obl::profile {
namespace {

constexpr size_t kEventsPerFrame = 1024;
constexpr size_t kWorkerEvents = 4096;

double Milliseconds(Duration elapsed)
{
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

int64_t Microseconds(Duration elapsed)
{
    return std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
}

struct WorkerBuffer {
    std::mutex mutex;
    std::deque<Event> zones;
};

WorkerBuffer& Worker()
{
    // Never destroyed: a sprite worker that is only joined by a static destructor can still record a zone.
    static auto* buffer = new WorkerBuffer;
    return *buffer;
}

struct Session {
    Recorder recorder;
    Duration threshold{};
    std::chrono::seconds interval{};
    Time lastSummary{};
    std::filesystem::path tracePath;
    size_t traceFrames = 0;
    size_t frames = 0;
    bool pendingSummary = false;
};

std::optional<Session> g_session;
std::atomic<bool> g_captureWorker{false};

void ReportSummary()
{
    const Summary s = g_session->recorder.Summarize(g_session->threshold);
    if (s.frames == 0) return;
    OBL_LOG("profile: summary frames=%zu p50=%.2f p95=%.2f p99=%.2f max=%.2f ms hitches=%zu", s.frames, Milliseconds(s.p50),
            Milliseconds(s.p95), Milliseconds(s.p99), Milliseconds(s.max), s.hitches);
    g_session->pendingSummary = false;
}

void ReportHitch(const Frame& frame)
{
    const auto ranked = ZoneTotals(frame);
    std::string details;
    for (size_t i = 0; i < std::min<size_t>(ranked.size(), 5); ++i) {
        char entry[128];
        const auto& [name, elapsed] = ranked[i];
        std::snprintf(
                entry, sizeof(entry), "%s%.*s %.2f", i ? ", " : "", static_cast<int>(name.size()), name.data(), Milliseconds(elapsed));
        details += entry;
    }
    OBL_LOG("profile: hitch %.2f ms (%s)%s", Milliseconds(frame.elapsed), details.c_str(), frame.truncated ? " [trace truncated]" : "");
}

void DumpTrace()
{
    g_captureWorker.store(false, std::memory_order_relaxed);
    g_session->traceFrames = 0;
    g_session->recorder.CaptureTrace(false);
    if (g_session->recorder.Frames().empty()) return;
    std::vector<Event> worker;
    {
        auto& buffer = Worker();
        std::lock_guard lock(buffer.mutex);
        worker.assign(buffer.zones.begin(), buffer.zones.end());
        buffer.zones.clear();
    }
    std::ofstream out(g_session->tracePath);
    WriteTrace(out, g_session->recorder.Frames(), worker);
    out.close();
    if (out)
        OBL_LOG("profile: trace written to openbeach-profile.json");
    else
        OBL_LOG("profile: could not write openbeach-profile.json");
}

void ReportFrame()
{
    const Frame& frame = g_session->recorder.Frames().back();
    if (g_session->frames++ == 0) g_session->lastSummary = frame.start;
    g_session->pendingSummary = true;
    if (frame.elapsed > g_session->threshold) ReportHitch(frame);
    const Time ended = frame.start + frame.elapsed;
    if (ended - g_session->lastSummary >= g_session->interval) {
        ReportSummary();
        g_session->lastSummary = ended;
    }
    if (g_session->traceFrames > 0 && g_session->frames == g_session->traceFrames) DumpTrace();
}

} // namespace

void Recorder::BeginFrame()
{
    m_current.totals.clear();
    m_current.events.clear();
    m_current.truncated = false;
    m_current.start = ReadClock();
    m_inFrame = true;
}

void Recorder::EndFrame()
{
    FinishFrame();
    if (m_frames.size() == kMaxTraceFrames) {
        // Reuse the oldest frame's storage after it drops out of the ring.
        Frame oldest = std::move(m_frames.front());
        m_frames.pop_front();
        m_frames.push_back(std::move(m_current));
        m_current = std::move(oldest);
    } else {
        m_frames.push_back(std::move(m_current));
    }
}

const Frame& Recorder::FinishFrame()
{
    m_current.elapsed = ReadClock() - m_current.start;
    m_inFrame = false;
    return m_current;
}

void Recorder::CancelFrame()
{
    m_inFrame = false;
}

void Recorder::Add(Event event, bool trace)
{
    if (!m_inFrame) return;
    const auto matches = [&](const ZoneTotal& zone) { return zone.name == event.name; };
    const auto zone = std::find_if(m_current.totals.begin(), m_current.totals.end(), matches);
    if (zone != m_current.totals.end())
        zone->elapsed += event.elapsed;
    else
        m_current.totals.push_back({event.name, event.elapsed});
    if (!trace || !m_captureTrace) return;
    if (m_current.events.size() < kEventsPerFrame)
        m_current.events.push_back(event);
    else
        m_current.truncated = true;
}

Summary Recorder::Summarize(Duration threshold) const
{
    const size_t count = std::min(m_frames.size(), kHistoryFrames);
    std::vector<Duration> times;
    times.reserve(count);
    for (auto it = m_frames.end() - count; it != m_frames.end(); ++it) times.push_back(it->elapsed);
    return SummarizeFrames(std::move(times), threshold);
}

Summary SummarizeFrames(std::vector<Duration> times, Duration threshold)
{
    if (times.empty()) return {};
    std::sort(times.begin(), times.end());
    const auto rank = [&](size_t pct) { return times[(times.size() * pct + 99) / 100 - 1]; };
    const auto hitches = static_cast<size_t>(times.end() - std::upper_bound(times.begin(), times.end(), threshold));
    return {times.size(), hitches, rank(50), rank(95), rank(99), times.back()};
}

Duration HitchThreshold(int hitchMs, int maxFps)
{
    const int fps = maxFps > 0 ? maxFps : 60;
    if (hitchMs > 0) return std::chrono::duration_cast<Duration>(std::chrono::milliseconds(hitchMs));
    return std::chrono::duration_cast<Duration>(std::chrono::duration<double>(2.0 / fps));
}

std::vector<ZoneTotal> ZoneTotals(const Frame& frame)
{
    auto ranked = frame.totals;
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.elapsed > b.elapsed; });
    return ranked;
}

void WriteTrace(std::ostream& out, const std::deque<Frame>& frames, std::span<const Event> worker)
{
    out.imbue(std::locale::classic());
    out << "{\"traceEvents\":[";
    if (!frames.empty()) {
        const Time origin = frames.front().start;
        const Time end = frames.back().start + frames.back().elapsed;
        bool first = true;
        const auto write = [&](const Event& event, int thread) {
            if (!first) out << ',';
            first = false;
            out << "\n{\"name\":" << std::quoted(event.name) << ",\"ph\":\"X\",\"pid\":1,\"tid\":" << thread
                << ",\"ts\":" << Microseconds(event.start - origin) << ",\"dur\":" << Microseconds(event.elapsed) << '}';
        };
        std::vector<Event> sorted;
        for (const auto& frame : frames) {
            write({"frame", frame.start, frame.elapsed}, 1);
            sorted = frame.events;
            std::stable_sort(sorted.begin(), sorted.end(),
                    [](const Event& a, const Event& b) { return a.start == b.start ? a.elapsed > b.elapsed : a.start < b.start; });
            for (const auto& event : sorted) write(event, 1);
        }
        for (const auto& event : worker) {
            const Time start = std::max(origin, event.start);
            const Time stop = std::min(end, event.start + event.elapsed);
            if (stop > start) write({event.name, start, stop - start}, 2);
        }
    }
    out << "\n]}\n";
}

void Start(const Options& options, const std::filesystem::path& tracePath)
{
    g_session.emplace();
    g_session->threshold = HitchThreshold(options.hitchMs, options.maxFps);
    g_session->interval = std::chrono::seconds(std::max(1, options.summarySec));
    g_session->tracePath = tracePath;
    g_session->traceFrames = std::clamp(options.traceFrames, 0, kMaxTraceFrames);
    g_session->recorder.CaptureTrace(g_session->traceFrames > 0);
    g_captureWorker.store(g_session->traceFrames > 0, std::memory_order_relaxed);
    g_enabled.store(true, std::memory_order_relaxed);
    std::atexit(Stop);
    OBL_LOG("profile: enabled hitch=%.2f ms summary=%d s trace=%zu frames", Milliseconds(g_session->threshold),
            static_cast<int>(g_session->interval.count()), g_session->traceFrames);
}

void Stop()
{
    if (!g_enabled.exchange(false, std::memory_order_relaxed)) return;
    if (g_session->pendingSummary) ReportSummary();
    if (g_session->traceFrames > 0) DumpTrace();
    g_session.reset();
}

FrameScope::FrameScope() : m_active(g_enabled.load(std::memory_order_relaxed))
{
    if (!m_active) return;
    g_frame = &g_session->recorder;
    g_frame->BeginFrame();
}

FrameScope::~FrameScope()
{
    if (!m_active) return;
    g_frame->CancelFrame();
    g_frame = nullptr;
}

void FrameScope::Finish()
{
    if (!m_active) return;
    g_frame->EndFrame();
    g_frame = nullptr;
    m_active = false;
    ReportFrame();
}

WorkerScope::WorkerScope(const char* name)
{
    if (!g_captureWorker.load(std::memory_order_relaxed)) return;
    m_name = name;
    m_start = Clock::now();
}

WorkerScope::~WorkerScope()
{
    if (!m_name) return;
    const Event event{m_name, m_start, Clock::now() - m_start};
    auto& buffer = Worker();
    std::lock_guard lock(buffer.mutex);
    if (!g_captureWorker.load(std::memory_order_relaxed)) return;
    if (buffer.zones.size() == kWorkerEvents) buffer.zones.pop_front();
    buffer.zones.push_back(event);
}

} // namespace obl::profile
