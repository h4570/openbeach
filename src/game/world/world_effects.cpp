// The effects scripts show in the world (world_effects.h) over the game state.
#include "game/world/world_effects.h"

#include "core/ascii_case.h"
#include "game/game/game_accessors.h"
#include "game/game/game_api.h"
#include "game/map/grid_state.h"
#include "game/mods/overlay_draw.h"
#include "game/objects/object_base.h"
#include "game/objects/object_registry_api.h"
#include "game/objects/script_text.h"
#include "game/objects/script_value_convert.h"
#include "game/ui/renderer_types.h"
#include "game/ui/sprite.h"
#include "game/ui/sprite_bank.h"
#include "game/world/world_effect.h"
#include "game/world/world_script_host.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace obl::world_effects {
namespace {

using script::ScriptValue;

constexpr int32_t kTypeText = 1;
constexpr double kMinutesPerDay = 24 * 60;

double Number(const ScriptValue& value)
{
    return script_value::ToFloat(value.type, static_cast<uint32_t>(value.bits));
}

const char* Text(const ScriptValue& value)
{
    return value.type == kTypeText ? script::text::Of(value.bits) : nullptr;
}

double Now()
{
    const world::World& world = *game::GetWorld();
    return static_cast<double>(world.m_gameDay) * kMinutesPerDay + static_cast<double>(world.m_gameDayTime) * 60.0;
}

// The sprite's name as the bank spells it, or null: the bank would draw its dummy for an unknown name.
const char* SpriteName(const ScriptValue& value)
{
    const char* name = Text(value);
    const ui::SpriteBank* bank = ui::GetSpriteBank();
    if (!name || !bank) return nullptr;
    for (int i = 0; i < bank->m_spriteCount; ++i)
        if (ascii::EqualsNoCase(bank->m_sprites[i]->m_name, name)) return bank->m_sprites[i]->m_name;
    return nullptr;
}

std::string Add(Effect effect, const ScriptValue& minutes, const char* minutesName)
{
    const double duration = Number(minutes);
    if (!std::isfinite(duration) || duration <= 0 || duration > kMaxMinutes)
        return std::string(minutesName) + " must be a duration in game minutes, above 0 and up to " +
                std::to_string(static_cast<int>(kMaxMinutes));
    auto& effects = game::GetWorldScriptHost()->Effects();
    if (effects.size() >= static_cast<size_t>(kMaxEffects))
        return "the limit of " + std::to_string(kMaxEffects) + " running effects is reached";
    effect.start = Now();
    effect.end = effect.start + duration;
    effects.push_back(std::move(effect));
    return {};
}

bool ParseColor(const char* text, uint32_t& color)
{
    if (!text) return false;
    const std::string hex = text;
    if (hex.size() != 6 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
    color = static_cast<uint32_t>(std::strtoul(hex.c_str(), nullptr, 16));
    return true;
}

const std::vector<Effect>* Running()
{
    if (!game::GetWorld()) return nullptr;
    const auto* host = game::GetWorldScriptHost();
    return host && !host->Effects().empty() ? &host->Effects() : nullptr;
}

const object::Base* Followed(const Effect& effect)
{
    return object::object_manager::ObjectById(game::GetObjectManager(), static_cast<uint32_t>(effect.object));
}

} // namespace

std::string StartAtTile(const ScriptValue& sprite, int tileX, int tileY, const ScriptValue& minutes, const char* minutesName)
{
    const char* name = SpriteName(sprite);
    if (!name) return "Arg1 must be the name of a sprite of the pack";
    const grid_math::WorldPoint centre = game::GetGrid()->TileToWorldPoint(static_cast<uint32_t>(tileX), static_cast<uint32_t>(tileY), 1);
    Effect effect;
    effect.sprite = name;
    effect.position[0] = centre.x;
    effect.position[1] = centre.y;
    effect.position[2] = centre.z;
    return Add(std::move(effect), minutes, minutesName);
}

std::string StartOnObject(const ScriptValue& sprite, const object::Base& object, const ScriptValue& minutes, const char* minutesName)
{
    const char* name = SpriteName(sprite);
    if (!name) return "Arg1 must be the name of a sprite of the pack";
    Effect effect;
    effect.sprite = name;
    effect.object = static_cast<int32_t>(object.m_id);
    return Add(std::move(effect), minutes, minutesName);
}

std::string StartScreen(bool flash, const ScriptValue& color, const ScriptValue& strength, const ScriptValue& minutes)
{
    Effect effect;
    effect.kind = flash ? Effect::Kind::Flash : Effect::Kind::Tint;
    if (!ParseColor(Text(color), effect.color)) return "Arg1 must be a colour as text, six hex digits (\"RRGGBB\")";
    const double value = Number(strength);
    if (!std::isfinite(value) || value <= 0 || value > 1) return "Arg2 must be a strength above 0 and up to 1";
    effect.strength = static_cast<float>(value);
    return Add(std::move(effect), minutes, "Arg3");
}

void Update()
{
    auto* host = game::GetWorldScriptHost();
    if (!host || host->Effects().empty()) return;
    const double now = Now();
    std::erase_if(host->Effects(), [&](const Effect& effect) { return now >= effect.end || (effect.object >= 0 && !Followed(effect)); });
}

void DrawSprites()
{
    const auto* effects = Running();
    if (!effects) return;
    int32_t daySeconds = 0;
    game::game_parameters::GetInt(game::game_parameters::Current(), &daySeconds, "iDAY_LENGTH_IN_SECONDS");
    ui::SpriteBank* bank = ui::GetSpriteBank();
    const double now = Now();
    for (const Effect& effect : *effects) {
        if (effect.kind != Effect::Kind::Sprite) continue;
        float position[3] = {effect.position[0], effect.position[1], effect.position[2]};
        if (effect.object >= 0) {
            const object::Base* object = Followed(effect);
            if (!object) continue;
            for (int i = 0; i < 3; ++i) position[i] = object->m_WorldXYZ[i];
        }
        // An instance a frame: the animation's time follows from the game time alone, so a reload shows the same frame.
        ui::SpriteInstance* instance = bank->CreateInstance(effect.sprite.c_str());
        instance->DrawInWorld(position, static_cast<float>((now - effect.start) / kMinutesPerDay * daySeconds));
        bank->ReleaseInstance(instance);
    }
}

void DrawScreen()
{
    const auto* effects = Running();
    ui::Renderer* renderer = game::GetRenderer();
    if (!effects || !renderer) return;
    const double now = Now();
    for (const Effect& effect : *effects) {
        if (effect.kind == Effect::Kind::Sprite) continue;
        double strength = effect.strength;
        // A flash fades out over its time.
        if (effect.kind == Effect::Kind::Flash) strength *= std::clamp((effect.end - now) / (effect.end - effect.start), 0.0, 1.0);
        const auto alpha = static_cast<uint32_t>(std::lround(strength * 255.0));
        const std::array<mods::OverlayOp, 1> rect{{{.kind = mods::OverlayOp::Kind::Rect,
                .w = renderer->m_width,
                .h = renderer->m_height,
                .color = alpha << 24 | effect.color}}};
        mods::DrawOverlayOps(*renderer, rect);
    }
}

} // namespace obl::world_effects
