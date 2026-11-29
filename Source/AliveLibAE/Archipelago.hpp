#pragma once

#include "../AliveLibCommon/FunctionFwd.hpp"
#include "../AliveLibCommon/relive_config.h"
#include <vector>
#include <string>
#include <set>

#if ARCHIPELAGO_CLIENT

enum class LevelIds : s16;

namespace Archipelago {

  // Public methods
  void Tick();
  int ItemCount(const char* name);
  void OnScreenChanged(LevelIds level, s16 path, s16 camera);
  void OnMudokonRescued(LevelIds level, s16 path, s8 zulag, s16 total, s32 id);
  void OnAbeEnteredPortal(LevelIds level, s16 path, s16 camera);
  void GoalComplete(LevelIds level, s16 path, s16 camera);
  void OnDoorUse(LevelIds level, s16 path, s8 zulag, s16 total, s32 id);
  bool IsLevelGateUnlocked(const char* name);
  bool FinalDoorOpen();
  std::set<std::pair<int, int>> CollectOpenLevelsAndPaths();

}

#endif