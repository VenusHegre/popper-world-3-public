#include "core/WorldSeeder.h"
#include "core/CosmologicalTime.h"
#include "core/EcsWorld.h"

namespace core {

    void WorldSeeder::SeedConcreteLobby(EcsWorld& ecs) {
        ecs.ClearAll();
        ecs.StepTick(0, 0.0);
    }

    void WorldSeeder::SeedBlankUniverse(EcsWorld& ecs) {
        ecs.ClearAll();
        ecs.SetJulianDay(CosmologicalTimeMapper::YearsAgoToJulianDay(CosmologicalTimeMapper::kBigBangYearsAgo));
        ecs.StepTick(0, 0.0);
    }

    void WorldSeeder::SeedDefaultWorld(EcsWorld& ecs) {
        ecs.ClearAll();
        ecs.StepTick(0, 0.0);
    }

} // namespace core
