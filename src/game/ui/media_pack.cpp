#include "game/ui/media_pack.h"

#include "core/pack_path.h"
#include "game/game/settings_ini.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <utility>

namespace obl::media_pack {

std::string IntroPath(const std::filesystem::path& pack)
{
    return pack_path::Resolve(pack, "video/intro.mpg").generic_string();
}

std::vector<std::filesystem::path> ListModMusic(const std::filesystem::path& pack)
{
    std::map<std::filesystem::path, std::filesystem::path> files;
    // The last two layers (mod/ and pack) can replace existing tracks, but keep their existing discovery behavior.
    const auto layers = pack_path::Layers(pack);
    for (auto layer = layers.begin(); layer != layers.end() - 2; ++layer) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(*layer / "music", ec), end; !ec && it != end; it.increment(ec)) {
            const auto& path = it->path();
            std::error_code fileEc;
            if (path.extension() == ".mp3" && it->is_regular_file(fileEc)) files.try_emplace(path.filename(), path);
        }
    }
    std::vector<std::filesystem::path> paths;
    paths.reserve(files.size());
    for (auto& entry : files) paths.push_back(std::move(entry.second));
    return paths;
}

std::vector<std::string> NewModTrackNames(std::span<const std::filesystem::path> music)
{
    std::vector<std::string> names;
    for (const auto& path : music) {
        auto name = path.filename().string();
        // The playlist is stored as one filename per INI line.
        if (name.front() == ' ' || name.find_first_of("\t\r\n") != std::string::npos) continue;
        if (std::ranges::none_of(settings::kSoundtrack, [&](const auto& track) { return name == track.file; }))
            names.push_back(std::move(name));
    }
    std::ranges::sort(names);
    return names;
}

std::string TrackDirectory(const std::filesystem::path& pack, const char* directory, const char* file)
{
    if (std::strcmp(directory, kTrackDirectory) != 0 && directory != kModTrackDirectory) return directory;
    // generic_string keeps the `/` form of the logical name, so an unshadowed track gives the same text as before the layers.
    const auto resolved = pack_path::Resolve(pack, std::string("music/") + file);
    return resolved.parent_path().generic_string() + "/";
}

std::string TrackPath(const std::filesystem::path& pack, const char* directory, const char* file)
{
    return TrackDirectory(pack, directory, file) + file;
}

bool CheckReadable(const std::string& path, std::string& error)
{
    std::ifstream in(path, std::ios::binary);
    if (in) return true;
    error = path + ": cannot open (Import the game data again)";
    return false;
}

} // namespace obl::media_pack
