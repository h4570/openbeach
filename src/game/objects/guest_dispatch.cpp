#include "game/ui/sprite_bank.h"
#include "game/objects/guest.h"
#include "game/objects/guest_group.h"
#include "game/world/world_script.h"

#include "game/game/game_accessors.h"
#include "game/game/rng.h"
#include "game/objects/guest_call_tap.h"
#include "game/objects/guest_update.h"
#include "game/messages/message_state.h"
#include "game/objects/object_building.h"
#include "game/objects/object_moving.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_registry_api.h"
#include "game/objects/script_program_exec.h"
#include "game/objects/script_program_load.h"
#include "game/objects/script_types.h"
#include "game/world/world_script_host.h"
#include "game/world/world_script_types.h"
#include "core/call_counter.h"
#include "game/messages/message_handler.h"
#include "game/objects/script_program_run.h"
#include "game/game/game_api.h"
#include "game/game/diagnostics.h"

#include <cstdint>
#include <string>
#include <utility>

// Guest Update and ReceiveMessage dispatch frame and message work; state entry and exit run the corresponding script handlers.
// Send and SendDelayed run the script send handler before delivery. The shared decisions live in guest_update.h;
// the environment supplied here calls the base update, script interpreter and movement services.
namespace obl::object {
using game::FatalError;
using game::GetObjectManager;
using game::GetWorld;
using game::GetWorldScriptHost;
using game::Rand;

// Never set; src/game/objects/staff_feedback.cpp asks for it.
GuestCallTap*& ActiveGuestCallTap()
{
    static GuestCallTap* tap = nullptr;
    return tap;
}

namespace {

using messages::Message;
using object::Guest;
using script::ScriptProgram;

constexpr auto kReleaseSprite = [](auto* owner, void* instance) { static_cast<ui::SpriteBank*>(owner)->ReleaseInstance(instance); };
constexpr int32_t kStateSearchDesire = 12;
constexpr int32_t kStateExitBuilding = 28;
constexpr int32_t kStateEnteringWorld = 40;
constexpr int32_t kStateLeavingWorld = 41;

test::CallCounter g_update("objects.guest-update");
test::CallCounter g_receive("objects.guest-receive-message");
test::CallCounter g_enter("objects.guest-on-enter-state");
test::CallCounter g_exit("objects.guest-on-exit-state");
test::CallCounter g_send("objects.guest-send-message");
test::CallCounter g_sendDelayed("objects.guest-send-message-delayed");

messages::Handler* Handler()
{
    return messages::message_facade::Current();
}

void PostMessage(const Message& message)
{
    Message copy = message;
    messages::message_facade::Post(Handler(), &copy);
}

bool BuildingUseAlive(const Guest& guest)
{
    if (guest.m_useBuildingId < 0) return false;
    const Base* object = object_manager::ObjectById(GetObjectManager(), static_cast<uint32_t>(guest.m_useBuildingId));
    if (!object || object->m_type != ObjectType::Building) return false;
    return object->m_state == 0 || object->m_state == 4;
}

ScriptProgram* SelectStateScript(const Guest& guest, int32_t state, script::ScriptCommand* script::ProgramState::* list)
{
    if (guest.m_useScript) return guest.m_useScript;
    if (guest.m_takeoverKind != kGuestTakeoverNone) {
        auto* program = guest.m_extensionScripts[guest.m_takeoverExtension];
        if (script_program::exec::SelectStateList(*program, state, list)) return program;
    } else {
        for (auto* program : guest.m_extensionScripts)
            if (script_program::exec::SelectStateList(*program, state, list)) return program;
    }
    return guest.m_script;
}

bool TryEnterTakeover(Guest& guest, uint8_t kind, int32_t returnState, size_t start = 0)
{
    if (kind == kGuestTakeoverNone || kind > kGuestTakeoverAfterVisit) return false;
    for (size_t i = start; i < guest.m_extensionScripts.size(); ++i) {
        auto* program = guest.m_extensionScripts[i];
        const auto& stateName = guest.m_definition->m_extensions[i].m_takeovers[kind - 1];
        const int32_t state = FindObjectStateId(stateName);
        if (state < 0 || !script_program::exec::FindState(*program, state)) continue;
        guest.m_takeoverExtension = i;
        guest.m_takeoverKind = kind;
        guest.m_takeoverReturnState = returnState;
        guest.m_takeoverTimeRemaining = kMaxBuildingUseSeconds;
        guest.m_state = state;
        ScriptProgramRunOnEntry(*program, &guest, state);
        return true;
    }
    return false;
}

// Takeover states belong to the active extension. On GuestLogic states each extension sees the same message state.
template<class Callback> bool DispatchExtensionMessage(Guest& guest, Callback run)
{
    if (guest.m_takeoverKind != kGuestTakeoverNone) return run(*guest.m_extensionScripts[guest.m_takeoverExtension]);
    bool handled = false;
    for (auto* program : guest.m_extensionScripts) handled |= run(*program);
    return handled;
}

// The environment on the game.
struct UpdateEnv {
    Guest& guest;

    float GameDeltaTime() const { return GetWorld()->m_gameDeltaTime; }
    float GameTime() const { return GetWorld()->m_gameTime; }
    int32_t DayLengthSeconds() const
    {
        int32_t seconds = 0;
        game::game_parameters::GetInt(game::game_parameters::Current(), &seconds, "iDAY_LENGTH_IN_SECONDS");
        return seconds;
    }
    bool HumanUpdate() { return guest.Person::Update(); }
    void Fatal(const char* name) { FatalError("Update of guest \"%s\" failed", name); }
    void ReleaseSprite(void* sprite) { kReleaseSprite(ui::GetSpriteBank(), sprite); }
    void Post(Message message) { messages::message_facade::Post(Handler(), &message); }
    void PostDelayed(Message message, float delay) { messages::message_facade::PostDelayed(Handler(), &message, delay); }
    int Rand() { return game::Rand(); }
    void TickBuildingUse(float delta)
    {
        const double remaining = static_cast<double>(guest.m_useTimeRemaining) - static_cast<double>(delta);
        guest.m_useTimeRemaining = static_cast<float>(remaining);
        if (!(remaining > 0.0) || !BuildingUseAlive(guest)) EndGuestBuildingUse(guest, true);
    }
    void TickScriptTakeover(float delta)
    {
        const double remaining = static_cast<double>(guest.m_takeoverTimeRemaining) - static_cast<double>(delta);
        guest.m_takeoverTimeRemaining = static_cast<float>(remaining);
        if (!(remaining > 0.0)) EndGuestScriptTakeover(guest, true);
    }
    void RunOnUpdate(int32_t state)
    {
        if (ScriptProgram* program = SelectStateScript(guest, state, &script::ProgramState::m_onUpdate))
            ScriptProgramRunOnUpdate(*program, &guest, state);
    }
};

struct ReceiveEnv {
    Guest& guest;

    float GameTime() const { return GetWorld()->m_gameTime; }
    bool RunOnReceipt(const Message& message)
    {
        if (guest.m_useScript) {
            if (ScriptProgramRunOnReceipt(*guest.m_useScript, &guest, message) != 0) return true;
            return RunTakeoverFallback(message);
        }
        if (guest.m_takeoverKind == kGuestTakeoverNone && guest.m_state == kStateSearchDesire &&
                message.type == messages::MT_DO_NEXT_ACTION && message.extra == kStateSearchDesire &&
                TryEnterTakeover(guest, kGuestTakeoverIdle, kStateSearchDesire))
            return true;
        const int32_t state = guest.m_state;
        if (DispatchExtensionMessage(
                    guest, [&](ScriptProgram& program) { return ScriptProgramRunOnReceiptAt(program, &guest, message, state); }))
            return true;
        if (guest.m_script && ScriptProgramRunOnReceipt(*guest.m_script, &guest, message) != 0) return true;
        if (guest.m_takeoverKind == kGuestTakeoverArrival && message.type == messages::MT_LEAVE_VEHICLE && message.sender >= 0 &&
                message.sender == guest.m_VehicleID) {
            // The vehicle waits for this passenger's acknowledgement before unloading the next one.
            guest.m_pendingArrivalVehicleId = message.sender;
            return true;
        }
        return guest.m_takeoverKind != kGuestTakeoverNone && RunTakeoverFallback(message);
    }
    bool RunTakeoverFallback(const Message& message)
    {
        if (message.type != messages::MT_UPDATEOPINIONS) return false;
        // The opinion update schedules the next tick, so ignoring this one stops opinion updates permanently.
        guest.UpdateOpinions();
        return true;
    }
    bool Movement(const Message& message)
    {
        if (guest.m_state == kStateExitBuilding && !guest.m_useScript && guest.m_takeoverKind == kGuestTakeoverNone &&
                guest.HasScriptTakeover(kGuestTakeoverAfterVisit) && message.type == messages::MT_STATECHANGE &&
                message.sender == static_cast<int32_t>(guest.m_id) && message.data != kStateExitBuilding) {
            // Let the usual exit handler run before the takeover intercepts the next state's entry.
            guest.m_finishingVisit = true;
            const bool handled = guest.Person::ReceiveMessage(const_cast<Message*>(&message));
            guest.m_finishingVisit = false;
            return handled;
        }
        return guest.Person::ReceiveMessage(const_cast<Message*>(&message));
    }
};

struct ScriptEnv {
    Guest& guest;
    void RunOnEntry(int32_t state)
    {
        const bool finishingVisit = guest.m_finishingVisit;
        guest.m_finishingVisit = false;
        if (!guest.m_useScript && !guest.m_extensionScripts.empty() && guest.m_takeoverKind == kGuestTakeoverNone) {
            if (finishingVisit && TryEnterTakeover(guest, kGuestTakeoverAfterVisit, state)) return;
            if (state == kStateEnteringWorld && !(guest.m_takeoverDoneMask & (1u << kGuestTakeoverArrival)) &&
                    TryEnterTakeover(guest, kGuestTakeoverArrival, kStateEnteringWorld))
                return;
            if (state == kStateLeavingWorld && !(guest.m_takeoverDoneMask & (1u << kGuestTakeoverBeforeLeaving)) &&
                    TryEnterTakeover(guest, kGuestTakeoverBeforeLeaving, kStateLeavingWorld))
                return;
            if (state == kStateSearchDesire && guest.m_pendingMissedTakeover != 0) {
                guest.m_pendingMissedTakeover = 0;
                if (TryEnterTakeover(guest, kGuestTakeoverMissedDesire, kStateSearchDesire)) return;
            }
        }
        if (state == kStateLeavingWorld && guest.m_groupId > 0 && guest.m_groupLeaderId == static_cast<int32_t>(guest.m_id))
            NotifyGroupLeaving(guest);
        if (ScriptProgram* program = SelectStateScript(guest, state, &script::ProgramState::m_onEntry))
            ScriptProgramRunOnEntry(*program, &guest, state);
        // A guest a script creates came by no vehicle, so no MT_LEAVE_VEHICLE is coming. When its GuestLogic still waits in
        // the entering-world state after the entry ran (and any arrival takeover finished), show it and start the visit
        // where the script placed it. GuestLogic types that change state in the entry, like L0's, never see this.
        if (state == kStateEnteringWorld && guest.m_createdByScript != 0 && guest.m_state == kStateEnteringWorld) {
            guest.m_visible = 1;
            Message start{};
            start.sender = static_cast<int>(guest.m_id);
            start.receiver = static_cast<int>(guest.m_id);
            start.type = messages::MT_STATECHANGE;
            start.data = kStateSearchDesire;
            PostMessage(start);
        }
    }
    void RunOnExit(int32_t state)
    {
        if (ScriptProgram* program = SelectStateScript(guest, state, &script::ProgramState::m_onExit))
            ScriptProgramRunOnExit(*program, &guest, state);
    }
    void Send(const Message& message)
    {
        if (guest.m_useScript) {
            ScriptProgramSendMessage(*guest.m_useScript, &guest, message);
            return;
        }
        const int32_t state = guest.m_state;
        if (DispatchExtensionMessage(
                    guest, [&](ScriptProgram& program) { return ScriptProgramRunOnSendAt(program, &guest, message, state); })) {
            PostMessage(message);
            return;
        }
        if (guest.m_script) ScriptProgramSendMessage(*guest.m_script, &guest, message);
    }
    void SendDelayed(const Message& message, float delay)
    {
        if (guest.m_useScript) {
            ScriptProgramSendMessageDelayed(*guest.m_useScript, &guest, message, delay);
            return;
        }
        const int32_t state = guest.m_state;
        if (DispatchExtensionMessage(
                    guest, [&](ScriptProgram& program) { return ScriptProgramRunOnSendAt(program, &guest, message, state); })) {
            Message copy = message;
            messages::message_facade::PostDelayed(Handler(), &copy, delay);
            return;
        }
        if (guest.m_script) ScriptProgramSendMessageDelayed(*guest.m_script, &guest, message, delay);
    }
};

// ---- the dispatchers ---------------------------------------------------------------------------------------------------------

} // namespace

bool StartGuestBuildingUse(Guest& guest, int32_t buildingId, const char* scriptStem)
{
    if (!scriptStem || !*scriptStem) return false;
    ScriptProgram* useScript = GetWorldScriptHost()->FindOrLoad(scriptStem);
    if (!useScript || useScript->m_NumStates == 0) return false;
    guest.m_useScript = useScript;
    guest.m_useBuildingId = buildingId;
    guest.m_useReturnState = guest.m_state;
    guest.m_useTimeRemaining = kMaxBuildingUseSeconds;
    const int32_t entryState = useScript->m_states[0].m_stateId;
    guest.m_state = entryState;
    guest.OnEnterState(entryState);
    return true;
}

bool EndGuestBuildingUse(Guest& guest, bool timedOut)
{
    if (!guest.m_useScript) return false;
    const int32_t buildingId = guest.m_useBuildingId;
    const int32_t returnState = guest.m_useReturnState;
    const bool buildingAlive = BuildingUseAlive(guest);
    guest.OnExitState();
    guest.m_useScript = nullptr;
    guest.m_useBuildingId = -1;
    guest.m_useReturnState = 0;
    guest.m_useTimeRemaining = 0.0f;
    if (timedOut) {
        if (guest.m_attachedSprite) {
            kReleaseSprite(ui::GetSpriteBank(), guest.m_attachedSprite);
            guest.m_attachedSprite = nullptr;
        }
        Message stop{};
        stop.sender = static_cast<int>(guest.m_id);
        stop.receiver = static_cast<int>(guest.m_id);
        stop.type = messages::MT_MOVESTOP;
        PostMessage(stop);
    }
    if (buildingAlive) {
        guest.m_state = returnState;
        guest.OnEnterState(returnState);
        Message served{};
        served.sender = buildingId;
        served.receiver = static_cast<int>(guest.m_id);
        served.type = messages::MT_SERVED_COMMOD;
        PostMessage(served);
    } else {
        guest.m_state = kStateSearchDesire;
        guest.OnEnterState(kStateSearchDesire);
    }
    return true;
}

bool EndGuestScriptTakeover(Guest& guest, bool timedOut)
{
    if (guest.m_takeoverKind == kGuestTakeoverNone) return false;
    if (guest.m_endingTakeover) return true;
    const uint8_t kind = guest.m_takeoverKind;
    const int32_t returnState = guest.m_takeoverReturnState;
    guest.m_endingTakeover = true;
    guest.OnExitState();
    guest.m_endingTakeover = false;
    if (timedOut) {
        if (guest.m_attachedSprite) {
            kReleaseSprite(ui::GetSpriteBank(), guest.m_attachedSprite);
            guest.m_attachedSprite = nullptr;
        }
        Message stop{};
        stop.sender = static_cast<int>(guest.m_id);
        stop.receiver = static_cast<int>(guest.m_id);
        stop.type = messages::MT_MOVESTOP;
        PostMessage(stop);
    }
    if (TryEnterTakeover(guest, kind, returnState, guest.m_takeoverExtension + 1)) return true;

    const int32_t arrivalVehicleId = guest.m_pendingArrivalVehicleId;
    guest.m_takeoverKind = kGuestTakeoverNone;
    guest.m_takeoverExtension = 0;
    guest.m_takeoverReturnState = 0;
    guest.m_takeoverTimeRemaining = 0.0f;
    guest.m_pendingArrivalVehicleId = -1;
    if (kind == kGuestTakeoverArrival || kind == kGuestTakeoverBeforeLeaving) guest.m_takeoverDoneMask |= static_cast<uint8_t>(1u << kind);
    guest.m_state = returnState;
    if (kind == kGuestTakeoverIdle) {
        guest.PlayAnimation(guest.m_StandAnimation, 0, -1, 1, nullptr);
        guest.SearchDesire();
    } else {
        guest.OnEnterState(returnState);
    }
    if (arrivalVehicleId >= 0) {
        Message leave{};
        leave.sender = arrivalVehicleId;
        leave.receiver = static_cast<int32_t>(guest.m_id);
        leave.type = messages::MT_LEAVE_VEHICLE;
        PostMessage(leave);
    }
    return true;
}

// The dispatchers: the per-frame update and the message receiver run the guest's Env-driven logic (guest_update.h).
bool Guest::HasScriptTakeover(uint8_t kind) const
{
    if (kind == kGuestTakeoverNone || kind > kGuestTakeoverAfterVisit || m_extensionScripts.empty() || !m_definition) return false;
    for (const auto& extension : m_definition->m_extensions)
        if (!extension.m_takeovers[kind - 1].empty()) return true;
    return false;
}

bool Guest::Update()
{
    g_update.Count();
    UpdateEnv env{*this};
    return guest_update::UpdateGuest(*this, env);
}

bool Guest::ReceiveMessage(messages::Message* message)
{
    g_receive.Count();
    ReceiveEnv env{*this};
    return guest_update::ReceiveMessage(*this, *message, env);
}

// ---- the four wrappers -------------------------------------------------------------------------------------------------------
// Pure forwarding to ScriptProgram_*, which are the script module's own functions; the end-to-end check is the world-hash goldens and the counters of
// guest (every guest enters and leaves states and sends messages all the time).

bool Guest::OnEnterState(uint32_t state)
{
    g_enter.Count();
    ScriptEnv env{*this};
    return guest_update::EnterState(*this, state, env);
}

bool Guest::OnExitState()
{
    g_exit.Count();
    ScriptEnv env{*this};
    if (m_fightInitiator < 0) return guest_update::ExitState(*this, env);

    const int32_t attacker = std::exchange(m_fightInitiator, -1);
    const bool exited = guest_update::ExitState(*this, env);
    auto* world = GetWorld();
    constexpr auto event = world_script::WorldEvent::FightEnded;
    if (world && world::HasModWorldEventHandlers(*world, event, m_definition->m_key))
        world::DispatchModWorldEvent(*world, event, {m_definition->m_key, static_cast<int32_t>(m_id), 0, attacker});
    return exited;
}

void Guest::Send(messages::Message message)
{
    g_send.Count();
    ScriptEnv env{*this};
    guest_update::SendMessage(*this, message, env);
}

// SendMessageDelayed: the guest's own send.
void Guest::SendDelayed(messages::Message message, float delay)
{
    g_sendDelayed.Count();
    ScriptEnv env{*this};
    guest_update::SendMessageDelayed(*this, message, delay, env);
}
} // namespace obl::object
