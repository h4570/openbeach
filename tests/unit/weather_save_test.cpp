#include "game/weather/weather_save.h"
#include "unit_test.h"

#include <cstdint>
#include <string_view>

using namespace obl;
namespace {
struct LoadVisitor {
    void UInt(const char*, uint32_t&) {}
    void Float(const char*, float&) {}
    void Floats(const char*, float*, int) {}
    void Int(const char* name, int& value)
    {
        if (std::string_view(name) == "next_event") value = 2;
        if (std::string_view(name) == "event_count") value = 2;
        if (std::string_view(name) == "current_day_offset") value = 3;
    }
    void Bool(const char*, uint8_t&) {}
    void Area(const char*, int&) {}
    void Bitmap(const char*, weather::Weather&) {}
    void Dword(const char*, uint32_t&) {}
};
} // namespace
OBL_TEST_CASE("weather_save.load_bounds_event_cursors_to_rebuilt_schedule")
{
    weather::Weather empty;
    LoadVisitor visitor;
    weather::LoadFields(empty, visitor);
    OBL_CHECK_EQ(empty.m_eventCount, 0);
    OBL_CHECK_EQ(empty.m_nextEvent, 0);

    weather::Weather shortSchedule;
    auto entry = std::make_unique<weather::WeatherEntry>();
    entry->m_day = 1;
    shortSchedule.m_schedule.push_back(std::move(entry));
    weather::LoadFields(shortSchedule, visitor);
    OBL_CHECK_EQ(shortSchedule.m_schedule.size(), size_t{1});
    OBL_CHECK_EQ(shortSchedule.m_eventCount, 1);
    OBL_CHECK_EQ(shortSchedule.m_nextEvent, 1);
    OBL_CHECK_EQ(shortSchedule.m_schedule[0]->m_day, 4);
}
