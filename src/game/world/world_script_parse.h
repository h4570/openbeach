#pragma once

#include "game/world/world_script_types.h"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace obl::world_script_parse {

struct NamedId {
    int id;
    std::string name;
};
struct Vocabulary {
    std::vector<NamedId> messages, functions, values, beers, modifiers;
};
struct Memory {
    void* (*allocate)(size_t);
    void (*release)(void*);
};
// Beer names are resolved by the owner of WorldParams.
using BeerId = int (*)(const char*);
// The index of a disaster kind a mod added (tables::DisasterDef), or -1; also resolved by the owner of WorldParams.
using DisasterId = int (*)(const char*);
// Optional fields the source actually set (BoatEvent/Disaster/Weather leave others unset).
// This lets the oracle compare every explicit option even when its type ignores it.
struct ParseDetails {
    std::unordered_map<const void*, uint32_t> optionalFields;
};
// Legacy value prefixes an operand used. `Random<n>` and `RandDWORD<n>` resolve to kinds the interpreter cannot read, so they
// never draw; the start-up check and `--check-mods` name RandomInt for mod world scripts that use them.
struct ParseWarnings {
    bool random = false;
    bool randDword = false;
};
class ParseError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Appends to a constructed WorldScript. Text is decoded XOR-FF data, with `size`
// readable bytes. No globals or game heap; all owned blocks use Memory.
// On failure every allocation from this invocation is rolled back.
// When `validateModifiers` is false (start-up check before WorldParams loads), unknown Weather desire modifiers are skipped and an
// unknown Disaster kind is taken for a mod kind.
void Parse(world_script::WorldScript& script, const char* text, size_t size, const Vocabulary& vocabulary, const Memory& memory,
        BeerId beerId, ParseDetails* details = nullptr, bool validateModifiers = true, DisasterId disasterId = nullptr,
        ParseWarnings* warnings = nullptr);
void Destroy(world_script::WorldScript& script, const Memory& memory);

// Checks that a parsed mod world script has STATE_WORLD_STARTUP and makes no refused scenario-outcome calls
// (Function UnlockNextScenario, ShowMenu ScenarioWon/GameWon/ScenarioLost). False with `error` naming the refused call.
bool ValidateModWorldScript(const world_script::WorldScript& script, std::string& error);
// Checks a mod scenario's own world script: allows UnlockNextScenario and ShowMenu ScenarioWon/ScenarioLost, refuses ShowMenu GameWon.
bool ValidateModScenarioScript(const world_script::WorldScript& script, std::string& error);

// Lifecycle contracts of construct and destruct.
// Construct writes every field but the parse cursor and the parsed list; the parser's If stack (a game global)
// is the caller's. Destruct releases the ten state names, then the states from the last one down, each OnEntry/OnExit/OnUpdate list and
// then the handlers from the last one down (OnReceipt, OnSend), calling `release` exactly where the deletes happen,
// null owned pointers included. It leaves names and counters dangling. It also frees OnSend lists (a handler destructor without
// that step never terminates on a non-empty one).
void Construct(world_script::WorldScript& script);
void Destruct(world_script::WorldScript& script, const Memory& memory);
// Semantic comparison: ignores unset words, compares owned data by value.
std::string Diff(const world_script::WorldScript& a, const world_script::WorldScript& b, const ParseDetails* bDetails = nullptr);
struct ListStats {
    int nodes = 0;
    int opcodes[26] = {};
};
ListStats Count(const world_script::WorldScript& script);

} // namespace obl::world_script_parse
