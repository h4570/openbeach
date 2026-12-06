#pragma once

#include "game/world/world_effect.h"
#include "game/world/world_script_types.h"

#include <bitset>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The scenario's script host (the world's script host field, g_WorldScriptHost) as a native class. It owns
// the object logics a scenario loads with `LoadScript <logic> <path>;` (by name, in load order) and the scenario script itself. The
// scripts' contents (their command lists on the game heap) are built and freed by the parsers behind an `Env`, so the order of the
// calls stays unit-tested without the game (tests/unit/world_script_host_test.cpp):
//   void SetHost(WorldScriptHost*)                       game::Context::worldScriptHost
//   void ResetObjectScript(ScriptProgram&) / LoadObject(ScriptProgram&, path) / ReleaseObjectScript(ScriptProgram&)
//   void ConstructWorld(WorldScript&) / uint32_t LoadWorld(WorldScript&, path, logicalPath) / DestroyWorld(WorldScript&)
// The former ten fixed slots were not bounds-checked; the vector has no limit.
namespace obl::world_script_host {

class WorldScriptHost {
public:
    // Binds the global.
    template<class Env> explicit WorldScriptHost(Env& env) { env.SetHost(this); }
    WorldScriptHost(const WorldScriptHost&) = delete;
    WorldScriptHost& operator=(const WorldScriptHost&) = delete;

    // Destroys the object logics in load order, then the scenario script and mod world scripts, then the global.
    template<class Env> void Destroy(Env& env)
    {
        for (Entry& entry : m_objectScripts) env.ReleaseObjectScript(*entry.script);
        m_objectScripts.clear();
        DropWorldScript(env);
        DropModWorldScripts(env);
        env.SetHost(nullptr);
    }

    // WorldScriptHost::LoadScript: replaces the scenario script; returns what the loader returns (the `.ble` size).
    template<class Env> uint32_t LoadScript(const char* path, const char* logicalPath, Env& env)
    {
        DropWorldScript(env);
        m_worldScript = std::make_unique<world_script::WorldScript>();
        env.ConstructWorld(*m_worldScript);
        return env.LoadWorld(*m_worldScript, path, logicalPath);
    }

    // WorldScriptHost::AddScriptProgram: one object logic under `name`, built and loaded from `path`.
    template<class Env> void AddScriptProgram(const char* name, const char* path, Env& env)
    {
        Entry& entry = m_objectScripts.emplace_back(Entry{name, std::make_unique<script::ScriptProgram>()});
        env.ResetObjectScript(*entry.script);
        env.LoadObject(*entry.script, path);
    }

    // WorldScriptHost::FindScriptProgram: the first logic of that name, or null.
    script::ScriptProgram* FindScriptProgram(const char* name) const
    {
        for (const Entry& entry : m_objectScripts)
            if (entry.name == name) return entry.script.get();
        return nullptr;
    }

    // Adds one mod world script (`scripts/world/<name>.wsc`) in load order, owned beside the scenario script.
    template<class Env> world_script::ModWorldScript& AddModWorldScript(std::string modId, std::string scriptName, Env& env)
    {
        world_script::ModWorldScript& entry = m_modWorldScripts.emplace_back();
        entry.modId = std::move(modId);
        entry.scriptName = std::move(scriptName);
        entry.script = std::make_unique<world_script::WorldScript>();
        env.ConstructWorld(*entry.script);
        return entry;
    }

    // The scenario script first, then the mod world scripts in load order, each as `run(script, mod, index)` (`mod` null for the
    // scenario's): the order of one tick's OnUpdate lists.
    template<class Callback> void ForEachWorldScript(Callback&& run)
    {
        if (m_worldScript) run(*m_worldScript, static_cast<world_script::ModWorldScript*>(nullptr), size_t{0});
        ForEachModWorldScript(run);
    }
    // Only the mod world scripts, in load order: world events, world messages after the scenario's handlers.
    template<class Callback> void ForEachModWorldScript(Callback&& run)
    {
        for (size_t i = 0; i < m_modWorldScripts.size(); ++i)
            if (m_modWorldScripts[i].script) run(*m_modWorldScripts[i].script, &m_modWorldScripts[i], i);
    }

    // The game's own entry points (world_script_host_game.cpp: the game's script parsers behind them, each counts its own
    // `world-script-host.*` counter). `Create` binds the game context's host, `Release` frees it and clears the binding.
    static WorldScriptHost* Create();
    static void Release(WorldScriptHost* host);
    uint32_t Load(const char* path, const char* logicalPath);
    // Also takes the world options of this start (mod_pack::StartWorldOptions).
    void LoadModScripts();
    void AddScript(const char* name, const char* path);
    script::ScriptProgram* Find(const char* name) const;
    // Returns the loaded script named `name`, or loads `data/script/object/<name>.lgc` on demand and caches it.
    script::ScriptProgram* FindOrLoad(const char* name);
    script::ScriptProgram* FindOrLoadExtension(const std::string& name, const std::string& mod);

    // What World::m_worldScript points at (null before the first LoadScript).
    world_script::WorldScript* WorldScript() const { return m_worldScript.get(); }
    bool HasEventHandlers(world_script::WorldEvent event) const { return m_events[static_cast<size_t>(event)]; }
    size_t ModWorldScriptCount() const { return m_modWorldScripts.size(); }
    world_script::ModWorldScript& ModWorldScriptAt(size_t i) { return m_modWorldScripts[i]; }
    const world_script::ModWorldScript& ModWorldScriptAt(size_t i) const { return m_modWorldScripts[i]; }
    // Shared mod variables (`ModVar.<modId>.<name>`), keyed by mod id then variable name.
    using SharedModVarMap = std::map<std::string, std::map<std::string, int32_t>>;
    int32_t GetSharedModVar(const std::string& modId, const std::string& name) const
    {
        const auto modIt = m_sharedModVars.find(modId);
        if (modIt == m_sharedModVars.end()) return 0;
        const auto varIt = modIt->second.find(name);
        return varIt == modIt->second.end() ? 0 : varIt->second;
    }
    void SetSharedModVar(const std::string& modId, const std::string& name, int32_t value) { m_sharedModVars[modId][name] = value; }
    const SharedModVarMap& SharedModVars() const { return m_sharedModVars; }
    SharedModVarMap& SharedModVars() { return m_sharedModVars; }

    // Scenario-set variables (`SetVar.<name>`), carried across a scenario set in progress.json and saves.
    // Empty when the scenario does not belong to a set or no variable has been written.
    using SetVarMap = std::map<std::string, int32_t>;
    const std::string& ScenarioSetId() const { return m_scenarioSetId; }
    void SetScenarioSetId(std::string setId) { m_scenarioSetId = std::move(setId); }
    int32_t GetSetVar(const std::string& name) const
    {
        const auto it = m_setVars.find(name);
        return it == m_setVars.end() ? 0 : it->second;
    }
    void SetSetVar(const std::string& name, int32_t value) { m_setVars[name] = value; }
    const SetVarMap& SetVars() const { return m_setVars; }
    SetVarMap& SetVars() { return m_setVars; }

    // The world options chosen at the new game (`ModOption.<id>`), mod id then option id; fixed for the life of the world and recorded in the
    // save header. Empty when no active world mod declares options.
    using ModOptionMap = std::map<std::string, std::map<std::string, int32_t>>;
    const ModOptionMap& ModOptions() const { return m_modOptions; }
    int32_t ModOption(const std::string& modId, const std::string& id) const
    {
        const auto modIt = m_modOptions.find(modId);
        if (modIt == m_modOptions.end()) return 0;
        const auto it = modIt->second.find(id);
        return it == modIt->second.end() ? 0 : it->second;
    }

    // Mod parameters of objects (`object_params` in mod.json), by object id then (mod id, key). Sparse: only a value that differs from the
    // parameter's default is stored, so a world without such mods holds nothing and saves and hashes as before.
    using ObjectParamMap = std::map<uint32_t, std::map<std::pair<std::string, std::string>, int32_t>>;
    const ObjectParamMap& ObjectParams() const { return m_objectParams; }
    int32_t ObjectParam(uint32_t object, const std::string& mod, const std::string& key, int32_t initial) const
    {
        const auto objectIt = m_objectParams.find(object);
        if (objectIt == m_objectParams.end()) return initial;
        const auto it = objectIt->second.find({mod, key});
        return it == objectIt->second.end() ? initial : it->second;
    }
    // Stores `value`, or forgets the entry when it equals `initial`.
    void SetObjectParam(uint32_t object, const std::string& mod, const std::string& key, int32_t value, int32_t initial)
    {
        if (value != initial) {
            m_objectParams[object][{mod, key}] = value;
            return;
        }
        const auto objectIt = m_objectParams.find(object);
        if (objectIt == m_objectParams.end()) return;
        objectIt->second.erase({mod, key});
        if (objectIt->second.empty()) m_objectParams.erase(objectIt);
    }
    // A saved value, kept as it is: it differed from the default when it was saved.
    void RestoreObjectParam(uint32_t object, const std::string& mod, const std::string& key, int32_t value)
    {
        m_objectParams[object][{mod, key}] = value;
    }
    void ForgetObjectParams(uint32_t object) { m_objectParams.erase(object); }
    void ClearObjectParams() { m_objectParams.clear(); }

    // Arrival steering overrides (docs/specs/ferry.md): per-guest-type weight overrides keyed by canonical guest type key,
    // and the arrival guest count bonus percent. Sparse: only non-default overrides are kept, so unmodded worlds hold nothing
    // and save and hash as before.
    using ArrivalWeightMap = std::map<std::string, int32_t>;
    const ArrivalWeightMap& ArrivalWeights() const { return m_arrivalWeights; }
    int32_t ArrivalWeight(const std::string& guestKey, int32_t defaultWeight) const
    {
        const auto it = m_arrivalWeights.find(guestKey);
        return it == m_arrivalWeights.end() ? defaultWeight : it->second;
    }
    void SetArrivalWeight(const std::string& guestKey, int32_t weight, int32_t defaultWeight)
    {
        if (weight != defaultWeight)
            m_arrivalWeights[guestKey] = weight;
        else
            m_arrivalWeights.erase(guestKey);
    }
    void RestoreArrivalWeight(const std::string& guestKey, int32_t weight) { m_arrivalWeights[guestKey] = weight; }
    void ClearArrivalWeights() { m_arrivalWeights.clear(); }

    int32_t ArrivalBonus() const { return m_arrivalBonus; }
    void SetArrivalBonus(int32_t bonus) { m_arrivalBonus = bonus; }
    int32_t ArrivalGenderBias() const { return m_arrivalGenderBias; }
    void SetArrivalGenderBias(int32_t bias) { m_arrivalGenderBias = bias; }

    // The effects scripts started and that still run, in start order (world_effect.h). Empty in a world without such mods.
    std::vector<world_effects::Effect>& Effects() { return m_effects; }
    const std::vector<world_effects::Effect>& Effects() const { return m_effects; }

    size_t ScriptProgramCount() const { return m_objectScripts.size(); }
    const std::string& ScriptProgramName(size_t i) const { return m_objectScripts[i].name; }
    script::ScriptProgram& ScriptProgramAt(size_t i) const { return *m_objectScripts[i].script; }

private:
    struct Entry {
        std::string name;
        std::unique_ptr<script::ScriptProgram> script;
    };

    template<class Env> void DropWorldScript(Env& env)
    {
        if (m_worldScript) env.DestroyWorld(*m_worldScript);
        m_worldScript.reset();
    }

    template<class Env> void DropModWorldScripts(Env& env)
    {
        for (world_script::ModWorldScript& entry : m_modWorldScripts)
            if (entry.script) env.DestroyWorld(*entry.script);
        m_modWorldScripts.clear();
        m_events.reset();
        m_sharedModVars.clear();
        m_modOptions.clear();
        m_objectParams.clear();
        m_arrivalWeights.clear();
        m_arrivalBonus = 0;
        m_arrivalGenderBias = 0;
        m_effects.clear();
        // m_scenarioSetId and m_setVars stay: they belong to the scenario set in progress, not to the mod scripts, and
        // world_factory restores them after this drop; clearing them here would change what a set carries between scenarios.
    }

    std::vector<Entry> m_objectScripts;
    std::unique_ptr<world_script::WorldScript> m_worldScript;
    std::vector<world_script::ModWorldScript> m_modWorldScripts;
    std::bitset<world_script::kWorldEventCount> m_events;
    SharedModVarMap m_sharedModVars;
    std::string m_scenarioSetId;
    SetVarMap m_setVars;
    ModOptionMap m_modOptions;
    ObjectParamMap m_objectParams;
    ArrivalWeightMap m_arrivalWeights;
    int32_t m_arrivalBonus = 0;
    int32_t m_arrivalGenderBias = 0;
    std::vector<world_effects::Effect> m_effects;
};

} // namespace obl::world_script_host
