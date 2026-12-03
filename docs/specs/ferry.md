# Spec: ferry manager

## Purpose
The ferry brings guests to the island on a schedule, and a performance (a staged show) can call an extra boat whose crowd
depends on the rating and on how happy the previous visitors were.

## Vocabulary
- **Boat**: a day, an hour, a flag word, a guest-info kind, a guest count and, for keyword boats, up to one keyword per guest
  type. The flag word: 0 = once, on its day; 1 = daily; 2 = daily from its day on; 3 = a performance request.
- **Schedule**: the boats of flags 0-2 in hour order. The **cursor** names the next boat to arrive; it is empty until the
  first schedule insert or a load, and "past the end" once every boat of the schedule has been served.
- **Pending performances**: boats of flag 3, queued at the current hour and day.
- **Guest info**: 0 = random count, 1 = fixed count, 2 = keyword list, 3 = performance crowd.

## Rules
1. A boat of flags 0-2 is inserted before the first boat whose hour is not earlier than its own, so equal hours put the
   newer boat first. A boat of flag 3 goes to the pending performances, stamped with the current hour and day
   (`ferry.order_cursor_and_pending_guard`).
2. While the cursor is past the end of the schedule, no boat is delivered, not even a pending performance; asking
   returns nothing. As soon as an insert lands at the head of the schedule the cursor goes back to the head
   (`ferry.order_cursor_and_pending_guard`).
3. A pending performance is delivered before the schedule, once the hour has reached its time
   (`ferry.order_cursor_and_pending_guard`). With no cursor at all, it is still delivered, the performance list empties and
   the cursor stays empty (`ferry.null_cursor_pops_a_pending_performance`).
4. Inserting a boat before the cursor's boat leaves the cursor on its boat
   (`ferry.insert_before_cursor_keeps_the_cursor_on_its_boat`).
5. A boat at the cursor is delivered only when the hour has reached its time. A from-day boat (2) whose day has not come
   yet is skipped: asking returns nothing and the cursor moves on to the next boat
   (`ferry.order_cursor_and_pending_guard`: the day-2 boat, then the 8:00 daily boat).
6. A delivered once-boat is removed from the schedule and the cursor moves to the next boat
   (`ferry.one_shot_at_cursor_is_removed_and_the_cursor_moves_on`, `ferry.one_shot_removal_and_performance_rounding`). A
   flag-3 boat found at the cursor is removed too and the cursor moves on
   (`ferry.flag_three_boat_at_the_cursor_moves_the_cursor_on`).
7. Random-count boats (guest info 0) bring `random % count` guests, at least 1; a count of 0 brings 1 guest and draws
   nothing for it (`ferry_arrivals.random_count_uses_rand_modulo`, `ferry_arrivals.random_count_never_below_one`). Fixed-count
   boats (1) use `count` directly (`ferry.order_cursor_and_pending_guard`: 4 guests, types sum to 4). When all guest types
   share the same positive arrival weight (the unmodded default of `100`), each guest draws its type as
   `random % number of guest types` with the same draw sequence as before arrival weights existed (`ferry_arrivals.equal_weights_match_uniform_draws`).
   When weights differ, each guest draws `pick = random % totalWeight` and picks the first type whose cumulative weight
   exceeds `pick`; if all weights are 0, 0 guests arrive without drawing types (`ferry_arrivals.weighted_type_selection`,
   `ferry_arrivals.zero_total_weight_brings_no_guests`).
8. Keyword boats (guest info 2) go through the keyword slots, skip empty slots, and add per guest type either the stated
   number (kind 0) or `random % number` (other kinds). The guest total is the sum, replacing any earlier value in the output
   (`ferry_arrivals.keyword_list_fixed_and_random_numbers`, `ferry_arrivals.keyword_list_skips_empty_entries`). Slots
   beyond the number of guest types are never read.
9. Performance boats (guest info 3) size the crowd as the rating percentage times the boat's count,
   truncated. A result of zero becomes 2.
   The male share is the male intensity's part of the crowd, truncated, and the rest is female; inside a gender the crowd is
   split by the recent leavers' happiness averages, each type's number truncated (so the total can fall short of the crowd).
   When a gender has a crowd but all its averages are zero, a random weight is drawn per type of that gender; no draw happens
   for a gender with no crowd. When arrival weights are non-uniform, each type's share is scaled by its arrival weight inside
   its gender using fixed-point happiness (`ferry_arrivals.performance_weighted_split`,
   `ferry_arrivals.performance_with_zero_happiness_draws_weights`). Float rounding can cost one guest: a rating of 50 on a boat
   of count 4 brings 1 guest (`ferry.one_shot_removal_and_performance_rounding`).
10. A performance boat stores how many guests left since the last performance (happy plus unhappy) and how many arrive
    (`ferry.one_shot_removal_and_performance_rounding`: 4 and 1, `ferry_arrivals.performance_leavers_total_is_recorded`:
    7). After every delivered boat the happiness averages are reset (`ferry.one_shot_removal_and_performance_rounding`).
11. A guest leaving updates the running value of its type to the mean of the old value and the new happiness, and counts as
    a happy or unhappy leaver (`ferry.record_guest_leaving_halves_the_running_sum`).
12. The next-boat query returns the hour of the boat that comes soonest after "now" and sets its day; a daily boat whose hour
    has passed or is exactly now counts for tomorrow; with "today only" a boat on a later day gives -1; an empty schedule gives -1 and leaves
    the day output alone (`ferry.time_queries_exact_hour_and_future_day`).
13. The "boat time today" query lists, in schedule order, the boats that run on a day (once-boats of that day, daily
    boats, from-day boats started by then) and returns the hour of the one at the given index, -1 past the last; the
    maximum day value lists every boat (`ferry.time_queries_exact_hour_and_future_day`).
14. **Vehicle type choice and guest loading**: when a due boat is popped, the arrival spawns a `BOAT` if the map has at least
    one `WHARF` object and a `BUS` otherwise (`tests/l0_mod_arrival_steering.txt`). The vehicle follows the map's boat route.
    For each of the `numGuests` slots, the game draws `random % number of guest types` until it hits a type with remaining
    guests in the arrival, decrements that bucket, spawns the guest object at the route start, posts a delayed unload message,
    and fires `GuestArrived`. After all guests are loaded, the vehicle departs, a feedback line is posted, and `FerryArrived`
    or `BusArrived` fires.
15. **Mod arrival steering** (experimental):
    - Each guest type in `guests/<set>.json` (`obl.guest_set`) may set `"arrival_weight"` (integer `0`..`1000`, default `100`;
      `guest_set_load.arrival_weight`).
    - Mod world scripts may read and write `ArrivalWeight<TYPE>` (clamped to `0`..`1000`; writing the guest type's default clears
      the override) and `ArrivalBonus` (percent on the vehicle's guest count, clamped to `-100`..`500`, default `0`). Non-zero
      `ArrivalBonus` scales counts with integer truncation `count * (100 + bonus) / 100`, clamped to `0`..`300` (the vehicle
      capacity; `ferry_arrivals.arrival_bonus_scales_counts_and_caps`). Keyword boats apply the bonus to the running total in
      slot order, carrying fractional guests into the next slot. Performance boats scale the crowd before splitting it.
      Both settings stay in effect until a script writes a new value.
    - `ArrivalGenderBias` (clamped to `-100`..`100`, default `0`, saved like the others) scales the solo weight of the male types
      by `100 - bias` percent when positive, and of the female types by `100 + bias` percent when negative (rounded up, so a
      weight only reaches zero at the end of the range). A rating boat splits its crowd by the gender intensities scaled the same
      way; groups and keyword boats keep their configured types (`ferry_arrivals.gender_bias_excludes_the_other_gender_at_its_ends`,
      `ferry_arrivals.gender_bias_shifts_the_rating_split`).
    - Right after a boat is confirmed due and before its guest count and types are chosen, `OnEvent VehicleLoading` fires with
      `EventKey` `"FERRY"` or `"BUS"`, `EventObjectId` `-1`, and `EventValue` the boat's base `NumGuests` (`0` for keyword boats),
      so a script can adjust `ArrivalWeight<TYPE>`, `ArrivalBonus` or `ArrivalGenderBias` for that vehicle (`ferry_arrivals.before_arrival_adjusts_next_boat`,
      `tests/l0_mod_arrival_steering.txt`).
    - Overrides are sparse in saves (`world.arrival_weights`, `world.arrival_bonus`, `world.arrival_gender_bias`) and in the world hash (`ArrivalSteering`),
      omitted whenever unset so unmodded saves, replays and hashes stay unchanged (`world_script_host.arrival_steering_is_sparse`,
      `world_snapshot_model.arrival_steering_is_sparse`).

## Edge cases
- An hour that is not a number delivers nothing, writes nothing to the output and draws no random number; a boat whose
  hour is not a number sorts behind the others (`ferry.x87_unordered_schedule_and_no_write_due_check`; the name is
  historical).
- A saved cursor index past the end wraps around the ring of boats when loaded: with three boats, index 3 is "past the
  end", 4 is the first boat again and 5 the second; the "no cursor" value loads as no cursor
  (`ferry.lifecycle cursor index past the end wraps around the schedule ring`).

## Not covered by tests
- That daily and from-day boats stay in the schedule after delivery (they do in the code; no test asserts it).
- That a once-boat (0) whose day has not come is skipped like a from-day boat, and that daily boats are never skipped.
- That a performance crowd of 0 becomes 2 (every test runs at rating 50 and gets at least 1).
- That the happy and unhappy leaver counts are reset after every delivered boat (the code does; the tests check only the
  averages).
- `tests/ferry.txt` only checks that the schedule calls are made in a running game; it pins no rule.

## Tests
The [ferry unit tests](../../tests/unit/ferry_test.cpp) pin the schedule, guest count and type rules. The
[L0 arrival steering test](../../tests/l0_mod_arrival_steering.txt) checks the changed guest mix and count, the loading
event, and restoration from a save.
