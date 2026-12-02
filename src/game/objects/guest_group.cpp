#include "game/objects/guest_group.h"

#include "game/game/game_accessors.h"
#include "game/messages/message_handler.h"
#include "game/messages/message_state.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_manager_state.h"
#include "game/objects/object_registry_api.h"

#include <algorithm>

namespace obl::object {
namespace {

constexpr int32_t kStateLeavingWorld = 41;

void Post(int sender, int receiver, int type, int data, int flags)
{
    messages::Message message{};
    message.sender = sender;
    message.receiver = receiver;
    message.type = type;
    message.data = data;
    message.flags = flags;
    messages::message_facade::Post(messages::message_facade::Current(), &message);
}

void SortMembers(std::vector<Guest*>& members)
{
    std::sort(members.begin(), members.end(), [](const Guest* a, const Guest* b) {
        if (a->m_groupOrder != b->m_groupOrder) return a->m_groupOrder < b->m_groupOrder;
        return a->m_id < b->m_id;
    });
}

} // namespace

std::vector<Guest*> GroupMembers(int32_t groupId)
{
    std::vector<Guest*> members;
    if (groupId <= 0) return members;
    auto* manager = game::GetObjectManager();
    if (!manager) return members;
    for (Base* object : manager->m_guests) {
        auto* guest = static_cast<Guest*>(object);
        if (guest->m_groupId == groupId) members.push_back(guest);
    }
    SortMembers(members);
    return members;
}

Guest* FindGroupLeader(const Guest& guest)
{
    if (guest.m_groupId <= 0) return nullptr;
    if (guest.m_groupLeaderId >= 0) {
        if (Base* object = object_manager::ObjectById(game::GetObjectManager(), static_cast<uint32_t>(guest.m_groupLeaderId));
                object && object->m_type == ObjectType::Guest) {
            auto* leader = static_cast<Guest*>(object);
            if (leader->m_groupId == guest.m_groupId) return leader;
        }
    }
    const auto members = GroupMembers(guest.m_groupId);
    return members.empty() ? nullptr : members.front();
}

int32_t GroupLeaderId(const Guest& guest)
{
    const Guest* leader = FindGroupLeader(guest);
    return leader ? static_cast<int32_t>(leader->m_id) : -1;
}

void SyncGroupStayFromLeader(const Guest& leader)
{
    if (leader.m_groupId <= 0) return;
    for (Guest* member : GroupMembers(leader.m_groupId)) {
        if (member == &leader) continue;
        member->m_StayingAt = leader.m_StayingAt;
        member->m_groupSharedRoom = leader.m_StayingAt != -1 && leader.m_groupRoomReleased == 0 ? 1 : 0;
        member->m_groupRoomReleased = leader.m_groupRoomReleased;
        member->m_NightsToStay = leader.m_NightsToStay;
        member->m_BedTime = leader.m_BedTime;
        member->m_WakeTime = leader.m_WakeTime;
        member->m_TimeToLeave = leader.m_TimeToLeave;
    }
}

void NotifyGroupLeaving(const Guest& leader)
{
    if (leader.m_groupId <= 0) return;
    for (Guest* member : GroupMembers(leader.m_groupId)) {
        if (member == &leader) continue;
        if (member->m_state == kStateLeavingWorld) continue;
        member->m_NightsToStay = 0;
        member->m_TimeToLeave = leader.m_TimeToLeave;
        if (leader.m_leavingEarly != 0) member->m_leavingEarly = 1;
        Post(static_cast<int>(member->m_id), static_cast<int>(member->m_id), messages::MT_STATECHANGE, kStateLeavingWorld, 0);
    }
}

bool ReleaseGroupHotelSlot(Guest& guest)
{
    if (guest.m_StayingAt == -1) return false;
    if (guest.m_groupId <= 0) return true;
    if (guest.m_groupRoomReleased != 0) return false;
    // Mark this member as having left the room before scanning, so LeaveHotel (which keeps m_StayingAt set)
    // cannot hand ownership back to a member who has already left or release the slot twice.
    guest.m_groupRoomReleased = 1;
    if (guest.m_groupSharedRoom != 0) {
        guest.m_groupSharedRoom = 0;
        return false;
    }
    for (Guest* member : GroupMembers(guest.m_groupId)) {
        if (member == &guest) continue;
        if (member->m_StayingAt == guest.m_StayingAt && member->m_groupSharedRoom != 0 && member->m_groupRoomReleased == 0) {
            member->m_groupSharedRoom = 0;
            return false;
        }
    }
    return true;
}

void OnGuestRemovedFromGroup(Guest& leaving)
{
    if (leaving.m_groupId <= 0) return;
    std::vector<Guest*> survivors;
    for (Guest* member : GroupMembers(leaving.m_groupId)) {
        if (member != &leaving) survivors.push_back(member);
    }
    if (survivors.empty()) return;

    const int32_t leavingId = static_cast<int32_t>(leaving.m_id);
    if (leaving.m_StayingAt != -1 && leaving.m_groupSharedRoom == 0 && leaving.m_groupRoomReleased == 0) {
        for (Guest* member : survivors) {
            if (member->m_StayingAt == leaving.m_StayingAt && member->m_groupSharedRoom != 0 && member->m_groupRoomReleased == 0) {
                member->m_groupSharedRoom = 0;
                leaving.m_groupRoomReleased = 1;
                break;
            }
        }
    }

    const bool wasLeader = leaving.m_groupLeaderId == leavingId;
    Guest* newLeader = wasLeader ? survivors.front() : FindGroupLeader(*survivors.front());
    if (!newLeader || newLeader == &leaving) newLeader = survivors.front();
    const int32_t newLeaderId = static_cast<int32_t>(newLeader->m_id);

    for (Guest* member : survivors) {
        if (wasLeader || member->m_groupLeaderId == leavingId) member->m_groupLeaderId = newLeaderId;
        if (member->m_followObject != 0 && member->m_followId == leavingId) {
            if (member == newLeader) {
                Post(static_cast<int>(member->m_id), static_cast<int>(member->m_id), messages::MT_MOVESTOP, 0, 0);
            } else {
                const int distance = member->m_followDistance > 0 ? static_cast<int>(member->m_followDistance) : 32;
                Post(static_cast<int>(member->m_id), static_cast<int>(member->m_id), messages::MT_FOLLOWOBJECT, newLeaderId, distance);
            }
        }
    }
}

} // namespace obl::object
