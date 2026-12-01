#include "game/world/object_params.h"

#include "game/game/game_accessors.h"
#include "game/objects/object_building.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_staff.h"
#include "game/tables/world_params_leaves.h"
#include "game/world/world_script_host.h"
#include "game/world/world_state.h"

namespace obl::object_params {

namespace {

bool IsStaff(const object::Base& object)
{
    using object::ObjectType;
    switch (object.m_type) {
    case ObjectType::ServiceStaff:
    case ObjectType::Lifeguard:
    case ObjectType::Mechanic:
    case ObjectType::Rep:
    case ObjectType::Builder:
    case ObjectType::Cleaner:
    case ObjectType::SecurityGuard:
    case ObjectType::CustomStaff:
    case ObjectType::SnootyStaff: return true;
    default: return false;
    }
}

} // namespace

bool KindAndType(const object::Base& object, std::string_view& kind, std::string_view& type)
{
    if (object.m_type == object::ObjectType::Building) {
        const auto* definition = static_cast<const object::Building&>(object).m_definition;
        if (!definition) return false;
        kind = "building";
        type = definition->m_key;
        return true;
    }
    if (object.m_type == object::ObjectType::Guest) {
        const auto* definition = static_cast<const object::Guest&>(object).m_definition;
        if (!definition) return false;
        kind = "guest";
        type = definition->m_key;
        return true;
    }
    if (IsStaff(object)) {
        const auto* definition = static_cast<const object::Staff&>(object).m_staffDefinition;
        if (!definition) return false;
        kind = "staff";
        type = definition->m_key;
        return true;
    }
    return false;
}

const mod_pack::ObjectParam* Find(
        std::span<const mod_pack::ActiveMod> mods, std::string_view mod, std::string_view kind, std::string_view type, std::string_view key)
{
    for (const mod_pack::ActiveMod& active : mods) {
        if (active.manifest.id != mod || !mod_pack::Recorded(active)) continue;
        for (const mod_pack::ObjectParam& param : active.manifest.objectParams)
            if (param.kind == kind && param.type == type && param.key == key) return &param;
    }
    return nullptr;
}

namespace {

const mod_pack::ObjectParam* Declared(const object::Base& object, const std::string& mod, const std::string& key)
{
    std::string_view kind, type;
    if (!KindAndType(object, kind, type)) return nullptr;
    return Find(mod_pack::Active(), mod, kind, type, key);
}

} // namespace

std::optional<int32_t> Get(const object::Base& object, const std::string& mod, const std::string& key)
{
    const mod_pack::ObjectParam* param = Declared(object, mod, key);
    if (!param) return std::nullopt;
    const world::World* world = game::GetWorld();
    if (!world || !world->m_worldScriptHost) return param->initial;
    return world->m_worldScriptHost->ObjectParam(object.m_id, mod, key, param->initial);
}

const char* Set(object::Base& object, const std::string& mod, const std::string& key, int64_t value, bool fromPlayer)
{
    const mod_pack::ObjectParam* param = Declared(object, mod, key);
    if (!param) return "the mod declares no such parameter for this object";
    if (const char* reason = mod_pack::CheckObjectParamValue(*param, value, fromPlayer)) return reason;
    world::World* world = game::GetWorld();
    if (!world || !world->m_worldScriptHost) return "no world";
    world->m_worldScriptHost->SetObjectParam(object.m_id, mod, key, static_cast<int32_t>(value), param->initial);
    return {};
}

} // namespace obl::object_params
