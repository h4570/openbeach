#include "testing/benchmark.h"

#include "core/config.h"
#include "core/frame_profiler.h"
#include "core/log.h"
#include "game/ui/sprite_anim.h"
#include "testing/determinism.h"

#include <chrono>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

namespace obl::test {
namespace {

struct Phase {
    explicit Phase(const std::string& phaseName) : name(phaseName) {}

    std::string name;
    profile::Recorder recorder;
    std::vector<profile::Duration> times;
    std::map<std::string_view, profile::Duration> zones;
};

std::optional<Phase> g_phase;

double Milliseconds(profile::Duration elapsed)
{
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

void ReportPhase(Phase& phase)
{
    const auto& settings = config::Get();
    const auto threshold = profile::HitchThreshold(settings.profileHitchMs, settings.maxFps);
    const auto summary = profile::SummarizeFrames(std::move(phase.times), threshold);
    OBL_LOG("autotest: bench phase=%s frames=%zu p50_ms=%.6f p95_ms=%.6f p99_ms=%.6f max_ms=%.6f hitches=%zu hitch_ms=%.6f",
            phase.name.c_str(), summary.frames, Milliseconds(summary.p50), Milliseconds(summary.p95), Milliseconds(summary.p99),
            Milliseconds(summary.max), summary.hitches, Milliseconds(threshold));
    for (const auto& [name, elapsed] : phase.zones)
        OBL_LOG("autotest: bench-zone phase=%s zone=%.*s total_ms=%.6f", phase.name.c_str(), static_cast<int>(name.size()), name.data(),
                Milliseconds(elapsed));
}

} // namespace

bool ExecuteBenchmarkCommand(const std::string& name, const std::vector<std::string>& args)
{
    if (name == "bench-begin") {
        if (g_phase)
            OBL_LOG("autotest: FAILED bench-begin (%s already active)", g_phase->name.c_str());
        else if (args.size() != 1 ||
                args[0].find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos ||
                args[0].size() > 64)
            OBL_LOG("autotest: FAILED bench-begin (expected a phase name of up to 64 letters, digits, underscores or hyphens)");
        else if (!(FixedDt() > 0))
            OBL_LOG("autotest: FAILED bench-begin (set fixed-dt first)");
        else
            g_phase.emplace(args[0]);
    } else if (name == "bench-end") {
        if (!args.empty() || !g_phase) {
            OBL_LOG("autotest: FAILED bench-end (needs an active phase and no arguments)");
        } else {
            if (g_phase->times.empty())
                OBL_LOG("autotest: FAILED bench-end (%s has no step frames)", g_phase->name.c_str());
            else
                ReportPhase(*g_phase);
            g_phase.reset();
        }
    } else {
        return false;
    }
    return true;
}

bool BenchmarkActive()
{
    return g_phase.has_value();
}

void FinishBenchmarkScript()
{
    if (!g_phase) return;
    OBL_LOG("autotest: FAILED benchmark (%s is missing bench-end)", g_phase->name.c_str());
    g_phase.reset();
}

BenchmarkFrame::BenchmarkFrame() : m_active(BenchmarkActive())
{
    if (!m_active) return;
    auto& recorder = g_phase->recorder;
    m_previous = std::exchange(profile::g_frame, &recorder);
    recorder.BeginFrame();
    ui::MarkSpritePrefetchFrameStart();
}

BenchmarkFrame::~BenchmarkFrame()
{
    if (!m_active) return;
    const auto& frame = g_phase->recorder.FinishFrame();
    profile::g_frame = m_previous;
    g_phase->times.push_back(frame.elapsed);
    for (const auto& zone : frame.totals) g_phase->zones[zone.name] += zone.elapsed;
}

} // namespace obl::test
