#pragma once

#include "game/game/game.h"
#include "game/game/game_core.h"
#include "game/game/progress_file.h"
#include "game/world/scenario_load.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

namespace obl::game_logic {

template<class Env> scenario_load::Campaign Campaign(Env& env)
{
    scenario_load::Campaign campaign;
    env.LoadCampaign(campaign);
    return campaign;
}

template<class Env> void ResetProgress(game::Game& game, Env& env)
{
    const scenario_load::Campaign campaign = Campaign(env);
    game.m_scenarioProgress.Reset(campaign.initiallyAvailable, campaign.alwaysAvailable);
    game.m_selectedScenario = {};
}

// progress.json first; sp.bin only seeds a user who has no progress.json yet (the next save rewrites it).
// A file that does not parse resets the progress.
template<class Env> void LoadProgress(game::Game& game, Env& env)
{
    ResetProgress(game, env);
    std::string text;
    if (env.ReadFile(progress_file::kFileName, text)) {
        if (!game.m_scenarioProgress.FromJson(text)) ResetProgress(game, env);
    } else if (env.ReadFile(progress_file::kSeedFileName, text)) {
        if (!game.m_scenarioProgress.FromSeedFile(text)) ResetProgress(game, env);
    }
    const auto campaign = Campaign(env);
    // A pack update can add an always-available island to a slot that saved progress had locked.
    game.m_scenarioProgress.ApplyAlwaysAvailable(campaign.alwaysAvailable);
    const auto count = static_cast<int32_t>(campaign.campaign.size());
    game::SelectMenuSlot(game, game.m_scenarioProgress.SelectAfterLoad(game.m_sandbox != 0, count));
}

template<class Env> void SaveProgress(const game::Game& game, Env& env)
{
    env.WriteFile(progress_file::kFileName, game.m_scenarioProgress.ToJson());
}

template<class Env> void CompleteScenario(game::Game& game, Env& env)
{
    const auto count = static_cast<int32_t>(Campaign(env).campaign.size());
    if (const auto* entry = game.m_scenarioRegistry.Find(game.m_selectedScenario); entry && !entry->IsSandbox()) {
        game.m_scenarioProgress.Complete(game.m_scenarioRegistry, game.m_selectedScenario, count);
        if (const auto* set = game.m_scenarioRegistry.FindSet(entry->setIndex)) {
            if constexpr (requires { env.CommitSetVars(game.m_scenarioProgress, set->id); })
                env.CommitSetVars(game.m_scenarioProgress, set->id);
        }
    }
    SaveProgress(game, env);
}

template<class Env> void SetSandbox(game::Game& game, uint8_t sandbox, Env& env)
{
    game.m_sandbox = sandbox;
    LoadProgress(game, env);
}

// Variable env (Game::GetVariable):
//   auto& Settings()                         scroll, sea, lighting and outline options
//   bool StaffSelected()                     the GUI context's staff slot is set
//   size_t Selected(const char* list)        selected rows of the named list box (0 without a selection)
//   int FirstSelected(const char* list)      the first selected row, after resetting the list's selection cursor
//   std::optional<int> GameSpeed()           the World's speed level, none between two worlds
//   int PlaylistManual()                     the music player's mode
//   void Unrecognized(const char* name)           a fatal error in the game
// Returns the decimal value the GUI shows, none for an unknown name or a playlist mode that is never written.
template<class Env> std::optional<int> GetVariable(const game::Game& game, const char* name, Env& env)
{
    auto& settings = env.Settings();
    if (!std::strcmp(name, "GAME_NUDGE")) return settings.m_nudgeScroll;
    if (!std::strcmp(name, "GAME_SEA")) return settings.m_seaEffects;
    if (!std::strcmp(name, "GAME_LIGHTS")) return settings.m_lightEffects;
    if (!std::strcmp(name, "GAME_KEYLINES")) return settings.m_keyline;
    if (!std::strcmp(name, "STAFF_MAKEALL_STATE") || !std::strcmp(name, "STAFF_DISMISS_STATE")) return env.StaffSelected() ? 1 : 0;
    if (!std::strcmp(name, "LOADSAVE_LOAD_STATE") || !std::strcmp(name, "LOADSAVE_LOADDELETE_STATE"))
        return env.Selected("LoadListBox") == 1 && !game.m_saveSlots.empty();
    if (!std::strcmp(name, "LOADSAVE_SAVE_STATE")) return env.Selected("SaveListBox") == 1;
    if (!std::strcmp(name, "LOADSAVE_SAVEDELETE_STATE")) {
        // Row 0 of the save list is the "new save" entry, which cannot be deleted.
        const size_t count = env.Selected("SaveListBox");
        int value = count == 1 && !game.m_saveSlots.empty();
        if (count && env.FirstSelected("SaveListBox") == 0) value = 0;
        return value;
    }
    if (!std::strcmp(name, "GAME_SCENARIO_SELECT")) return game::SelectedMenuSlot(game);
    if (!std::strncmp(name, "GAME_SCENARIO_SELECT_STATUS_", 28)) {
        // A slot the registry does not know is not selectable.
        const auto ref = game.m_scenarioRegistry.FindByMenuSlot(std::atoi(name + 28), game::SelectionKind(game));
        return ref && game.m_scenarioProgress.IsSelectable(game.m_scenarioRegistry, *ref, game.m_sandbox != 0);
    }
    // The GUI can query the speed after unloading the old world, before loading the next one.
    if (!std::strcmp(name, "GAME_GAME_SPEED")) return env.GameSpeed().value_or(0);
    if (!std::strncmp(name, "GAME_GAME_SPEED_STATUS_", 23)) return 1;
    if (!std::strcmp(name, "PLAYLIST_MODE")) {
        const int manual = env.PlaylistManual();
        if (manual != 0 && manual != 1) return std::nullopt;
        return manual == 0;
    }
    if (!std::strncmp(name, "PLAYLIST_MODE_STATUS_", 21)) return 1;
    env.Unrecognized(name);
    return std::nullopt;
}

// Variable env (the set-variable step): Settings() as above, plus
//   void SetSeaEffects(uint8_t) / SetKeyline(uint8_t)   the renderer's and the object manager's copy
//   void SetGameSpeed(int)                             a world command
//   void PlaylistCommand(int)                          8 manual, 9 shuffle
//   void Unrecognized(const char* name)
template<class Env> void SetVariable(game::Game& game, const char* name, int input, Env& env)
{
    auto& settings = env.Settings();
    if (!std::strcmp(name, "GAME_NUDGE"))
        settings.m_nudgeScroll = input != 0;
    else if (!std::strcmp(name, "GAME_SEA")) {
        settings.m_seaEffects = input != 0;
        env.SetSeaEffects(static_cast<uint8_t>(input != 0));
    } else if (!std::strcmp(name, "GAME_LIGHTS"))
        settings.m_lightEffects = input != 0;
    else if (!std::strcmp(name, "GAME_KEYLINES")) {
        settings.m_keyline = input != 0;
        env.SetKeyline(static_cast<uint8_t>(input != 0));
    } else if (!std::strcmp(name, "GAME_SCENARIO_SELECT"))
        game::SelectMenuSlot(game, input);
    else if (!std::strcmp(name, "GAME_GAME_SPEED"))
        env.SetGameSpeed(input);
    else if (!std::strcmp(name, "PLAYLIST_MODE"))
        env.PlaylistCommand(input == 0 ? 9 : 8);
    else
        env.Unrecognized(name);
}

} // namespace obl::game_logic
