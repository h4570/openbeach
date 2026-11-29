// Behavior of the small helpers the state headers define (no size or offset contracts: saves are field-wise).
#include "game/map/grid_state.h"
#include "game/game/game.h"
#include "game/map/grid_cell.h"
#include "game/messages/message_state.h"
#include "game/objects/object_moving.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_base.h"
#include "game/objects/object_staff.h"
#include "game/tables/world_params_leaves.h"
#include "game/objects/object_building.h"
#include "game/objects/object_scenery.h"
#include "game/world/world_state.h"
#include "game/objects/script_types.h"
#include "game/world/world_script_types.h"
#include "unit_test.h"

#include <array>
#include <memory>

using namespace obl::world_data;
using enum obl::messages::MessageType;
using obl::messages::kMessageTypeCount;

using obl::map::Grid;

namespace {
struct ProbeState : obl::game::GameState {
    ProbeState() : GameState("Probe") {}
    int Update() override { return 0; }
    void Enter() override {}
};
} // namespace

OBL_TEST_CASE("state_helpers.current_state_index")
{
    obl::game::Game game{};
    for (auto& state : game.m_states) state = std::make_unique<ProbeState>();
    OBL_CHECK_EQ(obl::game::CurrentStateIndex(game), -1);
    game.m_currentState = game.m_states[static_cast<int>(obl::game::GameStateId::LoadGame)].get();
    OBL_CHECK_EQ(obl::game::CurrentStateIndex(game), 5);
}

OBL_TEST_CASE("state_helpers.message_type_count")
{
    OBL_CHECK_EQ(kMessageTypeCount, MT_LEAVE_BUILDING + 1);
}

OBL_TEST_CASE("state_helpers.grid_cells_and_areas")
{
    // Cell lookup wraps both coordinates modulo the dimensions, like the grid's tile-index and tile-object-list lookups.
    Grid grid{};
    grid.m_width = 3;
    grid.m_height = 2;
    grid.m_cells.resize(6);
    auto& cells = grid.m_cells;
    OBL_CHECK_EQ(grid.NumCells(), 6u);
    OBL_CHECK_EQ(grid.TileIndex(2, 1), 5u);
    OBL_CHECK_EQ(grid.TileIndex(3, 2), 0u);
    OBL_CHECK_EQ(grid.TileIndex(4, 3), 4u);
    OBL_CHECK(&grid.Cell(1, 1) == &cells[4]);

    // AreaAt answers null for an index out of range.
    std::vector<obl::map::Area> areas(3);
    OBL_CHECK(Grid::AreaAt(areas, 2) == &areas[2]);
    OBL_CHECK(Grid::AreaAt(areas, 3) == nullptr);
    OBL_CHECK(Grid::AreaAt(areas, -1) == nullptr);
}

namespace {
struct TrackingState : obl::game::GameState {
    std::vector<std::string>* log;
    explicit TrackingState(std::vector<std::string>* log) : GameState("Track"), log(log) {}
    ~TrackingState() override { log->push_back("state"); }
    int Update() override { return 0; }
    void Enter() override {}
};

std::vector<std::string>* g_teardownLog = nullptr;
const obl::game::Game* g_teardownGame = nullptr;
bool g_memberVisibleDuringDeleter = true;

template<class T, const char* Name, obl::game::Member<T> obl::game::Game::* Field> void RecordTeardown(T*)
{
    if (g_teardownGame && (g_teardownGame->*Field).get() == nullptr) g_memberVisibleDuringDeleter = false;
    g_teardownLog->push_back(Name);
}

inline constexpr char kNameSettings[] = "settings";
inline constexpr char kNameTextTable[] = "textTable";
inline constexpr char kNameGuiManager[] = "guiManager";
inline constexpr char kNameSound[] = "sound";
inline constexpr char kNameLoopSounds[] = "loopSounds";
inline constexpr char kNameDebugFont[] = "debugFont";
inline constexpr char kNameCursor[] = "cursor";
inline constexpr char kNameInput[] = "input";
inline constexpr char kNameRenderer[] = "renderer";
inline constexpr char kNameSpriteBank[] = "spriteBank";
} // namespace

OBL_TEST_CASE("state_helpers.game_destructor_order")
{
    // ~Game() must release subsystems in dependency order (in particular states and GUI before sprite bank) even when
    // process exit destroys Context::game directly without calling game::Destruct (e.g. FatalError -> std::exit).
    std::vector<std::string> log;
    g_teardownLog = &log;
    g_memberVisibleDuringDeleter = true;
    int tokens[10]{};
    {
        obl::game::Game game{};
        g_teardownGame = &game;
        game.m_settings = obl::game::Member<obl::game::Settings>(reinterpret_cast<obl::game::Settings*>(&tokens[0]),
                {&RecordTeardown<obl::game::Settings, kNameSettings, &obl::game::Game::m_settings>});
        game.m_textTable = obl::game::Member<obl::text::Table>(reinterpret_cast<obl::text::Table*>(&tokens[1]),
                {&RecordTeardown<obl::text::Table, kNameTextTable, &obl::game::Game::m_textTable>});
        game.m_states[0] = std::make_unique<TrackingState>(&log);
        game.m_guiManager = obl::game::Member<obl::ui::GuiManager>(reinterpret_cast<obl::ui::GuiManager*>(&tokens[2]),
                {&RecordTeardown<obl::ui::GuiManager, kNameGuiManager, &obl::game::Game::m_guiManager>});
        game.m_sound = obl::game::Member<obl::audio::Sound>(reinterpret_cast<obl::audio::Sound*>(&tokens[3]),
                {&RecordTeardown<obl::audio::Sound, kNameSound, &obl::game::Game::m_sound>});
        game.m_loopSounds = obl::game::Member<obl::audio::LoopSounds>(reinterpret_cast<obl::audio::LoopSounds*>(&tokens[4]),
                {&RecordTeardown<obl::audio::LoopSounds, kNameLoopSounds, &obl::game::Game::m_loopSounds>});
        game.m_debugFont = obl::game::Member<void>(&tokens[5], {&RecordTeardown<void, kNameDebugFont, &obl::game::Game::m_debugFont>});
        game.m_cursor = obl::game::Member<obl::ui::SoftwareCursor>(reinterpret_cast<obl::ui::SoftwareCursor*>(&tokens[6]),
                {&RecordTeardown<obl::ui::SoftwareCursor, kNameCursor, &obl::game::Game::m_cursor>});
        game.m_input = obl::game::Member<obl::ui::Input>(
                reinterpret_cast<obl::ui::Input*>(&tokens[7]), {&RecordTeardown<obl::ui::Input, kNameInput, &obl::game::Game::m_input>});
        game.m_renderer = obl::game::Member<obl::ui::Renderer>(reinterpret_cast<obl::ui::Renderer*>(&tokens[8]),
                {&RecordTeardown<obl::ui::Renderer, kNameRenderer, &obl::game::Game::m_renderer>});
        game.m_spriteBank = obl::game::Member<obl::ui::SpriteBank>(reinterpret_cast<obl::ui::SpriteBank*>(&tokens[9]),
                {&RecordTeardown<obl::ui::SpriteBank, kNameSpriteBank, &obl::game::Game::m_spriteBank>});
    }
    g_teardownGame = nullptr;
    g_teardownLog = nullptr;

    const std::vector<std::string> expected = {"settings", "textTable", "state", "guiManager", "sound", "loopSounds", "debugFont", "cursor",
            "input", "renderer", "spriteBank"};
    OBL_CHECK(g_memberVisibleDuringDeleter);
    OBL_CHECK(log == expected);
}
