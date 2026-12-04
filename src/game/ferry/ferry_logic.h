#pragma once

#include "ferry_state.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace obl::ferry {

using Schedule = std::list<Boat>;

inline void ResetCursor(Manager& manager)
{
    manager.cursor = manager.schedule.begin();
}

inline void RecordGuestLeaving(Manager& manager, uint32_t type, float happiness, bool leavingEarly)
{
    float& average = manager.guests.fAvgHapp[type];
    average = average + happiness;
    average = average * 0.5f;
    ++(leavingEarly ? manager.guests.iUnhappyLeavers : manager.guests.iHappyLeavers);
}

template<class Env> void AddBoatEvent(Manager& manager, Env& env, const Boat& input)
{
    Boat boat = input;
    if (boat.TimeFlags == 3) {
        boat.Time = env.Hour();
        boat.Day = static_cast<int>(env.Day());
        manager.performance.push_back(boat);
        return;
    }
    auto position = manager.schedule.begin();
    while (position != manager.schedule.end() && !(position->Time >= boat.Time)) ++position;
    const bool first = position == manager.schedule.begin();
    manager.schedule.insert(position, boat);
    if (first) ResetCursor(manager);
}

inline int Truncate(double value)
{
    if (!(value >= -9223372036854775808.0 && value < 9223372036854775808.0)) return 0;
    return static_cast<int>(static_cast<uint32_t>(static_cast<int64_t>(value)));
}

inline int ApplyArrivalBonus(int64_t count, int bonusPercent)
{
    const int clamped = std::clamp(bonusPercent, kMinArrivalBonus, kMaxArrivalBonus);
    const int64_t scaled = count * (100 + clamped) / 100;
    return static_cast<int>(std::clamp<int64_t>(scaled, 0, kMaxArrivalGuests));
}

template<class Env>
void FillArrivalWithGroups(Env& env, Arrival& out, int targetCount, int types, const int32_t weights[kGuestTypes], uint32_t totalSoloWeight,
        int groupCount, const int32_t* groupWeights, uint32_t totalGroupWeight)
{
    const int clampedTarget = std::clamp(targetCount, 0, kMaxArrivalGuests);
    const uint32_t totalPool = totalSoloWeight + totalGroupWeight;
    if (clampedTarget <= 0 || totalPool == 0) return;

    auto pickSoloType = [&]() -> int {
        uint32_t pick = static_cast<uint32_t>(env.Rand()) % totalSoloWeight;
        for (int type = 0; type < types; ++type) {
            const uint32_t weight = static_cast<uint32_t>(weights[type]);
            if (pick < weight) return type;
            pick -= weight;
        }
        return 0;
    };

    auto appendGuest = [&](int type, int groupSlot) {
        if (out.groupedGuestCount >= kMaxArrivalGuests) return;
        out.groupedGuestType[out.groupedGuestCount] = type;
        out.groupedGuestGroup[out.groupedGuestCount] = groupSlot;
        ++out.groupedGuestCount;
        ++out.guestTypes[type];
        ++out.numGuests;
    };

    while (out.numGuests < clampedTarget && out.groupedGuestCount < kMaxArrivalGuests) {
        uint32_t pick = static_cast<uint32_t>(env.Rand()) % totalPool;
        if (pick < totalSoloWeight) {
            int chosen = 0;
            for (int type = 0; type < types; ++type) {
                const uint32_t weight = static_cast<uint32_t>(weights[type]);
                if (pick < weight) {
                    chosen = type;
                    break;
                }
                pick -= weight;
            }
            appendGuest(chosen, 0);
            continue;
        }
        pick -= totalSoloWeight;
        int groupIndex = 0;
        for (int g = 0; g < groupCount; ++g) {
            const uint32_t weight = static_cast<uint32_t>(groupWeights[g]);
            if (pick < weight) {
                groupIndex = g;
                break;
            }
            pick -= weight;
        }
        int rolledTypes[32]{};
        int groupSize = 0;
        const int slots = env.GroupMemberSlotCount(groupIndex);
        for (int slot = 0; slot < slots; ++slot) {
            int typeId = 0, minCount = 0, maxCount = 0;
            env.GroupMemberSpec(groupIndex, slot, typeId, minCount, maxCount);
            if (typeId < 0 || typeId >= types) continue;
            int memberCount = minCount;
            if (maxCount > minCount)
                memberCount += static_cast<int>(static_cast<uint32_t>(env.Rand()) % static_cast<uint32_t>(maxCount - minCount + 1));
            for (int m = 0; m < memberCount && groupSize < 32; ++m) rolledTypes[groupSize++] = typeId;
        }
        if (groupSize <= 0) {
            if (totalSoloWeight == 0) break;
            appendGuest(pickSoloType(), 0);
            continue;
        }
        if (out.numGuests + groupSize <= clampedTarget || (out.numGuests == 0 && groupSize <= kMaxArrivalGuests)) {
            const int groupSlot = ++out.numGroups;
            for (int m = 0; m < groupSize; ++m) appendGuest(rolledTypes[m], groupSlot);
        } else if (totalSoloWeight > 0) {
            appendGuest(pickSoloType(), 0);
        } else {
            break;
        }
    }
    if (out.numGroups == 0) out.groupedGuestCount = 0;
}

template<class Env> bool FillArrival(Manager& manager, Env& env, const Boat& boat, Arrival& out)
{
    if constexpr (requires { env.BeforeArrival(boat); }) env.BeforeArrival(boat);
    out.performance = 0;
    out.numGuests = 0;
    std::memset(out.guestTypes, 0, sizeof(out.guestTypes));
    out.numGroups = 0;
    out.groupedGuestCount = 0;
    const int types = std::clamp(env.GuestCount(), 0, kGuestTypes);
    int bonus = 0;
    if constexpr (requires { env.ArrivalBonus(); }) bonus = env.ArrivalBonus();
    int bias = 0;
    if constexpr (requires { env.ArrivalGenderBias(); }) bias = env.ArrivalGenderBias();
    const int genderScale[] = {100 - std::max(bias, 0), 100 + std::min(bias, 0)};
    uint32_t genderWeights[2]{};
    int32_t weights[kGuestTypes]{};
    bool equalPositiveWeights = true;
    uint32_t totalWeight = 0;
    for (int i = 0; i < types; ++i) {
        int32_t weight = kDefaultArrivalWeight;
        if constexpr (requires { env.ArrivalWeight(i); }) weight = std::clamp(env.ArrivalWeight(i), 0, kMaxArrivalWeight);
        if (bias != 0) {
            const int gender = env.Gender(i) == 0 ? 0 : 1;
            // Keep the existing weight bound and preserve small nonzero weights until their gender is excluded.
            if (weight > 0) weight = (weight * genderScale[gender] + 99) / 100;
            genderWeights[gender] += static_cast<uint32_t>(weight);
        }
        weights[i] = weight;
        totalWeight += static_cast<uint32_t>(weight);
        if (weight == 0 || weight != weights[0]) equalPositiveWeights = false;
    }
    constexpr int kMaxGroups = 32;
    int groupCount = 0;
    int32_t groupWeights[kMaxGroups]{};
    uint32_t totalGroupWeight = 0;
    if constexpr (requires {
                      env.GroupCount();
                      env.GroupWeight(0);
                      env.GroupMemberSlotCount(0);
                  }) {
        groupCount = std::clamp(env.GroupCount(), 0, kMaxGroups);
        for (int g = 0; g < groupCount; ++g) {
            const int32_t weight = std::clamp(env.GroupWeight(g), 0, kMaxArrivalWeight);
            groupWeights[g] = weight;
            totalGroupWeight += static_cast<uint32_t>(weight);
        }
    }
    switch (boat.GuestInfo) {
    case 0:
    case 1: {
        uint32_t count = boat.NumGuests;
        if (boat.GuestInfo == 0) {
            count = count ? static_cast<uint32_t>(env.Rand()) % count : 0;
            if (!count) count = 1;
        }
        if (bonus != 0) count = static_cast<uint32_t>(ApplyArrivalBonus(count, bonus));
        if (totalGroupWeight > 0) {
            if constexpr (requires { env.GroupMemberSlotCount(0); }) {
                FillArrivalWithGroups(
                        env, out, static_cast<int>(count), types, weights, totalWeight, groupCount, groupWeights, totalGroupWeight);
            }
            break;
        }
        if (totalWeight == 0) break;
        out.numGuests = static_cast<int>(count);
        if (equalPositiveWeights) {
            for (uint32_t i = 0; i < count; ++i) ++out.guestTypes[static_cast<uint32_t>(env.Rand()) % types];
        } else {
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t pick = static_cast<uint32_t>(env.Rand()) % totalWeight;
                for (int type = 0; type < types; ++type) {
                    const uint32_t weight = static_cast<uint32_t>(weights[type]);
                    if (pick < weight) {
                        ++out.guestTypes[type];
                        break;
                    }
                    pick -= weight;
                }
            }
        }
        break;
    }
    case 2: {
        int64_t baseTotal = 0;
        for (int i = 0; i < types; ++i) {
            if (!boat.GuestKeyword[i][0]) continue;
            int type = env.GuestId(boat.GuestKeyword[i]);
            const int baseCount = boat.GuestKeywordNumbers[i];
            const int guests = boat.GuestType[i] == 0 || baseCount == 0
                    ? baseCount
                    : static_cast<int>(static_cast<uint32_t>(env.Rand()) % static_cast<uint32_t>(baseCount));
            if (bonus == 0) {
                out.guestTypes[type] = guests;
                out.numGuests += guests;
            } else {
                // Scale the running total so fractional guests carry over to the next keyword slot.
                baseTotal += std::max(guests, 0);
                const int scaledTotal = ApplyArrivalBonus(baseTotal, bonus);
                out.guestTypes[type] += scaledTotal - out.numGuests;
                out.numGuests = scaledTotal;
            }
        }
        break;
    }
    case 3: {
        manager.lastLeft = static_cast<int>(manager.guests.iHappyLeavers + manager.guests.iUnhappyLeavers);
        int count = Truncate(static_cast<double>(static_cast<uint32_t>(env.Rating())) * 0.01f * boat.NumGuests);
        if (!count) count = 2;
        if (bonus != 0) count = ApplyArrivalBonus(count, bonus);
        out.performance = 1;
        if (totalGroupWeight > 0) {
            if constexpr (requires { env.GroupMemberSlotCount(0); }) {
                FillArrivalWithGroups(env, out, count, types, weights, totalWeight, groupCount, groupWeights, totalGroupWeight);
            }
            manager.lastArrived = out.numGuests;
            break;
        }
        float maleIntensity = 0, femaleIntensity = 0;
        env.Intensities(maleIntensity, femaleIntensity);
        int maleCount = Truncate(static_cast<double>(maleIntensity) / (static_cast<double>(maleIntensity) + femaleIntensity) * count);
        if (bias != 0) {
            const double male = static_cast<double>(maleIntensity) * genderScale[0];
            const double female = static_cast<double>(femaleIntensity) * genderScale[1];
            if (genderWeights[0] == 0 && genderWeights[1] == 0) {
                count = 0;
                maleCount = 0;
            } else if (genderWeights[1] == 0)
                maleCount = count;
            else if (genderWeights[0] == 0)
                maleCount = 0;
            else if (male + female > 0.0)
                maleCount = Truncate(male / (male + female) * count);
        }
        int femaleCount = static_cast<int>(static_cast<uint32_t>(count) - static_cast<uint32_t>(maleCount));
        float sums[2]{};
        for (int i = 0; i < types; ++i) {
            int gender = env.Gender(i) == 0 ? 0 : 1;
            sums[gender] = static_cast<float>(static_cast<double>(sums[gender]) + manager.guests.fAvgHapp[i]);
        }
        const int counts[2] = {maleCount, femaleCount};
        for (int gender = 0; gender < 2; ++gender) {
            if (sums[gender] <= 1e-6f && counts[gender] != 0) {
                for (int i = 0; i < types; ++i) {
                    if (env.Gender(i) != gender) continue;
                    double weight = static_cast<double>(env.Rand()) * std::bit_cast<float>(0x38000100u);
                    manager.guests.fAvgHapp[i] = static_cast<float>(weight);
                    // the unrounded draw is added before spilling the accumulated sum.
                    sums[gender] = static_cast<float>(weight + sums[gender]);
                }
            }
        }
        if (equalPositiveWeights) {
            for (int i = 0; i < types; ++i) {
                int gender = env.Gender(i) == 0 ? 0 : 1;
                int n = Truncate(static_cast<double>(manager.guests.fAvgHapp[i]) / sums[gender] * counts[gender]);
                out.guestTypes[i] = n;
                out.numGuests = static_cast<int>(static_cast<uint32_t>(out.numGuests) + static_cast<uint32_t>(n));
            }
        } else {
            // Happiness is normalized. Convert it to fixed point before applying the mod's integer weights.
            constexpr int64_t kHappinessScale = 1 << 24;
            int64_t shares[kGuestTypes]{};
            int64_t weightedSums[2]{};
            for (int i = 0; i < types; ++i) {
                const int gender = env.Gender(i) == 0 ? 0 : 1;
                const float happiness = manager.guests.fAvgHapp[i];
                if (happiness > 0) shares[i] = static_cast<int64_t>(std::min(happiness, 1.0f) * kHappinessScale) * weights[i];
                weightedSums[gender] += shares[i];
            }
            for (int i = 0; i < types; ++i) {
                const int gender = env.Gender(i) == 0 ? 0 : 1;
                if (weightedSums[gender] == 0) continue;
                const int guests = static_cast<int>(shares[i] * counts[gender] / weightedSums[gender]);
                out.guestTypes[i] = guests;
                out.numGuests += guests;
            }
        }
        manager.lastArrived = out.numGuests;
        break;
    }
    }
    manager.guests.iHappyLeavers = manager.guests.iUnhappyLeavers = 0;
    for (int i = 0; i < types; ++i) manager.guests.fAvgHapp[i] = 0;
    return true;
}

// Takes the next due boat (a pending performance first, else the schedule at its cursor) and fills `out` with its guests. Returns false
// when nothing is due, and moves a day-bound schedule boat past its cursor when its day has not come.
template<class Env> bool PopDueBoat(Manager& manager, Env& env, Arrival& out)
{
    if ((manager.cursor && *manager.cursor == manager.schedule.end()) || (manager.schedule.empty() && manager.performance.empty()))
        return false;
    // A schedule without a cursor is impossible: the first schedule insert and every load set one. A performance boat with another flag
    // than 3 comes only from a load, which sets the cursor too.
    const bool fromPerformance = !manager.performance.empty();
    Schedule& owner = fromPerformance ? manager.performance : manager.schedule;
    const auto node = fromPerformance ? manager.performance.begin() : *manager.cursor;
    const Boat boat = *node;
    if (!(env.Hour() >= boat.Time)) return false;
    if ((boat.TimeFlags == 0 || boat.TimeFlags == 2) && env.Day() < static_cast<uint32_t>(boat.Day)) {
        manager.cursor = std::next(*manager.cursor);
        return false;
    }
    // Consume this schedule entry before the event, which can add boats of its own.
    const int flags = boat.TimeFlags;
    // The schedule cursor moves past the boat for every flag but 3, also when the boat came from the performances.
    if (flags != 3 && manager.cursor) *manager.cursor = std::next(*manager.cursor);
    if (flags == 0 || flags == 3) {
        if (!fromPerformance && manager.cursor && *manager.cursor == node) *manager.cursor = std::next(node);
        owner.erase(node);
    }
    return FillArrival(manager, env, boat, out);
}

inline double GetNextBoatTime(const Manager& manager, uint32_t day, float hour, int todayOnly, uint32_t& outDay)
{
    if (manager.schedule.empty()) return -1; // outDay is untouched on the empty-list path.
    float now = static_cast<float>(static_cast<double>(day) * 24 + hour);
    float bestDelta = 0;
    double result = -1;
    bool found = false;
    uint32_t candidateDay = static_cast<uint32_t>(todayOnly);
    outDay = day;
    for (const auto& boat : manager.schedule) {
        if (boat.TimeFlags == 0)
            candidateDay = boat.Day;
        else if (boat.TimeFlags == 1)
            candidateDay = day;
        else if (boat.TimeFlags == 2)
            candidateDay = std::max(day, static_cast<uint32_t>(boat.Day));
        double time = static_cast<double>(candidateDay) * 24 + boat.Time;
        if (time <= now && boat.TimeFlags == 1) {
            candidateDay = day + 1;
            time = static_cast<double>(candidateDay) * 24 + boat.Time;
        }
        if (time > now && (!found || time - now < bestDelta)) {
            result = boat.Time;
            found = true;
            bestDelta = static_cast<float>(time - now);
            outDay = candidateDay;
        }
    }
    if (result > -1 && static_cast<uint8_t>(todayOnly) && outDay != day) result = -1;
    return result;
}

inline double GetBoatTimeToday(const Manager& manager, uint32_t day, int index)
{
    int current = 0;
    for (const auto& boat : manager.schedule) {
        bool valid = boat.TimeFlags == 0 ? static_cast<uint32_t>(boat.Day) == day
                                         : boat.TimeFlags != 2 || static_cast<uint32_t>(boat.Day) <= day;
        if (valid || day == UINT32_MAX) {
            if (current++ == index) return boat.Time;
        }
    }
    return -1;
}

} // namespace obl::ferry
