#include "core/frame_profiler.h"
#include "unit_test.h"

#include <array>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

using namespace std::chrono_literals;
using namespace obl::profile;

namespace {

Time g_now;

Time FakeClock()
{
    return g_now;
}

auto Ms(Duration elapsed)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
}

} // namespace

OBL_TEST_CASE("frame_profiler.nested_and_repeated_zones_use_inclusive_time")
{
    Recorder recorder(FakeClock);
    g_now = {};
    recorder.BeginFrame();
    {
        Scope draw(recorder, "draw.objects");
        g_now += 4ms;
        {
            Scope decode(recorder, "sprite.decode");
            g_now += 7ms;
        }
        {
            Scope decode(recorder, "sprite.decode");
            g_now += 3ms;
        }
    }
    g_now += 2ms;
    recorder.EndFrame();

    const auto& frame = recorder.Frames().back();
    const auto zones = ZoneTotals(frame);
    OBL_CHECK_EQ(Ms(frame.elapsed), 16);
    OBL_REQUIRE(zones.size() == 2);
    OBL_CHECK_EQ(zones[0].name, std::string_view("draw.objects"));
    OBL_CHECK_EQ(Ms(zones[0].elapsed), 14);
    OBL_CHECK_EQ(zones[1].name, std::string_view("sprite.decode"));
    OBL_CHECK_EQ(Ms(zones[1].elapsed), 10);
}

OBL_TEST_CASE("frame_profiler.percentiles_hitches_and_bounded_history")
{
    Recorder recorder(FakeClock);
    g_now = {};
    OBL_CHECK_EQ(recorder.Summarize(95ms).frames, 0u);
    for (int i = 1; i <= 100; ++i) {
        recorder.BeginFrame();
        g_now += std::chrono::milliseconds(i);
        recorder.EndFrame();
    }
    recorder.BeginFrame();
    g_now += 2s;
    recorder.CancelFrame();
    const auto summary = recorder.Summarize(95ms);
    OBL_CHECK_EQ(summary.frames, 100u);
    OBL_CHECK_EQ(Ms(summary.p50), 50);
    OBL_CHECK_EQ(Ms(summary.p95), 95);
    OBL_CHECK_EQ(Ms(summary.p99), 99);
    OBL_CHECK_EQ(Ms(summary.max), 100);
    OBL_CHECK_EQ(summary.hitches, 5u);
    for (int i = 0; i < kMaxTraceFrames; ++i) {
        recorder.BeginFrame();
        g_now += 2ms;
        recorder.EndFrame();
    }
    OBL_CHECK_EQ(recorder.Frames().size(), static_cast<size_t>(kMaxTraceFrames));
    const auto recent = recorder.Summarize(2ms);
    OBL_CHECK_EQ(recent.frames, kHistoryFrames);
    OBL_CHECK_EQ(Ms(recent.max), 2);
    OBL_CHECK_EQ(recent.hitches, 0u);
}

OBL_TEST_CASE("frame_profiler.zone_totals_include_spans_past_the_trace_limit")
{
    Recorder recorder(FakeClock);
    recorder.CaptureTrace(true);
    g_now = {};
    recorder.BeginFrame();
    for (int i = 0; i < 2000; ++i) {
        Scope decode(recorder, "sprite.decode");
        g_now += 1ms;
    }
    recorder.EndFrame();

    const auto& frame = recorder.Frames().back();
    OBL_CHECK(frame.truncated);
    OBL_CHECK(frame.events.size() < 2000);
    OBL_REQUIRE(frame.totals.size() == 1);
    OBL_CHECK_EQ(Ms(frame.totals[0].elapsed), 2000);
}

OBL_TEST_CASE("frame_profiler.trace_keeps_worker_on_its_own_track")
{
    Recorder recorder(FakeClock);
    recorder.CaptureTrace(true);
    g_now = Time{} + 5ms;
    recorder.BeginFrame();
    {
        Scope draw(recorder, "draw.gui");
        g_now += 4ms;
    }
    recorder.EndFrame();
    const std::array worker{Event{"sprite.decode", Time{} + 3ms, 20ms}, Event{"outside", Time{} + 10ms, 5ms}};
    std::ostringstream trace;
    WriteTrace(trace, recorder.Frames(), worker);
    const auto events = nlohmann::json::parse(trace.str()).at("traceEvents");
    OBL_REQUIRE(events.size() == 3);
    OBL_CHECK_EQ(events[0].at("name").get<std::string>(), std::string("frame"));
    OBL_CHECK_EQ(events[1].at("tid").get<int>(), 1);
    OBL_CHECK_EQ(events[2].at("name").get<std::string>(), std::string("sprite.decode"));
    OBL_CHECK_EQ(events[2].at("tid").get<int>(), 2);
    OBL_CHECK_EQ(events[2].at("ts").get<int>(), 0);
    OBL_CHECK_EQ(events[2].at("dur").get<int>(), 4000);
}

OBL_TEST_CASE("frame_profiler.fine_zones_total_every_entry_but_trace_only_slow_ones")
{
    Recorder recorder(FakeClock);
    g_now = {};
    recorder.CaptureTrace(true);
    recorder.BeginFrame();
    g_frame = &recorder;
    for (int i = 0; i < 100; ++i) {
        FineScope fast("objects.draw.static");
        g_now += 100us;
    }
    {
        FineScope slow("objects.draw.static");
        g_now += 3ms;
    }
    g_frame = nullptr;
    recorder.EndFrame();

    const auto& frame = recorder.Frames().back();
    const auto zones = ZoneTotals(frame);
    OBL_REQUIRE(zones.size() == 1);
    OBL_CHECK_EQ(Ms(zones[0].elapsed), 13);
    OBL_CHECK_EQ(frame.events.size(), 1u);
    OBL_CHECK_EQ(Ms(frame.events[0].elapsed), 3);
}
