#pragma once

// The functions of mod world scripts (`Function <name>;` in a mod's scripts/world/*.wsc, docs/modding/reference/world-scripts.md): effects on the
// whole resort. A function takes its arguments from the registers Arg1..Arg4 and leaves its answer in Result, like the object functions
// (objects/mod_script_functions.h). The registers and the guest selection belong to one run of a script (a tick's OnUpdate, one event, one
// message): every run starts with them empty, so nothing is saved and a reload goes on the same. The simulation effects use the simulation's
// state and random numbers only; PlayMusic is a presentation hint. A call outside a limit or with a wrong argument stops the game with a message
// that names the script line (Call returns the text; the caller reports it).
#include "game/objects/script_types.h"
#include "game/world/world_script_types.h"

#include <cmath>
#include <cstdint>
#include <string>

namespace obl::world {
struct World;
}

namespace obl::mods {
class MusicControl;
}

namespace obl::world_script_effects {

// The guests the effect functions change: all of them, or the ones of one type, or the ones around a tile (SelectGuests, SelectGuestsAround).
struct GuestSelection {
    bool around = false;
    bool inWater = false; // only guests on a sea tile (SelectGuestsInWater)
    int x = 0, y = 0; // the tile
    int radius = 0; // tiles
    std::string type; // a guest type key, empty for every type
};

struct Registers {
    script::ScriptValue arg[4] = {{2, 0}, {2, 0}, {2, 0}, {2, 0}};
    script::ScriptValue result = {2, 0};
    GuestSelection guests;
};

// The limits a script cannot pass (the radius, money and creation limits are those of the object functions, objects/mod_script_functions.h).
constexpr int kMaxFinanceLines = 16; // different labels of PayMoney and ChargeMoney a mod script books in one day

// The game installs its presentation-only player; headless and hash-only hosts leave it unset.
void SetMusicControl(mods::MusicControl* music);

// The named variables of a mod script that hold the day's labelled money (never a name a script can write: a dot in a `ModVar` name makes it a
// shared variable, so the names of a script's own variables have none). `fin.day` is the game day they belong to, `fin.i.<label>` and `fin.c.<label>` the income and the cost in cents.
constexpr const char* kFinanceDayVar = "fin.day";
constexpr const char* kFinanceIncomePrefix = "fin.i.";
constexpr const char* kFinanceCostPrefix = "fin.c.";

// A chance for DamageBuildings, kept in 0..1.
inline std::string CheckChance(double chance)
{
    if (!std::isfinite(chance) || chance < 0 || chance > 1) return "the chance must be between 0 and 1";
    return {};
}

// Runs function `id` (world_script_parse::kSelectGuests ...) of `mod`'s script; the answer goes to registers.result. Returns "" or the error text.
std::string Call(world::World& world, world_script::ModWorldScript& mod, int id, Registers& registers);

// Advances pending mod bookings after the clock update and before building updates.
void UpdateShowBookings(world::World& world);

} // namespace obl::world_script_effects
