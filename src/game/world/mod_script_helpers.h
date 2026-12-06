// Shared script value and object lookup helpers for mod world and object scripts.
#pragma once

#include "game/game/game_accessors.h"
#include "game/objects/object_base.h"
#include "game/objects/object_registry_api.h"
#include "game/objects/script_text.h"
#include "game/objects/script_types.h"
#include "game/objects/script_value_convert.h"

#include <cmath>
#include <cstdint>

namespace obl::mod_script_helpers {

inline constexpr int32_t kTypeText = 1;
inline constexpr int32_t kTypeInt = 2;
inline constexpr int32_t kTypeFloat = 3;

inline double Number(const script::ScriptValue& value)
{
    return script_value::ToFloat(value.type, static_cast<uint32_t>(value.bits));
}

// The text of a register; null when the register holds no text.
inline const char* Text(const script::ScriptValue& value)
{
    return value.type == kTypeText ? script::text::Of(value.bits) : nullptr;
}

// A register a script did not set: the integer zero every run starts with. (A written `0` is a number, so it counts as given.)
inline bool Given(const script::ScriptValue& value)
{
    return value.type != kTypeInt || value.bits != 0;
}

inline script::ScriptValue Int(int32_t value)
{
    return {kTypeInt, value};
}

inline object::Base* FindObject(double id)
{
    if (!std::isfinite(id) || id < 0 || id > 2147483647.0) return nullptr;
    return object::object_manager::ObjectById(game::GetObjectManager(), static_cast<uint32_t>(id));
}

inline bool IsBuilding(const object::Base& object)
{
    return object.m_type == object::ObjectType::Building;
}

} // namespace obl::mod_script_helpers
