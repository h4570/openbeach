#pragma once

#include "game/ui/media_pack.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The folder scan of the music playlist (behind game::ScanMusicFolder): which tracks reach the playlist and in
// which order. The file system and the playlist itself stay with the caller (`Env`), so the walk is testable without a game. Shortcut (`.lnk`)
// files in the music folder are not followed: resolving them needs the Windows shell, and the portable host has none.
namespace obl::playlist {

// One entry of the saved playlist in the Settings object (`PlayListTrack<N>` ... `PlayListTime<N>`).
struct SavedTrack {
    std::string file;
    std::string directory;
    int night = 0;
    int lengthMs = -1;
    bool removed = false; // mod track explicitly deleted in the playlist panel
};

inline constexpr const char* kMusicDirectory = "music\\";
inline constexpr const char* kTrackExtension = ".mp3";

// A mod's logical track name survives changes to the physical layer supplying the file.
inline void AddModTracks(std::vector<SavedTrack>& saved, std::span<const std::string> names)
{
    std::set<std::string> known;
    for (const SavedTrack& track : saved)
        if (track.directory == media_pack::kModTrackDirectory || track.directory == media_pack::kTrackDirectory) known.insert(track.file);

    for (const std::string& name : names)
        if (known.insert(name).second)
            saved.push_back({name, std::string(media_pack::kModTrackDirectory), name.starts_with("night-") ? 1 : 0});
}

inline void MarkModTrackRemoved(std::vector<SavedTrack>& saved, std::string_view file)
{
    for (SavedTrack& track : saved)
        if (track.directory == media_pack::kModTrackDirectory && track.file == file) track.removed = true;
}

// Weave unavailable and deleted mod tracks back into their old slots so editing the visible list preserves both orders.
inline std::vector<SavedTrack> KeepMissingModTracks(const std::vector<SavedTrack>& saved, std::vector<SavedTrack> visible)
{
    if (std::ranges::none_of(saved, [](const SavedTrack& track) { return track.directory == media_pack::kModTrackDirectory; }))
        return visible;

    std::set<std::string> visibleModNames;
    for (const SavedTrack& track : visible)
        if (track.directory == media_pack::kModTrackDirectory) visibleModNames.insert(track.file);

    std::vector<SavedTrack> merged;
    auto next = visible.begin();
    for (const SavedTrack& track : saved) {
        if (track.directory == media_pack::kModTrackDirectory && !visibleModNames.contains(track.file))
            merged.push_back(track);
        else if (next != visible.end())
            merged.push_back(std::move(*next++));
    }
    std::move(next, visible.end(), std::back_inserter(merged));
    return merged;
}

// `Env` provides:
//   std::vector<std::string> List(dir, extension)      names matching `<dir>*<extension>` in the order of findfirst/findnext (files and directories)
//   bool Contains(dir, file) / Add(dir, file, night, lengthMs)   the playlist (Playlist::Contains / AddTrack)
template<class Env>
void ScanFolder(
        Env& env, bool hasSavedTracks, const std::vector<SavedTrack>& saved, bool rescan, std::span<const std::string> modNames = {})
{
    if (hasSavedTracks) {
        for (const SavedTrack& track : saved) {
            if (track.directory == media_pack::kModTrackDirectory) {
                if (!track.removed && std::ranges::binary_search(modNames, track.file))
                    env.Add(track.directory, track.file, track.night, -1); // A different layer may now supply the MP3.
            } else {
                env.Add(track.directory, track.file, track.night, track.lengthMs);
            }
        }
    }
    if (!rescan) return;

    for (const std::string& name : env.List(kMusicDirectory, kTrackExtension)) {
        if (name == "." || name == ".." || env.Contains(kMusicDirectory, name)) continue;
        env.Add(kMusicDirectory, name, 0, -1);
    }
}

} // namespace obl::playlist
