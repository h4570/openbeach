#pragma once

#include "game/events/event_state.h"
#include "game/ferry/ferry_state.h"
#include "game/weather/weather_state.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <stdexcept>
#include <string>

namespace obl::world_save {

inline nlohmann::ordered_json WriteRuntimeControls(
        const disaster::Manager& events, const weather::Weather& weather, const ferry::Manager& ferry)
{
    using Json = nlohmann::ordered_json;
    auto controls = Json::object();
    if (!events.suppressedKinds.empty()) controls["suppressed_disasters"] = events.suppressedKinds;
    if (!events.runtimeEvents.empty()) {
        auto entries = Json::array();
        for (const auto& [kind, event] : events.runtimeEvents) {
            Json entry = {{"kind", kind}, {"hours", event.duration}};
            if (event.endHour) entry["end_hour"] = *event.endHour;
            entries.push_back(std::move(entry));
        }
        controls["disasters"] = std::move(entries);
    }
    if (weather.m_schedulePaused) controls["weather_paused"] = true;
    if (weather.m_pendingOverride)
        controls["pending_weather"] = {{"kind", weather.m_pendingOverride->kind}, {"hours", weather.m_pendingOverride->duration}};
    if (weather.m_overrideEndHour)
        controls["weather_override"] = {{"end_hour", *weather.m_overrideEndHour}, {"previous_kind", weather.m_weatherBeforeOverride}};
    if (ferry.arrivalsPaused) controls["arrivals_paused"] = true;
    if (!ferry.scriptArrivals.empty()) controls["arrivals"] = ferry.scriptArrivals;
    return controls;
}

inline bool ReadRuntimeControls(
        const nlohmann::json& world, disaster::Manager& events, weather::Weather& weather, ferry::Manager& ferry, std::string& error)
{
    events.suppressedKinds.clear();
    events.runtimeEvents.clear();
    weather.m_pendingOverride.reset();
    weather.m_overrideEndHour.reset();
    weather.m_schedulePaused = false;
    ferry.arrivalsPaused = false;
    ferry.scriptArrivals.clear();

    const auto controls = world.find("runtime_controls");
    if (controls == world.end()) return true;
    try {
        const auto readNumber = [](const nlohmann::json& value) {
            const double number = value.get<double>();
            if (!std::isfinite(number)) throw std::runtime_error("expected a finite number");
            return number;
        };
        const auto readInt = [&](const nlohmann::json& value, int min, int max) {
            const double number = readNumber(value);
            if (!value.is_number_integer() || number < min || number > max) throw std::runtime_error("integer out of range");
            return static_cast<int>(number);
        };
        const auto readHours = [&](const nlohmann::json& value, float max) {
            const float hours = static_cast<float>(readNumber(value));
            if (!(hours > 0 && hours <= max)) throw std::runtime_error("duration out of range");
            return hours;
        };
        const auto readList = [&](const char* key, size_t max) {
            auto list = controls->value(key, nlohmann::json::array());
            if (!list.is_array() || list.size() > max) throw std::runtime_error("list out of range");
            return list;
        };
        for (const auto& kind : readList("suppressed_disasters", disaster::kRuntimeDisasterLimit))
            events.suppressedKinds.insert(readInt(kind, 0, disaster::kRuntimeDisasterLimit - 1));
        for (const auto& entry : readList("disasters", disaster::kRuntimeDisasterLimit)) {
            const int kind = readInt(entry.at("kind"), 0, disaster::kRuntimeDisasterLimit - 1);
            disaster::RuntimeEvent event{readHours(entry.at("hours"), disaster::kMaxRuntimeDisasterHours), {}};
            if (entry.contains("end_hour")) event.endHour = readNumber(entry.at("end_hour"));
            if (!events.runtimeEvents.emplace(kind, event).second) throw std::runtime_error("duplicate disaster kind");
        }
        weather.m_schedulePaused = controls->value("weather_paused", false);
        if (const auto pending = controls->find("pending_weather"); pending != controls->end())
            weather.m_pendingOverride = weather::WeatherOverride{
                    static_cast<uint32_t>(readInt(pending->at("kind"), 0, 5)), readHours(pending->at("hours"), weather::kMaxOverrideHours)};
        if (const auto active = controls->find("weather_override"); active != controls->end()) {
            weather.m_overrideEndHour = readNumber(active->at("end_hour"));
            weather.m_weatherBeforeOverride = static_cast<uint32_t>(readInt(active->at("previous_kind"), 0, 5));
        }
        ferry.arrivalsPaused = controls->value("arrivals_paused", false);
        for (const auto& count : readList("arrivals", ferry::kMaxPendingScriptArrivals))
            ferry.scriptArrivals.push_back(readInt(count, 1, ferry::kMaxArrivalGuests));
        return true;
    } catch (const std::exception& failure) {
        error = std::string("world.runtime_controls: ") + failure.what();
        return false;
    }
}

} // namespace obl::world_save
