#pragma once

// The generic functions of the object scripts of mods (`Function <name>;` in a mod's scripts/object/*.obs, docs/modding/reference/object-scripts.md).
// A function takes its arguments from the registers Arg1..Arg4 and leaves its answer in Result. The registers belong to one run of a handler
// (OnEntry, OnUpdate, a message handler): every run starts with the registers zeroed, so nothing is saved and a reload goes on the same.
// The functions use the simulation's state and its random numbers only. A call outside a limit or with a wrong argument stops the game with a
// message that names the function and the script line (Call returns the text; the caller reports it).
#include "game/objects/script_types.h"

#include <cstdint>
#include <string>

namespace obl::object {
struct Base;
struct Guest;
} // namespace obl::object

namespace obl::mod_script {

// Registers, as script values. The numbers follow the engine's value table (script_program_api.cpp) and skip 0x110, the interpreter's "no value".
constexpr int32_t kArg1 = 280, kArg2 = 281, kArg3 = 282, kArg4 = 283, kResult = 284;
// Mod function IDs sit above the pack function IDs so the two ranges stay distinct.
constexpr int32_t kFirstFunction = 1000;
constexpr int32_t kFindNearestBuilding = 1000, kFindNearestCommodity = 1001, kWalkToObject = 1002, kChangeGuestsHappiness = 1003,
                  kChangeGuestsDesire = 1004, kPayMoney = 1005, kChargeMoney = 1006, kCreateObject = 1007, kRemoveObject = 1008,
                  kSendToNearby = 1009, kGetGuestDesire = 1010, kEndBuildingUse = 1011, kEndGuestTakeover = 1012, kGetObjectParam = 1013,
                  kSetObjectParam = 1014, kFollowObject = 1015, kGroupLeader = 1016, kGroupSize = 1017, kGroupMember = 1018,
                  kSendToGroup = 1019, kPlayEffect = 1020, kChangeGuestsOpinion = 1021, kFindBusiestBuilding = 1022,
                  kFindNearestIllGuest = 1023, kFindNearestDrunkGuest = 1024, kFindNearestBrokenBuilding = 1025, kFindNearestLitter = 1026,
                  kFindNearestOffender = 1027, kCureGuest = 1028, kSoberGuest = 1029, kRepairBuilding = 1030, kCleanDirtyToilet = 1031,
                  kEmptyBin = 1032, kFineGuest = 1033, kCureGuests = 1034, kSoberGuests = 1035, kRemoveNearbyLitter = 1036,
                  kGetGuestHappiness = 1037, kGetGuestOpinion = 1038, kLastFunction = kGetGuestOpinion;

// The limits a script cannot pass.
constexpr int kMaxRadius = 16; // tiles
constexpr int kMaxFollowDistance = 1024; // world units
constexpr double kMaxMoney = 10000.0; // one PayMoney or ChargeMoney call
constexpr int kMaxCreatedPerDay = 20; // objects of mod types that arrived today and are still in the resort
constexpr int kMaxObjectsPerType = 40; // objects of one mod type in the resort

inline bool IsRegister(int32_t key)
{
    return key >= kArg1 && key <= kResult;
}
inline bool IsFunction(int32_t id)
{
    return id >= kFirstFunction && id <= kLastFunction;
}

struct Registers {
    script::ScriptValue arg[4] = {{2, 0}, {2, 0}, {2, 0}, {2, 0}};
    script::ScriptValue result = {2, 0};

    script::ScriptValue Get(int32_t key) const { return key == kResult ? result : arg[key - kArg1]; }
    void Set(int32_t key, int32_t type, int32_t bits) { (key == kResult ? result : arg[key - kArg1]) = {type, bits}; }
};

// Pure checks shared by the functions (unit-tested). Each returns an empty string when the value is acceptable, else what is wrong.
std::string CheckRadius(double radius);
std::string CheckFollowDistance(double distance);
std::string CheckMoney(double amount);
std::string CheckUnitDelta(double delta);
// A happiness or desire after a change, kept in 0..1.
float AddClamped(float value, float delta);

// The desire or need a key names: a desire slot (0..25), a need a mod added (tables::kFirstGuestNeed + its index) or -1. Shared with the world
// scripts' guest effects (world/world_script_effects.cpp).
int DesireNumber(const char* key);
// The guest's field for a desire number; null for a need its type does not name (such a guest never wants it).
float* DesireField(object::Guest& guest, int number);
constexpr const char* kDesireKeyError = "must be the key of a desire (for example \"SNACKS\") or of a guest need";
// The seven resort opinions use the same keys as the guest catalog.
int OpinionNumber(const char* key);
constexpr const char* kOpinionKeyError = "must be an opinion key (for example \"crowding\")";
// Creates a guest of the mod guest type `key` (a type with `script` or `extend_script`) at the world point, under the limits above. Returns "" and the new
// id in `id`, or the text of the error (naming Arg1, the type, like the object function).
std::string CreateModGuest(const char* key, const float* point, int32_t& id);

constexpr int kMaxWorkTargets = 16;
bool IsIll(const object::Guest& guest);
bool CureGuest(object::Guest& guest);
bool SoberGuest(object::Guest& guest, float amount);
std::string CheckWorkCount(const script::ScriptValue& value, const char* argument);
std::string CheckSoberAmount(const script::ScriptValue& value, const char* argument);
// A world script can work on a named target anywhere in the resort.
std::string WorkOnTarget(const object::Base* caller, int32_t id, Registers& registers);

// Runs function `id` for `self`; the answer goes to registers.result. Returns "" or the error text.
std::string Call(object::Base& self, int32_t id, Registers& registers);

} // namespace obl::mod_script
