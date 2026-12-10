#pragma once

#include "../AliveLibCommon/FunctionFwd.hpp"
#include "../AliveLibCommon/relive_config.h"
#include "BaseGameObject.hpp"
#include "Map.hpp"
#include <vector>
#include <string>
#include <set>
#include <utility>

#if ARCHIPELAGO_CLIENT

enum class LevelIds : s16;

namespace Archipelago {

    struct VisitedLevel
    {
        int level;
        int path;
        int camera;
        int x;
        int y;
        bool fullScale;
    };

    const std::map<int, VisitedLevel> VisitedLevels();
    const std::map<int, VisitedLevel> VisitedPaths(const VisitedLevel& visit);

    // Public methods
    void Tick();
    int ItemCount(const char* name);
    void OnScreenChanged(LevelIds level, s16 path);
    void OnMudokonRescued(LevelIds level, s16 path, s8 zulag, s16 total, s32 id);
    void OnAbeEnteredPortal(LevelIds level, s16 path, s16 camera);
    void GoalComplete(LevelIds level, s16 path, s16 camera);
    void OnDoorUse(LevelIds level, s16 path, s8 zulag, s16 total, s32 id);
    bool IsLevelGateUnlocked(const char* name);
    bool FinalDoorOpen();

    // Level lock methods
    const char* KeyForLevel(LevelIds level);
    bool LevelAllowed(LevelIds level);
    bool IsDestinationLocked(LevelIds toLevel);
    void OnLockedDoorTried(LevelIds toLevel);
    LevelIds WellDestination(const Path_WellExpress* pExpress);

    // Enemies as items checks
    void OnPossessed(AETypes type);
    s32 ChantFrames(s32 vanillaFrames);

}

#endif