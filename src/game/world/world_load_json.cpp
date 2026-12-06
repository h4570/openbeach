#include "game/world/world_load_json.h"

#include "game/world/world_save.h"
#include "game/world/world_save_json.h"
#include "game/world/save_json_values.h"

#include <bit>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace obl::world_save {
namespace {

using nlohmann::json;

// The World field table (world_save.h VisitFields) read from the document. A missing key gives the bridge's default; a dropped record
// (the `sizeof` constant, the boat list) reads as the zeros the bridge encodes for it.
struct Reader {
    const json& in;
    const ReadContext& context;
    std::string& error;
    std::map<std::string, uint32_t> seen; // occurrences of a repeated name (the objective flags)

    void Fail(const char* name, const std::string& why)
    {
        if (error.empty()) error = std::string("World.") + name + ": " + why;
    }
    // The value of `name`, or null when the key is missing or the record is dropped.
    const json* Value(const char* name)
    {
        const char* key = WorldJsonKey(name);
        if (!key) return nullptr;
        const auto it = in.find(key);
        return it == in.end() ? nullptr : &*it;
    }
    // An integer or float record's value by the rules of save_json_values.h.
    bool Integer(const char* name, const json& v, uint32_t& out)
    {
        const auto bits = IntegerBits(v);
        if (!bits) Fail(name, "not an integer");
        out = bits.value_or(0);
        return bits.has_value();
    }
    bool Float32(const char* name, const json& v, uint32_t& out)
    {
        const auto bits = FloatBits(v);
        if (!bits) Fail(name, "not a float");
        out = bits.value_or(0);
        return bits.has_value();
    }

    void String(const char* name, char (&text)[kMapIdSize])
    {
        std::string narrow;
        if (const json* v = Value(name)) {
            if (!v->is_string() || !context.utf8ToNarrow(v->get_ref<const std::string&>(), narrow)) {
                Fail(name, "text outside the pack's code page");
                return;
            }
        }
        if (narrow.size() >= kMapIdSize) {
            Fail(name, "text of " + std::to_string(narrow.size()) + " bytes");
            return;
        }
        // ReadString: the bytes and a terminator; the rest of the buffer keeps what it held.
        std::memcpy(text, narrow.data(), narrow.size());
        text[narrow.size()] = 0;
    }
    void Int(const char* name, int32_t& field)
    {
        if (std::string_view(name) == "available_building_count") {
            const auto it = in.find("available_buildings");
            field = it == in.end() ? 0 : static_cast<int32_t>(it->size());
            return;
        }
        uint32_t value = 0;
        if (const json* v = Value(name)) Integer(name, *v, value);
        field = static_cast<int32_t>(value);
    }
    void UInt(const char* name, uint32_t& field)
    {
        const uint32_t i = seen[name]++;
        uint32_t value = 0;
        if (const json* list = Value(name)) {
            if (!list->is_array() || i >= list->size())
                Fail(name, "no element " + std::to_string(i));
            else
                Integer(name, (*list)[i], value);
        }
        field = value;
    }
    void Float(const char* name, float& field)
    {
        uint32_t bits = 0;
        if (const json* v = Value(name)) Float32(name, *v, bits);
        field = std::bit_cast<float>(bits);
    }
    void Bool(const char* name, uint8_t& field)
    {
        uint32_t value = 0;
        if (const json* v = Value(name)) Integer(name, *v, value);
        field = static_cast<uint8_t>(value);
    }
    void Ints(const char* name, int* values, int count, Scope)
    {
        if (std::string_view(name) == "available_buildings") return AvailableBuildings(values, count);
        const json* list = Value(name);
        if (list && (!list->is_array() || list->size() != static_cast<size_t>(count)))
            return Fail(name, "not a list of " + std::to_string(count));
        for (int i = 0; i < count; ++i) {
            uint32_t value = 0;
            if (list) Integer(name, (*list)[static_cast<size_t>(i)], value);
            values[i] = static_cast<int>(value);
        }
    }
    void Floats(const char* name, float* values, int count, Scope)
    {
        const json* list = Value(name);
        if (list && (!list->is_array() || list->size() != static_cast<size_t>(count)))
            return Fail(name, "not a list of " + std::to_string(count));
        for (int i = 0; i < count; ++i) {
            uint32_t bits = 0;
            if (list) Float32(name, (*list)[static_cast<size_t>(i)], bits);
            values[i] = std::bit_cast<float>(bits);
        }
    }
    void ScriptState(const char* name, uint32_t& state)
    {
        uint32_t value = 0;
        if (const json* v = Value(name)) Integer(name, *v, value);
        state = value;
    }

    // The available buildings' catalog positions, then 0 up to the table's size (as the bridge encodes them).
    void AvailableBuildings(int* ids, int count)
    {
        const auto it = in.find("available_buildings");
        const size_t listed = it == in.end() ? 0 : it->size();
        if (listed > static_cast<size_t>(count))
            return Fail("available_buildings", std::to_string(listed) + " over " + std::to_string(count));
        for (int i = 0; i < count; ++i) {
            int32_t id = 0;
            if (static_cast<size_t>(i) < listed) {
                const json& key = (*it)[static_cast<size_t>(i)];
                id = key.is_string() ? context.buildingId(key.get_ref<const std::string&>()) : -1;
                if (id < 0) Fail("available_buildings", "building " + key.dump() + " not in the catalog");
            }
            ids[i] = id;
        }
    }
};

} // namespace

bool ReadWorldJson(const json& in, const ReadContext& context, world::World& world, uint32_t& scriptState, std::string& error)
{
    error.clear();
    if (!in.is_object()) {
        error = "World: not an object";
        return false;
    }
    Reader reader{in, context, error};
    VisitFields(world, scriptState, reader);
    world.m_showBookings.clear();
    world.m_nextShowBookingId = 1;
    try {
        const auto bookings = in.find("runtime_show_bookings");
        if (bookings != in.end()) {
            if (!bookings->is_array() || bookings->size() > 4096) throw std::runtime_error("runtime_show_bookings is not a bounded list");
            std::set<int32_t> ids;
            int32_t largestId = 0;
            for (size_t i = 0; i < bookings->size(); ++i) {
                const json& entry = (*bookings)[i];
                if (!entry.is_object()) throw std::runtime_error("runtime_show_bookings[" + std::to_string(i) + "] is not an object");
                if (!entry.contains("id") || !entry["id"].is_number_integer() || !entry.contains("day") ||
                        !entry["day"].is_number_integer())
                    throw std::runtime_error("runtime_show_bookings[" + std::to_string(i) + "] has a non-integer id or day");
                const int64_t id = entry["id"].get<int64_t>();
                const int64_t day = entry["day"].get<int64_t>();
                if (id <= 0 || id > std::numeric_limits<int32_t>::max() || day < 0 || day > std::numeric_limits<int32_t>::max())
                    throw std::runtime_error("runtime_show_bookings[" + std::to_string(i) + "] has an out-of-range id or day");
                if (!ids.insert(static_cast<int32_t>(id)).second) throw std::runtime_error("runtime_show_bookings has duplicate ids");
                const json* buildingField = entry.contains("building") ? &entry["building"] : nullptr;
                const json* eventKey = entry.contains("show") ? &entry["show"] : nullptr;
                if (!buildingField || !buildingField->is_number_integer() || !eventKey || !eventKey->is_string())
                    throw std::runtime_error("runtime_show_bookings entry has no building id or show key");
                const int64_t buildingValue = buildingField->get<int64_t>();
                if (buildingValue < 0 || buildingValue > std::numeric_limits<int32_t>::max())
                    throw std::runtime_error("runtime_show_bookings entry has an out-of-range building id");
                const int32_t building = static_cast<int32_t>(buildingValue);
                const int32_t event = context.eventId ? context.eventId(eventKey->get_ref<const std::string&>()) : -1;
                if (event < 0) throw std::runtime_error("runtime_show_bookings entry names an unknown show");
                if (!entry.contains("start")) throw std::runtime_error("runtime_show_bookings entry has no start time");
                const auto bits = FloatBits(entry["start"]);
                if (!bits) throw std::runtime_error("runtime_show_bookings entry has an invalid start time");
                const float start = std::bit_cast<float>(*bits);
                if (!std::isfinite(start) || start < 0.0f || start >= 24.0f)
                    throw std::runtime_error("runtime_show_bookings entry has an out-of-range start time");
                if (entry.contains("started") && !entry["started"].is_boolean())
                    throw std::runtime_error("runtime_show_bookings entry has a non-boolean started flag");
                world.m_showBookings.push_back(
                        {static_cast<int32_t>(id), building, event, static_cast<int32_t>(day), start, entry.value("started", false)});
                largestId = std::max(largestId, static_cast<int32_t>(id));
            }
            const auto nextId = in.find("next_show_booking_id");
            if (nextId != in.end()) {
                if (!nextId->is_number_integer()) throw std::runtime_error("next_show_booking_id is not an integer");
                const int64_t value = nextId->get<int64_t>();
                if (value <= largestId || value > std::numeric_limits<int32_t>::max())
                    throw std::runtime_error("next_show_booking_id is out of range");
                world.m_nextShowBookingId = static_cast<int32_t>(value);
            } else if (largestId < std::numeric_limits<int32_t>::max()) {
                world.m_nextShowBookingId = largestId + 1;
            } else {
                throw std::runtime_error("runtime_show_bookings exhausted the booking id range");
            }
        } else if (const auto nextId = in.find("next_show_booking_id"); nextId != in.end()) {
            if (!nextId->is_number_integer()) throw std::runtime_error("next_show_booking_id is not an integer");
            const int64_t value = nextId->get<int64_t>();
            if (value < 1 || value > std::numeric_limits<int32_t>::max()) throw std::runtime_error("next_show_booking_id is out of range");
            world.m_nextShowBookingId = static_cast<int32_t>(value);
        }
    } catch (const std::exception& failure) {
        if (error.empty()) error = std::string("World.runtime_show_bookings: ") + failure.what();
    }
    return error.empty();
}

} // namespace obl::world_save
