#include "game/game/startup_tables.h"
#include "flow.h"
#include "game/game/game_api.h"

#include "game/world/world_control.h"
#include "assertions.h"
#include "building_events.h"
#include "platform/test_tools/crash.h"
#include "core/log.h"
#include "test_util.h"
#include "world_state.h"
#include "game/world/world_script.h"
#include "game/world/world_script_api.h"
#include "game/world/world_script_host.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace obl::test {
namespace {

constexpr uint32_t kDefaultTimeoutMs = 60000;

// game_api::Update frames in a row with the gameplay state active, a world and no save waiting to be loaded.
int g_gameplayFrames;
int g_lastScenarioBoot;

bool g_awaiting;
uint32_t g_awaitStart;
unsigned long long g_awaitFrame0;
double g_awaitTarget;

std::string Join(const std::vector<std::string>& args, size_t count)
{
    std::string text;
    for (size_t i = 0; i < count && i < args.size(); ++i) text += (i ? " " : "") + args[i];
    return text;
}

double ArgNumber(const std::vector<std::string>& args, size_t i, double fallback)
{
    return i < args.size() ? std::atof(args[i].c_str()) : fallback;
}

// Hours since day 0, 00:00, so conditions survive midnight.
bool AbsoluteHours(double& out)
{
    world_data::World* world = World();
    if (!world) return false;
    out = world->m_gameDay * 24.0 + world->m_gameDayTime;
    return true;
}

struct Condition {
    bool known = true;
    size_t words = 1; // arguments used by the condition; the optional timeout follows
    bool met = false;
};

Condition Evaluate(const std::vector<std::string>& args, bool first)
{
    Condition c;
    const std::string& name = args[0];
    if (name == "gameplay") {
        c.met = g_gameplayFrames >= 1;
    } else if (name == "world-loaded") {
        // A few settled frames: a loaded save finishes inside game_api::Update (ui::save_panel::LoadPendingSave ->
        // WorldTestState::FinishLoad), but the first updates still rebuild the GUI and the path grid.
        c.met = g_gameplayFrames >= 3;
    } else if (name == "frames") {
        c.words = 2;
        c.met = Frames() - g_awaitFrame0 >= static_cast<unsigned long long>(ArgNumber(args, 1, 1));
    } else if (name == "hour" || name == "hours") {
        c.words = 2;
        double now;
        if (AbsoluteHours(now)) {
            if (first) {
                double value = ArgNumber(args, 1, 0);
                if (name == "hours") {
                    g_awaitTarget = now + value;
                } else {
                    // Next time the clock reads the hour (today's if it has not passed yet).
                    double dayStart = now - std::fmod(now, 24.0);
                    g_awaitTarget = dayStart + value;
                    if (g_awaitTarget < now) g_awaitTarget += 24;
                }
            }
            c.met = now >= g_awaitTarget;
        }
    } else if (args.size() >= 3 && (args[1] == ">=" || args[1] == "<=" || args[1] == "==" || args[1] == ">" || args[1] == "<")) {
        // await <probe|report key> <op> <value>
        c.words = 3;
        double actual;
        if (ReadValue(name, actual)) {
            double value = ArgNumber(args, 2, 0);
            const std::string& op = args[1];
            c.met = op == ">="   ? actual >= value
                    : op == "<=" ? actual <= value
                    : op == "==" ? actual == value
                    : op == ">"  ? actual > value
                                 : actual < value;
        }
    } else {
        c.known = false;
    }
    return c;
}

} // namespace

void OnFrame()
{
    CountFrame();
    WatchdogBeat();
    bool gameplay = GameStateIndex() == 0 && World() && Game()->m_loadSlot == -1;
    g_gameplayFrames = gameplay ? g_gameplayFrames + 1 : 0;
}

void ResetFlow()
{
    g_gameplayFrames = 0;
    g_lastScenarioBoot = 0;
    g_awaiting = false;
}

void NotifyWorldReloading()
{
    g_gameplayFrames = 0;
    ResetWorldStateCommands();
}

AwaitResult StepAwait(const std::vector<std::string>& args, uint32_t now)
{
    if (args.empty()) {
        OBL_LOG("autotest: FAILED await (missing condition)");
        return AwaitResult::Failed;
    }
    bool first = !g_awaiting;
    if (first) {
        g_awaiting = true;
        g_awaitStart = now;
        g_awaitFrame0 = Frames();
    }
    Condition c = Evaluate(args, first);
    std::string label = Join(args, c.words);
    if (!c.known) {
        g_awaiting = false;
        OBL_LOG("autotest: FAILED await %s (unrecognized condition)", label.c_str());
        return AwaitResult::Failed;
    }
    if (c.met) {
        g_awaiting = false;
        OBL_LOG("autotest: await %s met after %lu ms, %llu frames", label.c_str(), now - g_awaitStart, Frames() - g_awaitFrame0);
        return AwaitResult::Done;
    }
    uint32_t timeout = static_cast<uint32_t>(ArgNumber(args, c.words, kDefaultTimeoutMs));
    if (now - g_awaitStart >= timeout) {
        g_awaiting = false;
        OBL_LOG("autotest: FAILED await %s (timeout after %lu ms, %llu frames)", label.c_str(), now - g_awaitStart,
                Frames() - g_awaitFrame0);
        return AwaitResult::Failed;
    }
    return AwaitResult::Waiting;
}

void BootNewGame(game::Game& game, bool sandbox, int island)
{
    NotifyWorldReloading();
    // The sandbox button / the island screen: sandbox flag (also reloads the scenario progress), selected
    // scenario in Game::m_selectedScenario (by menu slot, 0-based), then the start button's game_api::SetNextState(5 = LoadGame), which
    // enters WorldTest after 0.1 s. game_api::SetSandboxMode and game_api::SetNextState take their arguments the same way
    // (both checked by the state tests); the state switch itself happens at the top of game_api::Update.
    game::game_api::SetSandboxMode(sandbox);
    game::SelectMenuSlot(game, island - 1);
    game::game_api::SetNextState(static_cast<int>(game::GameStateId::LoadGame));
}

void BootNewGame(game::Game& game, scenario_load::ScenarioRef scenario)
{
    const auto& entry = game.m_scenarioRegistry.Get(scenario);
    NotifyWorldReloading();
    game::game_api::SetSandboxMode(entry.IsSandbox());
    game.m_selectedScenario = scenario;
    game::game_api::SetNextState(static_cast<int>(game::GameStateId::LoadGame));
}

int LastScenarioBoot()
{
    return g_lastScenarioBoot;
}

// boot-gameplay                      sandbox, island 1 (what the menu's "piaskownica" + "graj" does)
// boot-gameplay <slot>|last          load SaveGames/save<slot>.dat
// boot-gameplay sandbox|scenario [n] new game on island / scenario n (1-based)
// next-state <0..6>                  game_api::SetNextState (0 WorldTest, 1 MainMenu, 2 Intro, 3 ExitGame, 4 ResetGame, 5 LoadGame, 6 GameWon)
// speed <factor>                     game speed multiplier (the game uses 1, 2 or 8)
// speed-level <0..2>                 the game's own speed switch (world::SetGameSpeedLevel: table -> the world's speed field)
// speed-table                        log g_GameSpeedTable
// world-script-change <state>        the scenario script's `ChangeState <state>;` (MT_STATECHANGE, delivered by the next update); logs
//                                    `state=` (the index, negative when nothing was posted). STATE_WORLD_AFTERGAME without a pause is
//                                    where a won scenario continues after ScenarioWon's "Continue", with no day limit left.
// mod-world-script-report <mod>/<file>  a mod world script's state index, flags and Var0..Var7 (`state= flags= var0=` ...)
bool ExecuteFlowCommand(const std::string& name, const std::vector<std::string>& args)
{
    if (name == "boot-gameplay") {
        game::Game* game = Game();
        if (!game) {
            OBL_LOG("autotest: FAILED boot-gameplay (no game object)");
            return true;
        }
        g_lastScenarioBoot = 0;
        if (!args.empty() && args[0] != "sandbox" && args[0] != "scenario") {
            LoadSaveSlot(args[0]);
            return true;
        }
        bool sandbox = args.empty() || args[0] == "sandbox";
        // A named mod scenario boots by its start name; a number keeps the menu-slot boot (and its replay recording).
        if (args.size() >= 2 && args[1].find_first_not_of("0123456789") != std::string::npos) {
            if (const auto ref = game->m_scenarioRegistry.FindByStartName(args[1]); !ref) {
                OBL_LOG("autotest: FAILED boot-gameplay (unrecognized scenario %s)", args[1].c_str());
                return true;
            } else {
                const auto& entry = game->m_scenarioRegistry.Get(*ref);
                if (!entry.IsSandbox() && entry.menuSlot >= 0) g_lastScenarioBoot = entry.menuSlot + 1;
                BootNewGame(*game, *ref);
                OBL_LOG("autotest: boot-gameplay %s id=%s", entry.IsSandbox() ? "sandbox" : "scenario", entry.id.c_str());
                return true;
            }
        }
        int island = static_cast<int>(ArgNumber(args, 1, 1));
        if (!sandbox) g_lastScenarioBoot = island;
        BootNewGame(*game, sandbox, island);
        OBL_LOG("autotest: boot-gameplay %s island=%d", sandbox ? "sandbox" : "scenario", island);
    } else if (name == "next-state") {
        game::Game* game = Game();
        const int id = static_cast<int>(ArgNumber(args, 0, -1));
        if (!game || args.size() != 1 || id < 0 || id >= static_cast<int>(game::GameStateId::Count)) {
            OBL_LOG("autotest: FAILED next-state (needs a game and one state index 0..6)");
            return true;
        }
        game::game_api::SetNextState(id);
        OBL_LOG("autotest: next-state %d", id);
    } else if (name == "world-script-change") {
        world_data::World* world = World();
        if (!world || args.size() != 1) {
            OBL_LOG("autotest: FAILED world-script-change (needs a world and one state name)");
            return true;
        }
        const int32_t state = world::ChangeWorldScriptState(*world, args[0].c_str());
        OBL_LOG("autotest: %s world-script-change %s state=%d", state >= 0 ? "PASS" : "FAILED", args[0].c_str(), state);
    } else if (name == "mod-world-script-report") {
        world_data::World* world = World();
        const world_script::ModWorldScript* found = nullptr;
        for (size_t i = 0; world && world->m_worldScriptHost && args.size() == 1 && i < world->m_worldScriptHost->ModWorldScriptCount();
                ++i) {
            const world_script::ModWorldScript& mod = world->m_worldScriptHost->ModWorldScriptAt(i);
            if (mod.modId + "/" + mod.scriptName == args[0]) found = &mod;
        }
        if (!found || !found->script) {
            OBL_LOG("autotest: FAILED mod-world-script-report (needs a world and one active <mod>/<file>.wsc)");
            return true;
        }
        const int32_t* v = found->scriptVars;
        std::string extra;
        for (const auto& [varName, value] : found->namedVars) extra += " " + varName + "=" + std::to_string(value);
        OBL_LOG("autotest: mod-world-script-report %s state=%u flags=%d var0=%d var1=%d var2=%d var3=%d var4=%d var5=%d var6=%d var7=%d%s",
                args[0].c_str(), found->script->m_currentState, found->scriptFlags, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7],
                extra.c_str());
    } else if (name == "effects-report") {
        world_data::World* world = World();
        if (!world || !world->m_worldScriptHost || !args.empty()) {
            OBL_LOG("autotest: FAILED effects-report (needs a world and no arguments)");
            return true;
        }
        size_t kinds[3] = {};
        const auto& effects = world->m_worldScriptHost->Effects();
        for (const world_effects::Effect& effect : effects) ++kinds[static_cast<int>(effect.kind)];
        OBL_LOG("autotest: effects-report count=%zu sprites=%zu tints=%zu flashes=%zu", effects.size(), kinds[0], kinds[1], kinds[2]);
    } else if (name == "mod-var-report") {
        world_data::World* world = World();
        if (!world || !world->m_worldScriptHost || args.size() != 1) {
            OBL_LOG("autotest: FAILED mod-var-report (needs a world and one mod id)");
            return true;
        }
        std::string extra;
        const auto& shared = world->m_worldScriptHost->SharedModVars();
        if (const auto it = shared.find(args[0]); it != shared.end())
            for (const auto& [varName, value] : it->second) extra += " " + varName + "=" + std::to_string(value);
        OBL_LOG("autotest: mod-var-report %s count=%zu%s", args[0].c_str(), shared.count(args[0]) ? shared.at(args[0]).size() : size_t{0},
                extra.c_str());
    } else if (name == "set-var-report") {
        world_data::World* world = World();
        if (!world || !world->m_worldScriptHost || !args.empty()) {
            OBL_LOG("autotest: FAILED set-var-report (needs a world and no arguments)");
            return true;
        }
        std::string extra;
        const auto& vars = world->m_worldScriptHost->SetVars();
        for (const auto& [varName, value] : vars) extra += " " + varName + "=" + std::to_string(value);
        OBL_LOG("autotest: set-var-report set=%s count=%zu%s", world->m_worldScriptHost->ScenarioSetId().c_str(), vars.size(),
                extra.c_str());
    } else if (name == "mod-option-report") {
        // The world options this world runs with (`ModOption.<id>`), for one mod: `<id>=<value>` for each.
        world_data::World* world = World();
        if (!world || !world->m_worldScriptHost || args.size() != 1) {
            OBL_LOG("autotest: FAILED mod-option-report (needs a world and one mod id)");
            return true;
        }
        std::string extra;
        const auto& options = world->m_worldScriptHost->ModOptions();
        if (const auto it = options.find(args[0]); it != options.end())
            for (const auto& [optionId, value] : it->second) extra += " " + optionId + "=" + std::to_string(value);
        OBL_LOG("autotest: mod-option-report %s count=%zu%s", args[0].c_str(),
                options.count(args[0]) ? options.at(args[0]).size() : size_t{0}, extra.c_str());
    } else if (name == "mod-world-event") {
        world_data::World* world = World();
        const auto event = args.empty() ? std::nullopt : world_script_parse::FindWorldEvent(args[0]);
        if (!world || !event || args.size() > 4) {
            OBL_LOG("autotest: FAILED mod-world-event (needs a world and <EventName> [key] [objectId] [value])");
            return true;
        }
        world_script::WorldEventContext ctx;
        if (args.size() >= 2 && args[1] != "-") ctx.key = args[1];
        if (args.size() >= 3) ctx.objectId = static_cast<int32_t>(std::strtol(args[2].c_str(), nullptr, 10));
        if (args.size() >= 4) ctx.value = static_cast<int32_t>(std::strtol(args[3].c_str(), nullptr, 10));
        world::DispatchModWorldEvent(*world, *event, ctx);
        OBL_LOG("autotest: mod-world-event %s key=%s objectId=%d value=%d", args[0].c_str(), ctx.key.c_str(), ctx.objectId, ctx.value);
    } else if (name == "speed" || name == "speed-level" || name == "speed-table") {
        world_data::World* world = World();
        if (name == "speed-table") {
            // The source of these values (the game speed defaults) is not in the standalone host's image: its read-only data is zero there.
            auto table = game::GameSpeedTable();
            OBL_LOG("autotest: speed-table speedTable0=%g speedTable1=%g speedTable2=%g", table[0], table[1], table[2]);
        } else if (!world || args.size() != 1) {
            OBL_LOG("autotest: FAILED %s (needs a world and one argument)", name.c_str());
        } else if (name == "speed") {
            world::SetGameSpeedFactor(*world, static_cast<float>(std::atof(args[0].c_str())));
            OBL_LOG("autotest: speed speed=%g", world->m_gameSpeed);
        } else {
            int level = std::atoi(args[0].c_str());
            if (level < 0 || level > 2) { // the table has three entries
                OBL_LOG("autotest: FAILED speed-level %d (valid: 0..2)", level);
                return true;
            }
            world::SetGameSpeedLevel(*world, level);
            OBL_LOG("autotest: speed-level level=%d speed=%g", world->m_gameSpeedLevel, world->m_gameSpeed);
        }
    } else {
        return false;
    }
    return true;
}

} // namespace obl::test
