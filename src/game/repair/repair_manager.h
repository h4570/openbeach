#pragma once

#include "game/repair/repair_state.h"
#include "game/world/work_area.h"

#include <cstdint>

namespace obl::repair {

// Registers the manager test drivers.
bool RegisterRepairTestDrivers();

namespace repair_facade {

// World construct and destruct (world_construct_subsystems.h, world_save.h DestructWorld): a plain `new`/`delete`.
repair::Manager* Create();
void Destroy(repair::Manager* manager);

void AddJob(repair::Manager* manager, int id, uint32_t priority);
void AddUrgentJob(repair::Manager* manager, int id);
// `area` is the searching mechanic's work area (docs/modding/reference/script-commands.md#staff-work-areas): jobs that are not urgent, and
// the plants to water, qualify only on its tiles.
void ScanJobs(repair::Manager* manager, repair::Scan* result, const float* point, int kind, const world::WorkArea* area = nullptr);
int FindJob(repair::Manager* manager, const float* point, int kind, uint32_t* typeOut, const world::WorkArea* area = nullptr);
int FindBetterJob(repair::Manager* manager, const float* point, int currentId, uint32_t* typeOut, const world::WorkArea* area = nullptr);
int FindWateringJob(repair::Manager* manager, const float* point, const world::WorkArea* area = nullptr);
void ClaimJob(repair::Manager* manager, int id, uint32_t urgent, uint32_t type);
void ReleaseJob(repair::Manager* manager, int id);
void OnRepairStarted(repair::Manager* manager, int id);
void ReturnJob(repair::Manager* manager, int id, uint32_t type);
int FindPlantToWater(repair::Manager* manager, const float* point, uint32_t radius);
int ClaimObject(repair::Manager* manager, int id, uint32_t* typeOut);
char GetJobStatus(repair::Manager* manager, int id);
int GetJobType(repair::Manager* manager, int id);
void RemoveJob(repair::Manager* manager, int id);
uint32_t CountUrgentJobs(repair::Manager* manager);

} // namespace repair_facade
} // namespace obl::repair
