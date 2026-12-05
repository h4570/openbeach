// The generic functions of mod object scripts (mod_script_functions.h) over the game state; the pure checks are in mod_script_functions.cpp.
#include "game/objects/mod_script_functions.h"

#include "core/ascii_case.h"
#include "game/cleaning/cleaning_manager.h"
#include "game/objects/building_api.h"
#include "game/objects/building_methods.h"
#include "game/objects/object_moving.h"
#include "game/objects/object_scenery.h"
#include "game/objects/scenery_names.h"
#include "game/objects/staff_call.h"
#include "game/objects/staff_call_cleaner.h"
#include "game/objects/staff_profession_receive.h"
#include "game/objects/staff_rep_security.h"
#include "game/world/world_params_queries.h"
#include "game/game/game_accessors.h"
#include "game/messages/message_handler.h"
#include "game/messages/message_state.h"
#include "game/objects/building_queue_state.h"
#include "game/objects/object_building.h"
#include "game/objects/object_create_params.h"
#include "game/objects/guest.h"
#include "game/objects/guest_group.h"
#include "game/objects/guest_walk_targets.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_registry_api.h"
#include "game/objects/object_staff.h"
#include "game/objects/script_text.h"
#include "game/objects/script_value_convert.h"
#include "game/world/object_params.h"
#include "game/tables/world_params_leaves.h"
#include "game/tables/world_params_tables.h"
#include "game/ui/map_view.h"
#include "game/world/world_create.h"
#include "game/world/world_effects.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>

namespace obl::mod_script {
namespace {

using object::Base;

constexpr int32_t kTypeText = 1, kTypeFloat = 3;

double Number(const script::ScriptValue& value)
{
    return script_value::ToFloat(value.type, static_cast<uint32_t>(value.bits));
}

// The text of a register; null when the register holds no text.
const char* Text(const script::ScriptValue& value)
{
    return value.type == kTypeText ? script::text::Of(value.bits) : nullptr;
}

script::ScriptValue Int(int32_t value)
{
    return {2, value};
}

Base* Find(double id)
{
    if (!std::isfinite(id) || id < 0 || id > 2147483647.0) return nullptr;
    return object::object_manager::ObjectById(game::GetObjectManager(), static_cast<uint32_t>(id));
}

bool IsBuilding(const Base& object)
{
    return object.m_type == object::ObjectType::Building;
}

// The point an object is reached at: the entrance of a building that has one, else its position.
const float* ReachPoint(const Base& object)
{
    if (IsBuilding(object)) {
        const auto& building = static_cast<const object::Building&>(object);
        if (building.m_Entrance) return building.m_EntrancePoint;
    }
    return object.m_WorldXYZ;
}

void TileOf(const float* world, int tile[2])
{
    ui::MapView::WorldToTile(tile, world);
}

double Distance2(const Base& a, const Base& b)
{
    const double dx = static_cast<double>(a.m_WorldXYZ[0]) - b.m_WorldXYZ[0];
    const double dy = static_cast<double>(a.m_WorldXYZ[1]) - b.m_WorldXYZ[1];
    return dx * dx + dy * dy;
}

// The guests and staff around the object within `radius` tiles, without the object itself.
object::object_manager::ObjectList Around(const Base& self, int radius)
{
    int tile[2] = {};
    TileOf(self.m_WorldXYZ, tile);
    auto list = object::object_manager::GetObjectsNearTile(game::GetObjectManager(), tile[0], tile[1], radius);
    list.erase(std::remove(list.begin(), list.end(), const_cast<Base*>(&self)), list.end());
    return list;
}

void Post(int sender, int receiver, int type, int data, int flags)
{
    messages::Message message{};
    message.sender = sender;
    message.receiver = receiver;
    message.type = type;
    message.data = data;
    message.flags = flags;
    messages::message_facade::Post(messages::message_facade::Current(), &message);
}

// The nearest building by its catalog key, or by the family of one of its commodities (Arg1 is then a family key).
std::string FindNearest(Base& self, Registers& r, bool byFamily)
{
    const char* wanted = Text(r.arg[0]);
    if (!wanted || !*wanted) return "Arg1 must be a text";
    auto* params = game::GetWorldParams();
    int family = -1;
    if (byFamily) {
        for (const auto& row : params->m_commodityFamilies)
            if (ascii::EqualsNoCase(row.m_key, wanted)) family = row.m_id;
        if (family < 0) return std::string("unknown commodity family \"") + wanted + "\"";
    }
    Base* best = nullptr;
    double bestDistance = 0;
    for (Base* object : game::GetObjectManager()->m_buildings) {
        const auto* definition = static_cast<const object::Building*>(object)->m_definition;
        if (!definition) continue;
        bool match = false;
        if (!byFamily) {
            match = ascii::EqualsNoCase(definition->m_key, wanted);
        } else {
            for (int slot = 0; slot < definition->m_NumCommodities && !match; ++slot) {
                const int commodity = definition->m_Commodity[slot];
                for (const auto& row : params->m_commodities)
                    if (row.m_id == commodity && row.m_family == family) match = true;
            }
        }
        if (!match) continue;
        const double distance = Distance2(self, *object);
        if (!best || distance < bestDistance || (distance == bestDistance && object->m_id < best->m_id)) {
            best = object;
            bestDistance = distance;
        }
    }
    r.result = Int(best ? static_cast<int32_t>(best->m_id) : -1);
    return {};
}

std::string FindBusiestBuilding(Registers& r)
{
    const char* key = Text(r.arg[0]);
    if ((r.arg[0].type != 2 || r.arg[0].bits != 0) && (!key || !*key)) return "Arg1 must be a building catalog key";
    const object::Building* best = nullptr;
    size_t bestLoad = 0;
    for (const Base* object : game::GetObjectManager()->m_buildings) {
        const auto& building = static_cast<const object::Building&>(*object);
        if (!building.m_definition || building.m_waitingForDeath || building.m_state != 0 || building.m_RepairState >= 3 ||
                building.m_OpenStatus != 0 || (key && !ascii::EqualsNoCase(building.m_definition->m_key, key)))
            continue;
        const auto* queue = static_cast<const object::BuildingQueue*>(building.m_queue);
        // The places taken by guests being served; the residents of a hotel (m_NumGuests) are not a crowd.
        const size_t load = static_cast<size_t>(std::max(0, building.m_CurCapacity)) + (queue ? queue->m_qlQueue.size() : 0);
        if (load > bestLoad || (best && load == bestLoad && building.m_id < best->m_id)) {
            bestLoad = load;
            best = &building;
        }
    }
    r.result = Int(best ? static_cast<int32_t>(best->m_id) : -1);
    return {};
}

std::string WalkToObject(Base& self, Registers& r)
{
    const Base* target = Find(Number(r.arg[0]));
    if (!target) return "Arg1 is not an object";
    // A walk message carries the point in world coordinates, x in flags and y in data.
    const float* point = ReachPoint(*target);
    const guest_walk::Goal goal = guest_walk::TruncatedGoal(point[0], point[1]);
    Post(static_cast<int>(self.m_id), static_cast<int>(self.m_id), messages::MT_MOVE2POINT, goal.y, goal.x);
    return {};
}

const tables::DesireSlotDef* DesireSlot(const char* key)
{
    for (const auto& slot : game::GetWorldParams()->m_desireSlots)
        if (ascii::EqualsNoCase(slot.m_key, key)) return &slot;
    return nullptr;
}

// A need a mod added, by key (WorldParams::m_guestNeeds); -1 when none.
int GuestNeed(const char* key)
{
    const auto& needs = game::GetWorldParams()->m_guestNeeds;
    for (size_t i = 0; i < needs.size(); ++i)
        if (ascii::EqualsNoCase(needs[i].m_key, key)) return static_cast<int>(i);
    return -1;
}

} // namespace

// What a desire key names: a desire slot (0..25), a need a mod added (kFirstGuestNeed + its index) or nothing (-1).
int DesireNumber(const char* key)
{
    if (!key) return -1;
    if (const tables::DesireSlotDef* slot = DesireSlot(key); slot && slot->m_id >= 0 && slot->m_id < 26) return slot->m_id;
    const int need = GuestNeed(key);
    return need < 0 || need >= tables::kMaxGuestNeeds ? -1 : tables::kFirstGuestNeed + need;
}

// The guest's desire or need; null for a need its type does not name (such a guest never wants it).
float* DesireField(object::Guest& guest, int number)
{
    if (number < tables::kFirstGuestNeed) return &guest.m_desires[number];
    const auto need = static_cast<size_t>(number - tables::kFirstGuestNeed);
    if (!guest.m_definition || need >= guest.m_definition->m_Needs.size() || !guest.m_definition->m_Needs[need].m_named) return nullptr;
    return &guest.m_needs[need];
}

int OpinionNumber(const char* key)
{
    constexpr const char* names[] = {"beauty", "crowding", "attractiveness", "price", "variety", "cleanliness", "safety"};
    static_assert(std::size(names) == tables::kGuestOpinions);
    if (key) {
        for (int i = 0; i < static_cast<int>(std::size(names)); ++i)
            if (ascii::EqualsNoCase(names[i], key)) return i;
    }
    return -1;
}

namespace {

enum class GuestField { Happiness, Desire, Opinion };

std::string ChangeGuests(Base& self, Registers& r, GuestField kind)
{
    if (std::string error = CheckRadius(Number(r.arg[0])); !error.empty()) return "Arg1: " + error;
    int number = -1;
    if (kind == GuestField::Desire) {
        number = DesireNumber(Text(r.arg[1]));
        if (number < 0) return std::string("Arg2 ") + kDesireKeyError;
    } else if (kind == GuestField::Opinion) {
        number = OpinionNumber(Text(r.arg[1]));
        if (number < 0) return std::string("Arg2 ") + kOpinionKeyError;
    }
    const bool named = kind != GuestField::Happiness;
    const double delta = Number(r.arg[named ? 2 : 1]);
    if (std::string error = CheckUnitDelta(delta); !error.empty()) return std::string(named ? "Arg3: " : "Arg2: ") + error;
    int32_t changed = 0;
    for (Base* object : Around(self, static_cast<int>(Number(r.arg[0])))) {
        if (object->m_type != object::ObjectType::Guest) continue;
        auto& guest = *static_cast<object::Guest*>(object);
        float* field = &guest.m_happiness;
        if (kind == GuestField::Desire) field = DesireField(guest, number);
        if (kind == GuestField::Opinion) field = &guest.m_opinion[number];
        if (!field) continue;
        *field = AddClamped(*field, static_cast<float>(delta));
        ++changed;
    }
    r.result = Int(changed);
    return {};
}

// One guest's desire or need (0 for a need its type does not name), as a number from 0 to 1.
std::string GetGuestDesire(Registers& r)
{
    Base* target = Find(Number(r.arg[0]));
    if (!target || target->m_type != object::ObjectType::Guest) return "Arg1 is not a guest";
    const int number = DesireNumber(Text(r.arg[1]));
    if (number < 0) return std::string("Arg2 ") + kDesireKeyError;
    const float* field = DesireField(*static_cast<object::Guest*>(target), number);
    const float value = field ? *field : 0.0f;
    r.result = {kTypeFloat, std::bit_cast<int32_t>(value)};
    return {};
}

// One guest's happiness or named opinion, like the world functions of the same names.
std::string GetGuestHappiness(Registers& r)
{
    Base* target = Find(Number(r.arg[0]));
    if (!target || target->m_type != object::ObjectType::Guest) return "Arg1 is not a guest";
    r.result = {kTypeFloat, std::bit_cast<int32_t>(static_cast<object::Guest*>(target)->m_happiness)};
    return {};
}

std::string GetGuestOpinion(Registers& r)
{
    Base* target = Find(Number(r.arg[0]));
    if (!target || target->m_type != object::ObjectType::Guest) return "Arg1 is not a guest";
    const int opinion = OpinionNumber(Text(r.arg[1]));
    if (opinion < 0) return std::string("Arg2 ") + kOpinionKeyError;
    r.result = {kTypeFloat, std::bit_cast<int32_t>(static_cast<object::Guest*>(target)->m_opinion[opinion])};
    return {};
}

// Income goes to the cash and to the day's income (as attractions); a cost to the cash and the day's costs, like the other finance lines.
std::string Pay(Registers& r, bool income)
{
    const double amount = Number(r.arg[0]);
    if (std::string error = CheckMoney(amount); !error.empty()) return "Arg1: " + error;
    auto* world = game::GetWorld();
    const float money = static_cast<float>(amount);
    if (income) {
        world->m_player->m_cash += money;
        world->m_incomeToday += money;
        world->m_attractIncomeToday += money;
    } else {
        world->m_player->m_cash -= money;
        world->m_costsToday += money;
    }
    return {};
}

// Only a guest type with a script of a mod can be created by a script.
const tables::GuestDef* ModGuestType(const char* key)
{
    for (const auto& row : game::GetWorldParams()->m_guests)
        if (ascii::EqualsNoCase(row.m_key, key) && (!row.m_Script.empty() || !row.m_extensions.empty())) return &row;
    return nullptr;
}

std::string Create(Base& self, Registers& r)
{
    const char* key = Text(r.arg[0]);
    if (!key || !ModGuestType(key)) return "Arg1 must be the key of a guest type with script or extend_script";
    const Base* at = &self;
    if (r.arg[1].type != 2 || r.arg[1].bits != 0) {
        at = Find(Number(r.arg[1]));
        if (!at) return "Arg2 is not an object";
    }
    int32_t id = -1;
    if (std::string error = CreateModGuest(key, ReachPoint(*at), id); !error.empty()) return error;
    r.result = Int(id);
    return {};
}

std::string Remove(Registers& r)
{
    Base* target = Find(Number(r.arg[0]));
    if (!target || target->m_type != object::ObjectType::Guest) return "Arg1 is not a guest";
    const auto* definition = static_cast<const object::Guest*>(target)->m_definition;
    // The same types Create accepts: a mod script or one that extends a pack guest.
    if (!definition || (definition->m_Script.empty() && definition->m_extensions.empty())) return "Arg1 is not an object of a mod type";
    Post(static_cast<int>(target->m_id), messages::kMessageReceiverWorld, messages::MT_KILLOBJECT, static_cast<int>(target->m_id), 0);
    return {};
}

std::string SendNearby(Base& self, Registers& r)
{
    if (std::string error = CheckRadius(Number(r.arg[0])); !error.empty()) return "Arg1: " + error;
    const double type = Number(r.arg[1]);
    if (!std::isfinite(type) || type < 0 || type > 100000) return "Arg2 must be a message (MT_...)";
    const int data = script_value::ToInt(r.arg[2].type, static_cast<uint32_t>(r.arg[2].bits));
    int32_t sent = 0;
    for (Base* object : Around(self, static_cast<int>(Number(r.arg[0])))) {
        Post(static_cast<int>(self.m_id), static_cast<int>(object->m_id), static_cast<int>(type), data, 0);
        ++sent;
    }
    r.result = Int(sent);
    return {};
}

// The object a mod parameter call names: -1 is the calling object itself.
Base* ParamTarget(Base& object, const script::ScriptValue& value)
{
    if (Number(value) == -1.0) return &object;
    return Find(Number(value));
}

// Arg2 is the mod id and Arg3 the parameter key.
std::string ParamNames(const Registers& r, std::string& mod, std::string& key)
{
    const char* modText = Text(r.arg[1]);
    if (!modText || !*modText) return "Arg2 must be the id of the mod that declares the parameter";
    const char* keyText = Text(r.arg[2]);
    if (!keyText || !*keyText) return "Arg3 must be the key of the parameter";
    mod = modText;
    key = keyText;
    return {};
}

std::string GetObjectParam(Base& object, Registers& r)
{
    const Base* target = ParamTarget(object, r.arg[0]);
    if (!target) return "Arg1 is not an object (-1 is the object itself)";
    std::string mod, key;
    if (std::string error = ParamNames(r, mod, key); !error.empty()) return error;
    const std::optional<int32_t> value = object_params::Get(*target, mod, key);
    if (!value) return "the mod \"" + mod + "\" declares no parameter \"" + key + "\" for that object";
    r.result = Int(*value);
    return {};
}

// A script changes its own object's parameters and, for staff, those of the home building.
std::string SetObjectParam(Base& object, Registers& r)
{
    Base* target = ParamTarget(object, r.arg[0]);
    if (!target) return "Arg1 is not an object (-1 is the object itself)";
    if (target != &object) {
        std::string_view kind, type;
        const bool isHome = object_params::KindAndType(object, kind, type) && kind == "staff" &&
                static_cast<int64_t>(static_cast<const object::Staff&>(object).m_HomeID) == static_cast<int64_t>(target->m_id);
        if (!isHome) return "Arg1 must be -1 (the object itself) or the home building of a staff member";
    }
    std::string mod, key;
    if (std::string error = ParamNames(r, mod, key); !error.empty()) return error;
    const double value = Number(r.arg[3]);
    if (!std::isfinite(value) || value != std::floor(value) || value < -2147483648.0 || value > 2147483647.0)
        return "Arg4 must be a whole number";
    if (const char* reason = object_params::Set(*target, mod, key, static_cast<int64_t>(value), false))
        return std::string("Arg4: ") + reason;
    return {};
}

std::string EndBuildingUse(Base& object)
{
    if (object.m_type != object::ObjectType::Guest) return "can only be called by a guest";
    if (!object::EndGuestBuildingUse(static_cast<object::Guest&>(object), false)) return "guest is not running a building guest_use_script";
    return {};
}

std::string EndGuestTakeover(Base& object)
{
    if (object.m_type != object::ObjectType::Guest) return "can only be called by a guest";
    if (!object::EndGuestScriptTakeover(static_cast<object::Guest&>(object), false))
        return "guest is not running an extend_script takeover";
    return {};
}

bool IsMovingObject(const Base& object)
{
    return object.m_type == object::ObjectType::Guest || object.m_type == object::ObjectType::Vehicle ||
            object.m_type == object::ObjectType::Shark ||
            (object.m_type >= object::ObjectType::Lifeguard && object.m_type <= object::ObjectType::SecurityGuard) ||
            object.m_type == object::ObjectType::CustomStaff;
}

std::string FollowObject(Base& object, Registers& r)
{
    if (!IsMovingObject(object)) return "can only be called by a moving object";
    const Base* target = Find(Number(r.arg[0]));
    if (!target) return "Arg1 is not an object";
    if (target == &object) return "Arg1 cannot be the caller itself";
    if (!IsMovingObject(*target)) return "Arg1 is not a moving object";
    const double distance = Number(r.arg[1]);
    if (std::string error = CheckFollowDistance(distance); !error.empty()) return "Arg2: " + error;
    Post(static_cast<int>(object.m_id), static_cast<int>(object.m_id), messages::MT_FOLLOWOBJECT, static_cast<int>(target->m_id),
            static_cast<int>(std::lround(distance)));
    return {};
}

std::string GroupLeader(Base& object, Registers& r)
{
    if (object.m_type != object::ObjectType::Guest) {
        r.result = Int(-1);
        return {};
    }
    r.result = Int(object::GroupLeaderId(static_cast<const object::Guest&>(object)));
    return {};
}

std::string GroupSize(Base& object, Registers& r)
{
    if (object.m_type != object::ObjectType::Guest) {
        r.result = Int(0);
        return {};
    }
    const auto& guest = static_cast<const object::Guest&>(object);
    r.result = Int(static_cast<int32_t>(object::GroupMembers(guest.m_groupId).size()));
    return {};
}

std::string GroupMember(Base& object, Registers& r)
{
    const double index = Number(r.arg[0]);
    if (!std::isfinite(index) || index < 0 || index != std::floor(index) || index > 2147483647.0)
        return "Arg1 must be a non-negative whole number";
    if (object.m_type != object::ObjectType::Guest) {
        r.result = Int(-1);
        return {};
    }
    const auto& guest = static_cast<const object::Guest&>(object);
    const auto members = object::GroupMembers(guest.m_groupId);
    const auto slot = static_cast<size_t>(index);
    r.result = Int(slot < members.size() ? static_cast<int32_t>(members[slot]->m_id) : -1);
    return {};
}

std::string SendToGroup(Base& object, Registers& r)
{
    const double type = Number(r.arg[0]);
    if (!std::isfinite(type) || type < 0 || type > 100000) return "Arg1 must be a message (MT_...)";
    const int data = script_value::ToInt(r.arg[1].type, static_cast<uint32_t>(r.arg[1].bits));
    const int flags = script_value::ToInt(r.arg[2].type, static_cast<uint32_t>(r.arg[2].bits));
    if (object.m_type != object::ObjectType::Guest) {
        r.result = Int(0);
        return {};
    }
    const auto& guest = static_cast<const object::Guest&>(object);
    int32_t sent = 0;
    for (object::Guest* member : object::GroupMembers(guest.m_groupId)) {
        if (member == &guest) continue;
        Post(static_cast<int>(object.m_id), static_cast<int>(member->m_id), static_cast<int>(type), data, flags);
        ++sent;
    }
    r.result = Int(sent);
    return {};
}

} // namespace

std::string CreateModGuest(const char* key, const float* point, int32_t& id)
{
    const tables::GuestDef* type = key ? ModGuestType(key) : nullptr;
    if (!type) return "Arg1 must be the key of a guest type with script or extend_script";
    // Both limits are counted from the guests in the resort, so they need no saved state and a reload counts the same.
    const int today = game::GetWorld()->m_gameDay;
    int sameType = 0, arrivedToday = 0;
    for (const Base* object : game::GetObjectManager()->m_guests) {
        const auto& guest = *static_cast<const object::Guest*>(object);
        if (!guest.m_definition || (guest.m_definition->m_Script.empty() && guest.m_createdByScript == 0)) continue;
        sameType += guest.m_definition->m_key == type->m_key;
        arrivedToday += guest.m_DayArrived == today;
    }
    if (arrivedToday >= kMaxCreatedPerDay)
        return "the limit of " + std::to_string(kMaxCreatedPerDay) + " mod objects created a day is reached";
    if (sameType >= kMaxObjectsPerType)
        return "the limit of " + std::to_string(kMaxObjectsPerType) + " objects of the type \"" + type->m_key + "\" is reached";
    object::GuestCreateParams params{};
    params.m_createdByScript = 1;
    std::strncpy(params.m_key, type->m_key.c_str(), sizeof(params.m_key) - 1);
    for (int i = 0; i < 3; ++i) params.m_pos[i] = point[i];
    Base* created = world::CreateObject(*game::GetWorld(), object::ObjectType::Guest, &params);
    id = created ? static_cast<int32_t>(created->m_id) : -1;
    return {};
}

bool IsIll(const object::Guest& guest)
{
    return guest.m_imIll || guest.m_foodIll > 0;
}

bool CureGuest(object::Guest& guest)
{
    if (guest.m_waitingForDeath || !IsIll(guest)) return false;
    guest.m_foodIll = 0;
    guest.m_imIll = 0;
    return true;
}

bool SoberGuest(object::Guest& guest, float amount)
{
    if (guest.m_waitingForDeath || !(guest.m_drunk > 0)) return false;
    guest.m_drunk = std::max(0.0f, guest.m_drunk - amount);
    return true;
}

namespace {

constexpr int kWorkRange = 1;
constexpr int kSecurityRange = 6;
using object::ObjectType;

bool IsNumeric(const script::ScriptValue& value)
{
    return value.type == 2 || value.type == kTypeFloat;
}

bool IsWholeInRange(const script::ScriptValue& value, double minimum, double maximum)
{
    if (!IsNumeric(value)) return false;
    const double number = Number(value);
    return number >= minimum && number <= maximum && std::floor(number) == number;
}

bool InWorkRange(const Base& caller, const Base& target, int radius)
{
    int from[2], to[2];
    TileOf(caller.m_WorldXYZ, from);
    TileOf(ReachPoint(target), to);
    return std::abs(from[0] - to[0]) <= radius && std::abs(from[1] - to[1]) <= radius;
}

bool IsFreeProp(const object::Prop& prop)
{
    return !prop.IsCleanerClaimed() && !prop.IsMechanicClaimed();
}

bool IsWorkableBuilding(const object::Building& building)
{
    return building.m_definition && IsFreeProp(building) && !object::building_api::HasBuildJob(&building) &&
            !object::building_api::HasDemolishJob(&building);
}

bool CanFine(object::Guest& guest, int severity)
{
    if (!severity || !object::GuestIsApproachable(guest)) return false;
    for (const Base* member :
            object::object_manager::GetListByClass(game::GetObjectManager(), static_cast<int>(ObjectType::SecurityGuard))) {
        const auto& guard = static_cast<const object::SecurityGuard&>(*member);
        if (!guard.m_waitingForDeath && guard.m_offenderId == static_cast<int32_t>(guest.m_id) &&
                staff::profession_receive::IsDealingWithOffender(guard))
            return false;
    }
    return true;
}

struct CleaningWork {
    void SetMoving(Base* target, bool value) { object::SetMovingFlag(*target, value); }
    void SetCalledCleaning(Base* target, bool value) { static_cast<object::Prop*>(target)->SetUrgentCleaningCalled(value); }
    void SetCleanerClaimed(Base* target, bool value) { static_cast<object::Prop*>(target)->SetCleanerClaimed(value); }
    void Post(messages::Message& message) { messages::message_facade::Post(messages::message_facade::Current(), &message); }
};

bool RemoveLitter(object::Scenery& litter)
{
    if (!IsFreeProp(litter) || litter.m_waitingForDeath) return false;
    CleaningWork work;
    staff::call::FinishLitterRemoval(litter, work);
    cleaning::cleaning_facade::RemoveJob(game::GetWorld()->m_cleaningManager, litter.m_id);
    return true;
}

bool CleanProp(Base& target)
{
    auto& prop = static_cast<object::Prop&>(target);
    if (!IsFreeProp(prop)) return false;
    CleaningWork work;
    if (target.m_type == ObjectType::Building) {
        auto& toilet = static_cast<object::Building&>(target);
        if (!IsWorkableBuilding(toilet) || toilet.m_VisitsSinceCleaned <= 0) return false;
        staff::call::FinishToiletCleaning(toilet);
        staff::call::ClearCleaningClaim(prop, work);
    } else {
        auto& bin = static_cast<object::Scenery&>(target);
        if (bin.m_NumItems <= 0 || bin.m_vandalised || bin.m_RepairState) return false;
        staff::call::ClearCleaningClaim(prop, work);
        bin.SetBinFill(0);
    }
    prop.m_calledCleaning = 0;
    cleaning::cleaning_facade::RemoveJob(game::GetWorld()->m_cleaningManager, target.m_id);
    return true;
}

std::string ReadWorkRadius(const script::ScriptValue& value, int maximum)
{
    if (IsWholeInRange(value, 0, maximum)) return {};
    return "Arg1 must be a whole radius from 0 to " + std::to_string(maximum) + " tiles";
}

bool WorkCandidate(Base& target, int32_t id)
{
    if (target.m_waitingForDeath) return false;
    switch (id) {
    case kFindNearestLitter:
    case kRemoveNearbyLitter:
        return target.m_type == ObjectType::Scenery && scenery_names::IsLitter(target.m_Name) &&
                IsFreeProp(static_cast<const object::Scenery&>(target));
    case kFindNearestBrokenBuilding: {
        const auto& building = static_cast<const object::Building&>(target);
        return IsWorkableBuilding(building) && building.m_RepairState >= 3;
    }
    default: {
        if (target.m_type != ObjectType::Guest) return false;
        auto& guest = static_cast<object::Guest&>(target);
        if (id == kFindNearestOffender) return CanFine(guest, staff::repsec::OffenceSeverity(guest.m_OffenceState));
        if (id == kFindNearestIllGuest || id == kCureGuests) return IsIll(guest);
        return guest.m_drunk > 0;
    }
    }
}

std::string WorkAround(Base& caller, int32_t id, Registers& r, bool search)
{
    if (std::string error = ReadWorkRadius(r.arg[0], id == kFindNearestOffender ? kSecurityRange : kMaxRadius); !error.empty())
        return error;
    if (!search) {
        if (std::string error = CheckWorkCount(r.arg[1], "Arg2"); !error.empty()) return error;
        if (id == kSoberGuests)
            if (std::string error = CheckSoberAmount(r.arg[2], "Arg3"); !error.empty()) return error;
    }
    const int radius = static_cast<int>(Number(r.arg[0]));
    auto* manager = game::GetObjectManager();
    const bool scenery = id == kFindNearestLitter || id == kRemoveNearbyLitter;
    auto candidates = scenery                  ? object::object_manager::GetListByClass(manager, static_cast<int>(ObjectType::Scenery))
            : id == kFindNearestBrokenBuilding ? manager->m_buildings
                                               : Around(caller, radius);
    std::erase_if(candidates, [&](Base* target) { return !InWorkRange(caller, *target, radius) || !WorkCandidate(*target, id); });
    if (search) {
        const auto best = std::min_element(candidates.begin(), candidates.end(), [&](const Base* a, const Base* b) {
            const double da = Distance2(caller, *a), db = Distance2(caller, *b);
            return da < db || (da == db && a->m_id < b->m_id);
        });
        r.result = Int(best == candidates.end() ? -1 : static_cast<int32_t>((*best)->m_id));
        return {};
    }
    std::sort(candidates.begin(), candidates.end(), [](const Base* a, const Base* b) { return a->m_id < b->m_id; });
    const auto limit = static_cast<size_t>(Number(r.arg[1]));
    int count = 0;
    for (size_t i = 0; i < std::min(candidates.size(), limit); ++i) {
        Base& target = *candidates[i];
        if (scenery)
            count += RemoveLitter(static_cast<object::Scenery&>(target));
        else if (id == kCureGuests)
            count += CureGuest(static_cast<object::Guest&>(target));
        else
            count += SoberGuest(static_cast<object::Guest&>(target), static_cast<float>(Number(r.arg[2])));
    }
    r.result = Int(count);
    return {};
}

} // namespace

std::string CheckWorkCount(const script::ScriptValue& value, const char* argument)
{
    if (IsWholeInRange(value, 1, kMaxWorkTargets)) return {};
    return std::string(argument) + " must be a whole target count from 1 to " + std::to_string(kMaxWorkTargets);
}

std::string CheckSoberAmount(const script::ScriptValue& value, const char* argument)
{
    const double amount = Number(value);
    if (IsNumeric(value) && amount > 0 && amount <= 1) return {};
    return std::string(argument) + " must be a reduction above 0 and at most 1";
}

std::string WorkOnTarget(const Base* caller, int32_t id, Registers& r)
{
    if (!IsWholeInRange(r.arg[0], 0, 2147483647.0)) return "Arg1 must be a whole object id";
    Base* target = Find(Number(r.arg[0]));
    const ObjectType expected = id == kEmptyBin                  ? ObjectType::Scenery
            : (id == kRepairBuilding || id == kCleanDirtyToilet) ? ObjectType::Building
                                                                 : ObjectType::Guest;
    if (!target || target->m_type != expected) {
        if (expected == ObjectType::Guest) return "Arg1 is not a guest";
        return expected == ObjectType::Building ? "Arg1 is not a building" : "Arg1 is not a bin";
    }
    if (id == kEmptyBin && !scenery_names::IsBin(target->m_Name)) return "Arg1 is not a bin";
    if (id == kCleanDirtyToilet) {
        const auto* definition = static_cast<object::Building*>(target)->m_definition;
        if (!definition || !definition->m_Traits.toilet) return "Arg1 is not a toilet";
    }
    if (id == kSoberGuest)
        if (std::string error = CheckSoberAmount(r.arg[1], "Arg2"); !error.empty()) return error;
    r.result = Int(0);
    if (target->m_waitingForDeath || (caller && !InWorkRange(*caller, *target, kWorkRange))) return {};
    switch (id) {
    case kCureGuest: r.result = Int(CureGuest(static_cast<object::Guest&>(*target))); break;
    case kSoberGuest: r.result = Int(SoberGuest(static_cast<object::Guest&>(*target), static_cast<float>(Number(r.arg[1])))); break;
    case kFineGuest: {
        auto& guest = static_cast<object::Guest&>(*target);
        const int severity = staff::repsec::OffenceSeverity(guest.m_OffenceState);
        if (!CanFine(guest, severity)) break;
        const auto* params = game::GetWorldParams();
        const int fine = world_params_queries::FindFineId(*params, severity == 1 ? "MINOR" : "SERIOUS");
        if (fine < 0) return "the catalog must define the fine for this offence";
        const float cost = world::world_params::GetFineRecord(game::GetWorldParams(), fine)->m_cost;
        guest.m_cash -= cost;
        guest.m_OffenceState = 0;
        object::BookFine(cost);
        r.result = Int(1);
        break;
    }
    case kRepairBuilding: {
        auto& building = static_cast<object::Building&>(*target);
        if (IsWorkableBuilding(building) && building.m_RepairState) {
            object::RestoreBuildingCondition(building);
            r.result = Int(1);
        }
        break;
    }
    case kCleanDirtyToilet:
    case kEmptyBin: r.result = Int(CleanProp(*target)); break;
    }
    return {};
}

std::string Call(Base& self, int32_t id, Registers& registers)
{
    switch (id) {
    case kFindNearestIllGuest:
    case kFindNearestDrunkGuest:
    case kFindNearestBrokenBuilding:
    case kFindNearestLitter:
    case kFindNearestOffender: return WorkAround(self, id, registers, true);
    case kCureGuests:
    case kSoberGuests:
    case kRemoveNearbyLitter: return WorkAround(self, id, registers, false);
    case kCureGuest:
    case kSoberGuest:
    case kFineGuest:
    case kRepairBuilding:
    case kCleanDirtyToilet:
    case kEmptyBin: return WorkOnTarget(std::addressof(self), id, registers);
    case kFindNearestBuilding: return FindNearest(self, registers, false);
    case kFindNearestCommodity: return FindNearest(self, registers, true);
    case kFindBusiestBuilding: return FindBusiestBuilding(registers);
    case kWalkToObject: return WalkToObject(self, registers);
    case kChangeGuestsHappiness: return ChangeGuests(self, registers, GuestField::Happiness);
    case kChangeGuestsDesire: return ChangeGuests(self, registers, GuestField::Desire);
    case kChangeGuestsOpinion: return ChangeGuests(self, registers, GuestField::Opinion);
    case kPayMoney: return Pay(registers, true);
    case kChargeMoney: return Pay(registers, false);
    case kCreateObject: return Create(self, registers);
    case kRemoveObject: return Remove(registers);
    case kSendToNearby: return SendNearby(self, registers);
    case kGetGuestDesire: return GetGuestDesire(registers);
    case kGetGuestHappiness: return GetGuestHappiness(registers);
    case kGetGuestOpinion: return GetGuestOpinion(registers);
    case kEndBuildingUse: return EndBuildingUse(self);
    case kEndGuestTakeover: return EndGuestTakeover(self);
    case kGetObjectParam: return GetObjectParam(self, registers);
    case kSetObjectParam: return SetObjectParam(self, registers);
    case kFollowObject: return FollowObject(self, registers);
    case kGroupLeader: return GroupLeader(self, registers);
    case kGroupSize: return GroupSize(self, registers);
    case kGroupMember: return GroupMember(self, registers);
    case kSendToGroup: return SendToGroup(self, registers);
    case kPlayEffect: return world_effects::StartOnObject(registers.arg[0], self, registers.arg[1], "Arg2");
    default: return "unknown function";
    }
}

} // namespace obl::mod_script
