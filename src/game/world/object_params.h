#pragma once

// Mod parameters of objects (`object_params` in mod.json, docs/modding/reference/object-scripts.md#object-parameters): named integers a world
// mod adds to the objects of a building, staff or guest type. The values live in the world script host (a sparse map of the values that differ
// from the default) and the same checks serve the `set-object-param` command and the object scripts.
#include "formats/mod_pack.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace obl::object {
struct Base;
}

namespace obl::object_params {

// The kind ("building", "staff" or "guest") and the catalog key of the type of an object; false for an object that has neither.
bool KindAndType(const object::Base& object, std::string_view& kind, std::string_view& type);

// The declaration of `key` of world mod `mod` that applies to objects of `kind` and `type`, or null.
const mod_pack::ObjectParam* Find(std::span<const mod_pack::ActiveMod> mods, std::string_view mod, std::string_view kind,
        std::string_view type, std::string_view key);

// The value an object holds, or nothing when the mod declares no such parameter for its type.
std::optional<int32_t> Get(const object::Base& object, const std::string& mod, const std::string& key);

// Sets a value after the checks. `fromPlayer` is true for the command, false for a script. Returns null or the reason it was refused (a literal).
const char* Set(object::Base& object, const std::string& mod, const std::string& key, int64_t value, bool fromPlayer);

} // namespace obl::object_params
