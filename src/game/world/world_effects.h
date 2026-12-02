#pragma once

#include <string>

namespace obl::object {
struct Base;
}
namespace obl::script {
struct ScriptValue;
}

// The effects scripts show in the world (world_effect.h): starting and ending them is part of the simulation, drawing them only reads it.
namespace obl::world_effects {

constexpr double kMaxMinutes = 7 * 24 * 60; // game minutes of one effect

// Each returns "" or what is wrong with the arguments, naming the register. `minutes` is the duration register.
std::string StartAtTile(
        const script::ScriptValue& sprite, int tileX, int tileY, const script::ScriptValue& minutes, const char* minutesName);
std::string StartOnObject(
        const script::ScriptValue& sprite, const object::Base& object, const script::ScriptValue& minutes, const char* minutesName);
std::string StartScreen(
        bool flash, const script::ScriptValue& color, const script::ScriptValue& strength, const script::ScriptValue& minutes);

// Once per world step: ends the effects whose time is up or whose object is gone.
void Update();

// Presentation: the sprites over the world's objects, and the screen colours over the finished world. Neither changes the world.
void DrawSprites();
void DrawScreen();

} // namespace obl::world_effects
