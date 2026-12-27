#pragma once

namespace core {

    class EcsWorld;

    // 專責預設沙盒世界、空白宇宙創世與具象 3D 玄關大廳的初始實體生成
    class WorldSeeder {
    public:
        static void SeedDefaultWorld(EcsWorld& ecs);
        static void SeedConcreteLobby(EcsWorld& ecs);
        static void SeedBlankUniverse(EcsWorld& ecs);
    };

} // namespace core