#include "game/ui/playlist_services.h"
#include "game/game/settings_store.h"

#include "game/ui/sound_types.h"
#include "game/ui/playlist_scan.h"
#include "game/ui/sound_api.h"
#include "core/call_counter.h"
#include "core/os.h"
#include "core/pack_path.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

// Folder scan of the music playlist: finds the playable tracks of the soundtrack folder and keeps the saved playlist
// in step with the settings.
namespace obl::platform {
namespace {

using audio::Playlist;
using audio::PlaylistTrack;
using playlist::SavedTrack;
using Items = PlaylistTrack**;

// `call-report ui.playlist-scan` and `ui.playlist-sync` count the operations.
test::CallCounter g_scanCalls("ui.playlist-scan");
test::CallCounter g_syncCalls("ui.playlist-sync");

Items ItemsOf(Playlist* list)
{
    return list->tracks.data();
}
int CountOf(const Playlist* list)
{
    return static_cast<int>(list->tracks.size());
}

Playlist* PlaylistOf(audio::MusicPlayer* player)
{
    return player->playlist;
}

// The file system and the playlist as `playlist::ScanFolder` sees them.
struct Env {
    Playlist* list;

    std::vector<std::string> List(const std::string& directory, const std::string& extension) const
    {
        // FindFirstFileA(directory + "*" + extension) in NTFS order: os::ListDirectory sorts the same way.
        std::vector<std::string> names;
        for (const os::DirectoryEntry& entry : os::ListDirectory(directory))
            if (os::MatchesPattern(entry.name, "", extension.c_str())) names.push_back(entry.name);
        return names;
    }
    bool Contains(const std::string& directory, const std::string& file) const
    {
        return list->Contains(directory.c_str(), file.c_str()) != 0;
    }
    void Add(const std::string& directory, const std::string& file, int night, int lengthMs) const
    {
        list->AddTrack(directory.c_str(), file.c_str(), night, lengthMs);
    }
};

std::vector<SavedTrack> ReadTracks(Playlist* list)
{
    std::vector<SavedTrack> tracks;
    for (int i = 0; i < CountOf(list); ++i) {
        const PlaylistTrack* track = ItemsOf(list)[i];
        tracks.push_back({track->file ? track->file : "", track->directory ? track->directory : "", track->night, track->lengthMs});
    }
    return tracks;
}

// The end of the scan and of every list edit.
void SyncToSettings(audio::MusicPlayer* player)
{
    auto& saved = game::settings_store::Current().m_playList;
    saved = playlist::KeepMissingModTracks(saved, ReadTracks(PlaylistOf(player)));
}

void Scan(audio::MusicPlayer* player, bool rescan)
{
    game::Settings& settings = game::settings_store::Current();
    Env env{PlaylistOf(player)};
    const auto names = media_pack::NewModTrackNames(env.list->m_modMusic);
    if (!names.empty()) {
        if (!settings.m_playListPresent) settings.m_playList.clear();
        playlist::AddModTracks(settings.m_playList, names);
        settings.m_playListPresent = 1;
    }
    playlist::ScanFolder(env, settings.m_playListPresent != 0, settings.m_playList, rescan, names);
    SyncToSettings(player);
}

} // namespace

void ScanMusicFolder(audio::MusicPlayer* player, bool rescan)
{
    g_scanCalls.Count();
    player->playlist->m_modMusic = media_pack::ListModMusic(pack_path::Selected());
    Scan(player, rescan);
}

void SyncPlaylistToSettings(audio::MusicPlayer* player)
{
    g_syncCalls.Count();
    SyncToSettings(player);
}

void MarkModTrackRemoved(std::string_view file)
{
    playlist::MarkModTrackRemoved(game::settings_store::Current().m_playList, file);
}

void RefreshModPlaylist(audio::MusicPlayer* player)
{
    if (!player || !player->playlist) return;
    Playlist* list = player->playlist;
    auto music = media_pack::ListModMusic(pack_path::Selected());
    if (music == list->m_modMusic) return;
    list->m_modMusic = std::move(music);

    const bool playing = list->playing != 0;
    const bool paused = playing && list->sound->IsStreamStopped();
    std::string file;
    std::string directory;
    if (!list->tracks.empty()) {
        const PlaylistTrack* current = list->tracks[list->current];
        file = current->file;
        directory = current->directory;
    }
    if (playing) list->StopStream();
    list->Clear();
    list->SetCurrentIndex(0);
    player->lastIndex = -1;
    Scan(player, false);

    const auto current = std::ranges::find_if(
            list->tracks, [&](const PlaylistTrack* track) { return file == track->file && directory == track->directory; });
    if (current != list->tracks.end()) {
        list->SetCurrentIndex(static_cast<int>(current - list->tracks.begin()));
        if (playing) list->PlayCurrent(0);
    } else if (playing) {
        list->RestartTimeOfDay();
    }
    if (paused && list->playing) list->TogglePause();
    if (player->panelVisible && player->list) {
        player->RebuildList(1);
        player->EnableTrackButtons();
    }
}

} // namespace obl::platform
