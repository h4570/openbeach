#include "game/mods/presentation_scripts_internal.h"

#include "game/ui/music_player.h"
#include "game/ui/sound_api.h"
#include "game/ui/sound_types.h"
#include "game/world/world_script_effects.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obl::mods::presentation_internal {
namespace {

class GameMusicControl final : public MusicControl {
public:
    std::optional<MusicState> Current() const override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!playlist || !playlist->sound || !playlist->sound->enabled || playlist->tracks.empty() || playlist->current < 0 ||
                static_cast<std::size_t>(playlist->current) >= playlist->tracks.size())
            return std::nullopt;
        const audio::PlaylistTrack* track = playlist->tracks[static_cast<std::size_t>(playlist->current)];
        if (!track || !track->file) return std::nullopt;
        MusicMode mode = MusicMode::Auto;
        if (player->manual != 0) {
            if (playlist->modeFilter == 0)
                mode = MusicMode::Day;
            else if (playlist->modeFilter == 1)
                mode = MusicMode::Night;
            else
                mode = player->night == 0 ? MusicMode::Day : MusicMode::Night;
        }
        return MusicState{track->file, playlist->playing != 0 && playlist->sound->IsStreamActive() != 0, mode};
    }

    std::vector<MusicTrack> Tracks() const override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!playlist) return {};
        std::vector<MusicTrack> tracks;
        tracks.reserve(playlist->tracks.size());
        for (const audio::PlaylistTrack* track : playlist->tracks) {
            if (!track || !track->file) continue;
            tracks.push_back({track->file, track->night == 0 ? MusicMode::Day : MusicMode::Night});
        }
        return tracks;
    }

    void Next() override { Step(1); }
    void Previous() override { Step(-1); }

    void Play(std::string_view name) override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!Current() || !playlist) return;
        for (std::size_t i = 0; i < playlist->tracks.size(); ++i) {
            const audio::PlaylistTrack* track = playlist->tracks[i];
            if (track && track->file && name == track->file) {
                playlist->SetCurrentIndex(static_cast<int>(i));
                playlist->PlayCurrent(0);
                return;
            }
        }
    }

    void SetMode(MusicMode mode) override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!Current() || !playlist) return;

        int filter = 2;
        if (mode == MusicMode::Auto) {
            player->manual = 0;
            filter = player->night == 0 ? 0 : 1;
        } else {
            player->manual = 1;
            player->night = mode == MusicMode::Night ? 1 : 0;
            filter = mode == MusicMode::Night ? 1 : 0;
        }
        playlist->modeFilter = filter;
        if (filter == 2 || playlist->tracks[static_cast<std::size_t>(playlist->current)]->night == filter) return;

        int target = -1;
        for (std::size_t i = 0; i < playlist->tracks.size(); ++i) {
            if (playlist->tracks[i] && playlist->tracks[i]->night == filter) {
                target = static_cast<int>(i);
                break;
            }
        }
        if (target < 0) {
            if (playlist->playing != 0) playlist->StopStream();
            return;
        }
        const bool wasPlaying = playlist->playing != 0;
        playlist->SetCurrentIndex(target);
        if (wasPlaying) playlist->PlayCurrent(0);
    }

private:
    void Step(int direction)
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!Current() || !playlist) return;
        const bool wasPlaying = playlist->playing != 0;
        if (direction > 0)
            playlist->AdvanceTrack();
        else
            playlist->PreviousTrack();
        if (!wasPlaying) playlist->PlayCurrent(0);
    }
};

// The pack's sample bank layers the active mods' sounds/ over the pack's (sample_mixer.cpp), so a name resolves the same files the
// rest of the game plays. Without an audio device PlaySample is a no-op, but the bank still answers Has and validation holds.
class GameSoundControl final : public SoundControl {
public:
    bool Has(std::string_view name) const override
    {
        audio::Sound* sound = audio::CurrentSound();
        return sound && sound->HasSample(std::string(name).c_str()) != 0;
    }

    void Play(std::string_view name) override
    {
        if (audio::Sound* sound = audio::CurrentSound(); sound) sound->Play(std::string(name).c_str(), 1, 0.0f);
    }
};

} // namespace

MusicControl* GameMusicControlInstance()
{
    static GameMusicControl control;
    return &control;
}

SoundControl* GameSoundControlInstance()
{
    static GameSoundControl control;
    return &control;
}

void RegisterMusicControl()
{
    world_script_effects::SetMusicControl(GameMusicControlInstance());
}

void UnregisterMusicControl()
{
    world_script_effects::SetMusicControl(nullptr);
}

} // namespace obl::mods::presentation_internal
