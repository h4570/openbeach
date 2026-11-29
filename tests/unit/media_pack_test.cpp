#include "unit_test.h"
#include "game/ui/media_pack.h"
#include "game/game/settings_ini.h"
#include "game/ui/playlist_scan.h"
#include "core/pack_path.h"
#include "temp_dir.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>

using namespace obl;

namespace {

void WriteFile(const std::filesystem::path& file)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << "media";
}

struct PlaylistScan {
    std::vector<playlist::SavedTrack> m_tracks;

    std::vector<std::string> List(const std::string&, const std::string&) const { return {}; }
    bool Contains(const std::string&, const std::string&) const { return false; }
    void Add(const std::string& directory, const std::string& file, int night, int lengthMs)
    {
        m_tracks.push_back({file, directory, night, lengthMs});
    }
};

struct ActiveModGuard {
    std::vector<std::string> m_previous = pack_path::ActiveMods();
    ~ActiveModGuard() { pack_path::SetActiveMods(std::move(m_previous)); }
};

} // namespace

OBL_TEST_CASE("media_pack.check_readable_names_missing_file")
{
    const obl::test::TempPath tmp("obl-media-pack");
    const std::string present = (tmp.path / "video" / "intro.mpg").string();
    const std::string missing = (tmp.path / "music" / "day1.mp3").string();
    WriteFile(present);

    std::string error;
    OBL_CHECK(media_pack::CheckReadable(present, error));
    OBL_CHECK(error.empty());

    // A missing file stops the game with its name and the step that writes it (the hint of the other pack loaders).
    OBL_CHECK(!media_pack::CheckReadable(missing, error));
    OBL_CHECK(error.find(missing) != std::string::npos);
    OBL_CHECK(error.find("cannot open") != std::string::npos);
    OBL_CHECK(error.find("Import the game data again") != std::string::npos);
}

OBL_TEST_CASE("media_pack.converted_track_opens_from_the_mod_layer_first")
{
    // The playlist and the night stream open the converted track through the layers: `mod/music/` shadows `packs/base/music/`.
    const obl::test::TempPath game("media-pack-layers");
    const auto pack = game.path / "packs" / "base";
    const auto mod = game.path / "mod";
    WriteFile(pack / "music" / "day1.mp3");
    WriteFile(pack / "music" / "day2.mp3");
    WriteFile(mod / "music" / "day2.mp3");

    // Only the pack has the file: the pack's directory, with the separator the playlist appends the name to.
    OBL_CHECK(media_pack::TrackDirectory(pack, media_pack::kTrackDirectory, "day1.mp3") == (pack / "music").generic_string() + "/");
    OBL_CHECK(media_pack::TrackPath(pack, media_pack::kTrackDirectory, "day1.mp3") == (pack / "music" / "day1.mp3").generic_string());
    // Both have the file: the mod layer's one.
    OBL_CHECK(media_pack::TrackPath(pack, media_pack::kTrackDirectory, "day2.mp3") == (mod / "music" / "day2.mp3").generic_string());
    // Neither has it: the pack's path, so the caller reports the converted file.
    OBL_CHECK(media_pack::TrackPath(pack, media_pack::kTrackDirectory, "night9.mp3") == (pack / "music" / "night9.mp3").generic_string());
    // Other directories (the user's own music folder) are not layered: directory + file as before.
    OBL_CHECK(media_pack::TrackDirectory(pack, "music\\", "day2.mp3") == "music\\");
    OBL_CHECK(media_pack::TrackPath(pack, "music\\", "day2.mp3") == "music\\day2.mp3");
}

OBL_TEST_CASE("media_pack.soundtrack_names_are_converted_content_keys")
{
    // obl-convert media names every track `music/<lowercase name>.mp3` (media_convert.cpp); the playlist must ask for those names.
    OBL_CHECK(std::string(media_pack::kTrackDirectory) == "packs/base/music/");
    for (const auto& track : settings::kSoundtrack) {
        const std::string file = track.file;
        std::string lower = file;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        OBL_CHECK(file == lower);
        OBL_CHECK(file.size() > 4 && file.substr(file.size() - 4) == ".mp3");
    }
}

OBL_TEST_CASE("media_pack.selected_pack_and_mod_supply_music_and_intro")
{
    const obl::test::TempPath game("media-selected-pack");
    const auto pack = game.path / "packs" / "l0";
    const auto base = game.path / "packs" / "base";
    const auto mod = game.path / "mod";
    WriteFile(base / "music" / "night1.mp3");
    WriteFile(base / "video" / "intro.mpg");
    WriteFile(pack / "music" / "night1.mp3");
    WriteFile(pack / "video" / "intro.mpg");
    OBL_CHECK(media_pack::TrackPath(pack, media_pack::kTrackDirectory, "night1.mp3") == (pack / "music/night1.mp3").generic_string());
    OBL_CHECK(media_pack::IntroPath(pack) == (pack / "video/intro.mpg").generic_string());
    WriteFile(mod / "music" / "night1.mp3");
    WriteFile(mod / "video" / "intro.mpg");
    OBL_CHECK(media_pack::TrackPath(pack, media_pack::kTrackDirectory, "night1.mp3") == (mod / "music/night1.mp3").generic_string());
    OBL_CHECK(media_pack::IntroPath(pack) == (mod / "video/intro.mpg").generic_string());
    std::filesystem::remove(pack / "video/intro.mpg");
    std::filesystem::remove(mod / "video/intro.mpg");
    OBL_CHECK(media_pack::IntroPath(pack) == (pack / "video/intro.mpg").generic_string());
}

OBL_TEST_CASE("media_pack.mod_tracks_follow_layers_and_keep_edits_across_toggles")
{
    const test::TempPath game("media-mod-playlist");
    const ActiveModGuard guard;
    const auto pack = game.path / "packs" / "l0";
    const auto first = game.path / "mods" / "first";
    const auto last = game.path / "mods" / "last";
    WriteFile(first / "music/day1.mp3");
    WriteFile(first / "music/boardwalk.mp3");
    WriteFile(first / "music/night-pier.mp3");
    WriteFile(last / "music/night-pier.mp3");
    WriteFile(last / "music/sub/hidden.mp3");
    WriteFile(last / "music/note.txt");
    std::filesystem::create_directories(last / "music/folder.mp3");
    WriteFile(game.path / "mod/music/override.mp3");
    WriteFile(pack / "music/pack-only.mp3");

    const auto scan = [&](std::vector<playlist::SavedTrack>& saved) {
        const auto names = media_pack::NewModTrackNames(media_pack::ListModMusic(pack));
        playlist::AddModTracks(saved, names);
        PlaylistScan env;
        playlist::ScanFolder(env, true, saved, false, names);
        return env.m_tracks;
    };

    pack_path::SetActiveMods({"first", "last"});
    std::vector<playlist::SavedTrack> saved = {{"local.mp3", playlist::kMusicDirectory}, {"night1.mp3", media_pack::kTrackDirectory, 1}};
    auto tracks = scan(saved);
    OBL_REQUIRE(tracks.size() == 4);
    OBL_CHECK(tracks[2].file == "boardwalk.mp3" && tracks[2].night == 0);
    OBL_CHECK(tracks[3].file == "night-pier.mp3" && tracks[3].night == 1);
    OBL_CHECK(media_pack::TrackPath(pack, tracks[2].directory.c_str(), tracks[2].file.c_str()) ==
            (first / "music/boardwalk.mp3").generic_string());
    OBL_CHECK(media_pack::TrackPath(pack, tracks[3].directory.c_str(), tracks[3].file.c_str()) ==
            (last / "music/night-pier.mp3").generic_string());

    pack_path::SetActiveMods({"first"});
    OBL_CHECK(media_pack::TrackPath(pack, tracks[3].directory.c_str(), tracks[3].file.c_str()) ==
            (first / "music/night-pier.mp3").generic_string());

    saved[3].night = 0;
    std::swap(saved[0], saved[3]);
    playlist::MarkModTrackRemoved(saved, "boardwalk.mp3");
    pack_path::SetActiveMods({});
    auto visible = scan(saved);
    OBL_REQUIRE(visible.size() == 2);
    OBL_CHECK(visible[0].file == "night1.mp3" && visible[1].file == "local.mp3");
    std::swap(visible[0], visible[1]);
    saved = playlist::KeepMissingModTracks(saved, visible);

    pack_path::SetActiveMods({"first"});
    tracks = scan(saved);
    OBL_REQUIRE(tracks.size() == 3);
    OBL_CHECK(tracks[0].file == "night-pier.mp3" && tracks[0].night == 0);
    OBL_CHECK(tracks[1].file == "local.mp3" && tracks[2].file == "night1.mp3");
}
