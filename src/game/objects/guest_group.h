#pragma once

#include <cstdint>
#include <vector>

namespace obl::object {

struct Guest;

// Returns all live guests belonging to `groupId`, sorted deterministically by (m_groupOrder, m_id).
std::vector<Guest*> GroupMembers(int32_t groupId);

// Resolves the live leader of `guest`'s group (or nullptr if `guest` is solo or has no live group members).
Guest* FindGroupLeader(const Guest& guest);

// Returns the object id of `guest`'s live group leader, or -1 if solo.
int32_t GroupLeaderId(const Guest& guest);

// Propagates the leader's hotel, nights to stay, bed/wake times, and leave time to all other live members of the group.
void SyncGroupStayFromLeader(const Guest& leader);

// Transitions all other live members of `leader`'s group into STATE_GUEST_LEAVING_WORLD so the group leaves together.
void NotifyGroupLeaving(const Guest& leader);

// Checks whether releasing `guest`'s hotel room should decrement Building::m_NumGuests.
// For a group room holder with surviving groupmates at the same hotel, transfers ownership and returns false.
bool ReleaseGroupHotelSlot(Guest& guest);

// Called when `leaving` is being deleted from the world: elects the next leader if needed, transfers room ownership,
// and redirects followers of `leaving` to the new leader (or stops them following if they are now alone / the leader).
void OnGuestRemovedFromGroup(Guest& leaving);

} // namespace obl::object
