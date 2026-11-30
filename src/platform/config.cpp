#include "core/char16.h"
#include "core/config.h"

#include "core/code_page.h"
#include "game/game/start_settings.h"
#include "game/ui/display_geometry.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/os.h"
#include "core/wide_path.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace obl::config {

namespace {

Settings g_settings;
std::filesystem::path g_path;

bool ReadBool(const std::filesystem::path& path, const char* section, const char* key, bool fallback)
{
    return ini::ReadInt(path, section, key, fallback ? 1 : 0) != 0;
}

} // namespace

void Load(const Text16& gameDirectory, bool createDefaults)
{
    const std::filesystem::path path = WidePath(gameDirectory) / game::start_settings::kFileName;
    g_path = path;
    std::error_code ec;
    if (createDefaults && !std::filesystem::exists(path, ec) && !ec && game::start_settings::CreateDefaultFile(path))
        OBL_LOG("config: created default openbeach.ini");

    g_settings.windowed = ReadBool(path, "Display", "Windowed", g_settings.windowed);
    g_settings.confineMouse = ReadBool(path, "Display", "ConfineMouse", g_settings.confineMouse);
    g_settings.maxFps = ini::ReadInt(path, "Display", "MaxFps", g_settings.maxFps);
    g_settings.vsync = ReadBool(path, "Display", "VSync", false);
    g_settings.profile = ReadBool(path, "Debug", "Profile", false);
    g_settings.profileHitchMs = ini::ReadInt(path, "Debug", "ProfileHitchMs", 0);
    g_settings.profileSummarySec = ini::ReadInt(path, "Debug", "ProfileSummarySec", 10);
    g_settings.profileTraceFrames = ini::ReadInt(path, "Debug", "ProfileTraceFrames", 0);
    if (const auto value = os::GetEnv("OBL_PROFILE")) g_settings.profile = *value == "1";
    g_settings.playIntroMovie = ReadBool(path, "Intro", "PlayMovie", g_settings.playIntroMovie);
    g_settings.mods = ini::ReadString(path, "Mods", "Active", "", 1024);
    g_settings.modDev = ReadBool(path, "Mods", "Dev", false);

    // Scripted test runs (OBL_SCRIPT) must be fast and start at the first frame: no intro movie, no frame cap. The
    // user's openbeach.ini stays untouched; environment variables can opt in to pacing and the movie.
    if (os::HasEnv("OBL_SCRIPT")) {
        if (const auto dev = os::GetEnv("OBL_TEST_MOD_DEV")) g_settings.modDev = *dev == "1";
        g_settings.maxFps = 0;
        g_settings.vsync = false;
        g_settings.playIntroMovie = false;
        OBL_LOG("config: script mode, MaxFps=0 VSync=0 PlayMovie=0 unless overridden");
    }
    if (const auto replay = os::GetEnv("OBL_HEADLESS"); replay && !replay->empty()) {
        g_settings.headless = true;
        g_settings.headlessScript = os::HasEnv("OBL_SCRIPT");
        if (!g_settings.headlessScript) {
            const std::u16string wide = code_page::Utf8ToUtf16(*replay);
            g_settings.headlessReplay.assign(wide.begin(), wide.end());
        }
        g_settings.maxFps = 0;
        g_settings.vsync = false;
        g_settings.playIntroMovie = false;
        OBL_LOG("config: headless mode (%s), MaxFps=0 VSync=0 PlayMovie=0", g_settings.headlessScript ? "script" : "replay");
    }
    std::string scaleText = ini::ReadString(path, "Display", "Scale", "1", 64);
    if (const auto scale = os::GetEnv("OBL_SCALE")) scaleText = scale->size() < 64 ? *scale : std::string();
    const std::u16string scaleWide = code_page::Utf8ToUtf16(scaleText);
    const Text16 scaleValue(scaleWide.begin(), scaleWide.end());
    g_settings.scale = 1.0;
    if (!ui::ParseScale(scaleValue.c_str(), &g_settings.scale)) OBL_LOG("config: invalid Scale, using 1");
    if (const auto value = os::GetEnv("OBL_WINDOWED")) g_settings.windowed = std::atoi(value->c_str()) != 0;
    if (const auto value = os::GetEnv("OBL_MAXFPS")) g_settings.maxFps = std::atoi(value->c_str());
    if (const auto value = os::GetEnv("OBL_VSYNC")) g_settings.vsync = std::atoi(value->c_str()) != 0;
    if (const auto value = os::GetEnv("OBL_PLAYMOVIE")) g_settings.playIntroMovie = std::atoi(value->c_str()) != 0;
    if (const auto value = os::GetEnv("OBL_CONFINEMOUSE")) g_settings.confineMouse = std::atoi(value->c_str()) != 0;
    OBL_LOG("config: Windowed=%d ConfineMouse=%d Scale=%g MaxFps=%d VSync=%d PlayMovie=%d", g_settings.windowed, g_settings.confineMouse,
            g_settings.scale, g_settings.maxFps, g_settings.vsync, g_settings.playIntroMovie);
}

const Settings& Get()
{
    return g_settings;
}

void SetWindowed(bool windowed)
{
    g_settings.windowed = windowed;
    // A scripted run leaves the player's file alone.
    if (g_path.empty() || os::HasEnv("OBL_SCRIPT")) return;
    if (!ini::WriteString(g_path, "Display", "Windowed", windowed ? "1" : "0")) OBL_LOG("config: could not store Windowed");
}

} // namespace obl::config
