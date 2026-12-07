#include "game/ui/screen_backdrop.h"

#include "core/call_counter.h"
#include "core/log.h"
#include "core/png_read.h"
#include "game/game/game_accessors.h"
#include "game/ui/gui_containers.h"
#include "game/ui/gui_containers_types.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_types.h"

#include <fstream>
#include <iterator>
#include <memory>
#include <optional>

namespace obl::ui::screen_backdrop {
namespace {

std::string g_screen; // key of the screen the frame shows, empty for none
// The picture of the last screen asked for, null when no mod has one: files are only looked up when the screen or the mods change.
std::string g_loadedScreen;
std::vector<std::string> g_loadedMods;
std::unique_ptr<Picture> g_picture;
unsigned g_nextId;
// Front-end frames that dropped the screen of the frame before: a test expects none while one menu replaces another.
test::CallCounter g_lost("ScreenBackdropLost");

// The screen of the frame, empty for none. No value between two screens: a click marks the old dialog closing and adds the new
// one, which opens at the next GUI update, so the frame drawn in between has no open picture.
std::optional<std::string> TopScreen()
{
    const GuiManager* gui = game::GetGuiManager();
    if (!gui || !gui->m_dialogs) return std::string();
    bool keepCurrent = false;
    // Newest first, and the newest is drawn over the others. Opening and closing entries are not on the screen.
    for (const GuiManagerDialogNode* node = gui->m_dialogs->m_next; node != gui->m_dialogs; node = node->m_next) {
        const GuiManagerDialogEntry* entry = node->m_entry;
        const GuiDialogData* dialog = entry->m_dialog;
        if (dialog->m_x0 != 0 || dialog->m_y0 != 0 || dialog->m_x1 != kScreenWidth || dialog->m_y1 != kScreenHeight) continue;
        if (entry->m_state != 1) {
            keepCurrent = true;
            continue;
        }
        std::string key;
        gui_containers::ForEachChild(dialog->m_children, [&](const GuiWidget& widget) {
            if (widget.m_type != static_cast<int32_t>(GuiType::Tga) || widget.m_modHidden) return;
            // A base layout's picture always fills the screen (DrawTga); one a patch added only when its rectangle does.
            if (widget.m_modAdded && (widget.m_x0 > 0 || widget.m_y0 > 0 || widget.m_x1 < kScreenWidth || widget.m_y1 < kScreenHeight))
                return;
            key = ScreenKey(static_cast<const GuiTgaData&>(widget).m_name); // the last one is on top
        });
        if (!key.empty()) return key;
        // OpenBeach's own full-screen dialogs (ModsScreen, ExtraScenarios, WorldOptions) draw themselves without a Tga child.
        keepCurrent = true;
    }
    if (keepCurrent) return std::nullopt;
    return std::string();
}

std::vector<uint8_t> ReadAll(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A broken file leaves the screen without a backdrop: it is decoration, so the game goes on.
std::unique_ptr<Picture> Load(const ModFiles& files)
{
    png_read::Image image;
    std::string error;
    if (!png_read::Decode(ReadAll(files.picture), image, error) || image.bitDepth != 8 || image.channels == 2 || image.width > kMaxSide ||
            image.height > kMaxSide) {
        OBL_LOG("screen backdrop: %s not used: %s", files.picture.string().c_str(),
                error.empty() ? "needs an 8-bit indexed, gray, RGB or RGBA picture of at most 4096 pixels a side" : error.c_str());
        return nullptr;
    }
    auto picture = std::make_unique<Picture>();
    picture->width = image.width;
    picture->height = image.height;
    picture->frame = DefaultFrame(image.width, image.height);
    if (!files.descriptor.empty()) {
        const auto text = ReadAll(files.descriptor);
        if (!ParseFrame({reinterpret_cast<const char*>(text.data()), text.size()}, picture->frame, error))
            OBL_LOG("screen backdrop: %s ignored: %s", files.descriptor.string().c_str(), error.c_str());
    }
    const size_t count = static_cast<size_t>(image.width) * image.height;
    picture->rgba.resize(count * 4);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* in = image.bytes.data() + i * image.channels;
        uint8_t* out = picture->rgba.data() + i * 4;
        if (image.indexed) {
            const size_t at = static_cast<size_t>(in[0]) * 3;
            for (int k = 0; k < 3; ++k) out[k] = at + 2 < image.palette.size() ? image.palette[at + k] : 0;
        } else {
            for (int k = 0; k < 3; ++k) out[k] = in[image.channels == 1 ? 0 : k];
        }
        out[3] = image.channels == 4 ? in[3] : 255;
    }
    picture->id = ++g_nextId;
    OBL_LOG("screen backdrop: %s (%dx%d)", files.picture.string().c_str(), image.width, image.height);
    return picture;
}

} // namespace

void NoteRenderedFrame(bool inWorld)
{
    if (inWorld || pack_path::ActiveMods().empty()) {
        g_screen.clear();
        return;
    }
    auto screen = TopScreen();
    if (!screen) return; // the backdrop stays: dropping it for one frame flickers (the browser even resizes its canvas)
    if (screen->empty() && !g_screen.empty()) g_lost.Count();
    g_screen = std::move(*screen);
}

void NoteFullscreenPicture(const char* path)
{
    g_screen = pack_path::ActiveMods().empty() ? std::string() : ScreenKey(path);
}

const Picture* Current()
{
    if (g_screen.empty()) return nullptr;
    if (g_screen != g_loadedScreen || pack_path::ActiveMods() != g_loadedMods) {
        g_loadedScreen = g_screen;
        g_loadedMods = pack_path::ActiveMods();
        const auto files = FindModFiles(pack_path::GameDirectory(pack_path::Selected()), g_loadedMods, g_screen);
        g_picture = files ? Load(*files) : nullptr;
    }
    return g_picture.get();
}

} // namespace obl::ui::screen_backdrop
