#include "Archipelago.hpp"
#include "logger.hpp"
#include "Abe.hpp"
#include "PathData.hpp"
#include "BaseBomb.hpp"
#include "Map.hpp"
#include "PauseMenu.hpp"
#include "DebugHelpers.hpp"
#include "QuikSave.hpp"
#include "PsxDisplay.hpp"
#include "BaseGameObject.hpp"
#include "stdlib.hpp"

#include <cstdio>
#include <set>
#include <string>
#include <iostream>
#include <chrono>
#include <utility>

#if ARCHIPELAGO_CLIENT

namespace {

    // Use the debug message to display when keys are needed etc
    struct Message {
        std::string mText; u32 mExpiresAtFrame;
    };
    std::vector<Message> sMessages;
    constexpr u32 kMessageFrames = 150;
    constexpr size_t kMaxMessages = 4;
    constexpr size_t kMaxMessageLength = 70;

    struct GatewayDoor {
        LevelIds level;
        s16 path;
        s16 camera;
        const char* key;
    };

    const GatewayDoor kGatewayDoors[] = {
        {
            LevelIds::eFeeCoDepot_5,
            2,
            3,
            "Slig Barracks Key"
        },
        {
            LevelIds::eFeeCoDepot_5,
            2,
            4,
            "Bonewerkz Key"
        },
        {
            LevelIds::eFeeCoDepot_5,
            2,
            9,
            "Soulstorm Brewery Key"
        }
    };

    const char* kEventLogFile = "archipelago_events.jsonl";
    const char* kUnlocksFile = "archipelago_unlocks.txt";
    const char* kEventsFile = "archipelago_events.txt";
    const char* kVisitedFile = "archipelago_visited.txt";

    std::map<std::string, int> unlocks;
    std::map<int, Archipelago::VisitedLevel> sVisited;
    int frameCount = 0;
    int sMudokonsRequired = 0;
    int sLevelKeys = 0;
    bool sAbeWasDead = false;
    std::time_t lastDeathTime = 0;
    static long long sLastKillHandled = 0;

    // Level select specific variables
    bool sVisitedLoaded = false;

    bool sPending = false;
    LevelIds sPendingLevel = LevelIds::eNone;
    s16 sPendingPath = 0;
    s16 sLastPath = 0;
    u32 sPendingSinceFrame = 0;

    int VisitKey(int level, int path)
    {
        return (level << 8) | path;
    }

    bool AbeIsDead()
    {
        return sActiveHero_5C1B68 && sActiveHero_5C1B68->field_106_current_motion == eAbeMotions::Motion_57_Dead_4589A0;
    }

    bool InGameplay()
    {
        const LevelIds level = gMap_5C3030.field_0_current_level;
        return sActiveHero_5C1B68
            && level != LevelIds::eMenu_0
            && level != LevelIds::eCredits_16
            && level != LevelIds::eNone;
    }

    bool AbeIsStandingStill()
    {
        return sActiveHero_5C1B68
            && sActiveHero_5C1B68->field_106_current_motion == eAbeMotions::Motion_0_Idle_44EEB0
            && sActiveHero_5C1B68->field_100_pCollisionLine != nullptr;
    }

    void LoadVisited()
    {
        if (sVisitedLoaded)
        {
            return;
        }
        sVisitedLoaded = true;
        if (FILE* file = std::fopen(kVisitedFile, "r"))
        {
            char line[128];
            while (std::fgets(line, sizeof(line), file))
            {
                Archipelago::VisitedLevel v = {};
                int full = 1;
                if (std::sscanf(line, "%d %d %d %d %d %d", &v.level, &v.path, &v.camera, &v.x, &v.y, &full) == 6)
                {
                    v.fullScale = full != 0;
                    sVisited[VisitKey(v.level, v.path)] = v;
                }
            }
            std::fclose(file);
        }
    }

    void SaveVisitedLine(const Archipelago::VisitedLevel& v)
    {
        if (FILE* file = std::fopen(kVisitedFile, "ab"))
        {
            std::fprintf(file, "%d %d %d %d %d %d\n", v.level, v.path, v.camera, v.x, v.y, v.fullScale ? 1 : 0);
            std::fclose(file);
        }
    }

    void AddMessage(std::string text)
    {
        if (text.size() > kMaxMessageLength)
        {
            text.resize(kMaxMessageLength);
        }
        for (Message& m : sMessages)
        {
            if (m.mText == text)
            {
                m.mExpiresAtFrame = sGnFrame_5C1B84 + kMessageFrames;
                return;
            }
        }
        sMessages.push_back({
            std::move(text),
            sGnFrame_5C1B84 + kMessageFrames
        });
        if (sMessages.size() > kMaxMessages)
        {
            sMessages.erase(sMessages.begin());
        }
    }

    void DrawMessages()
    {
        // Remove old messages at their expire frame
        sMessages.erase(
            std::remove_if(
                sMessages.begin(), 
                sMessages.end(),
                [](const Message& m) {
                    return sGnFrame_5C1B84 > m.mExpiresAtFrame;
                }
            ),
            sMessages.end()
        );
        for (const Message& m : sMessages)
        {
            DebugFont_Printf_4F8B60(0, "%s\n", m.mText.c_str());
        }
    }

    const char* PossessionName(AETypes type)
    {
        switch (type)
        {
            case AETypes::eSlig_125:
                return "slig";
            case AETypes::eFlyingSlig_54:
                return "flying_slig";
            case AETypes::eCrawlingSlig_26:
                return "crawling_slig";
            case AETypes::eGlukkon_67:
                return "glukkon";
            case AETypes::eParamite_96:
                return "paramite";
            case AETypes::eScrab_112:
                return "scrab";
            default:
                return nullptr;
        }
    }
}

namespace Archipelago {

    std::vector<std::string> ReadEventLog()
    {
        std::vector<std::string> events;
        if (FILE* file = std::fopen(kEventLogFile, "r"))
        {
            char line[256];
            while (std::fgets(line, sizeof(line), file))
            {
                events.push_back(std::string(line));
            }
            std::fclose(file);
        }
        return events;
    }

    void WriteEventLog(const char* event)
    {
        if (FILE* file = std::fopen(kEventLogFile, "ab"))
        {
            fprintf(file, "%s\n", event);
            fclose(file);
        }
    }

    int ItemCount(const char* name)
    {
        const auto it = unlocks.find(name);
        return it == unlocks.end() ? 0 : it->second;
    }

    void BuildKeySet()
    {
        std::map<std::string, int> fresh;
        int freshRequired = 0;
        int freshLevelKeys = 0;
        if (FILE* file = std::fopen(kUnlocksFile, "r"))
        {
            char line[256];
            while (std::fgets(line, sizeof(line), file))
            {
                std::string name = line;
                const auto first = name.find_first_not_of(" \t\r\n");
                if (first == std::string::npos)
                {
                    continue;
                }
                // Check for a mudokons_required line, it will have an =
                if (name.find('=') != std::string::npos)
                {
                    const auto pos = name.find('=');
                    if (pos != std::string::npos)
                    {
                        const std::string key = name.substr(0, pos);
                        const std::string value = name.substr(pos + 1);
                        if (key == "mudokons_required")
                        {
                            freshRequired = std::stoi(value);
                        }
                        else if (key == "level_keys")
                        {
                            freshLevelKeys = std::stoi(value);
                        }
                    }
                    continue;
                }
                name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
                if (fresh.find(name) != fresh.end()) {
                    fresh[name]++;
                } else {
                    fresh[name] = 1;
                }
            }
            std::fclose(file);
        }
        if (fresh != unlocks)
        {
            unlocks.swap(fresh);
            LOG_INFO("Unlocks changed (" << unlocks.size() << ")");
        }
        if (freshRequired != sMudokonsRequired)
        {
            sMudokonsRequired = freshRequired;
            LOG_INFO("Mudokons required changed (" << sMudokonsRequired << ")");
        }
        if (freshLevelKeys != sLevelKeys)
        {
            sLevelKeys = freshLevelKeys;
            LOG_INFO("Level keys changed (" << sLevelKeys << ")");
        }
    }

    bool DeathlinkReceived()
    {
        // Implement the logic to check if a deathlink has been received in the last 15 seconds
        // 
        if (FILE* file = std::fopen(kEventsFile, "rb"))
        {
            char line[256];
            std::time_t t;
            while (std::fgets(line, sizeof(line), file))
            {
                std::sscanf(line, "kill %lld", &t);
                const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                if (t > sLastKillHandled &&  nowMs - t <= 15000)
                {
                    std::fclose(file);
                    sLastKillHandled = t;
                    return true;
                }
            }
            std::fclose(file);
        }
        return false;
    }

    void Tick()
    {
        frameCount++;

        // Check to see if Abe is dead
        const bool dead = AbeIsDead();

        // Draw any Archi messages on screen
        DrawMessages();

        if (frameCount == 30)
        {
            BuildKeySet();

            // Check for a deathlink in the last 15 seconds, ensure Abe is not dead
            // and ensure we're in a level
            if (DeathlinkReceived() && !dead && InGameplay()) 
            {
                if (auto* pBomb = ae_new<BaseBomb>())
                {
                    pBomb->ctor_423E70(sActiveHero_5C1B68->field_B8_xpos, sActiveHero_5C1B68->field_BC_ypos, 0, sActiveHero_5C1B68->field_CC_sprite_scale);
                }
            }

            // Reset to zero so the frame count never gets huge during a long session
            frameCount = 0;
        }

        if (dead && !sAbeWasDead && InGameplay())
        {
            char buffer[160] = {};

            std::snprintf(
                buffer,
                sizeof(buffer),
                "{\"event\": \"abe_died\"}"
            );
            WriteEventLog(buffer);
        }
        sAbeWasDead = dead;

        // Record Abe's x,y position for reloading later
        // need to also consider the file when someone starts a new
        // seed
        if (sPending)
            {
                const bool stillThere = static_cast<int>(gMap_5C3030.field_0_current_level) == static_cast<int>(sPendingLevel)
                     && gMap_5C3030.field_2_current_path == sPendingPath;
                // Check we can record the level, if not then bail it out
                const bool levelAllowed = LevelAllowed(sPendingLevel);
                if (!stillThere || !levelAllowed || sGnFrame_5C1B84 - sPendingSinceFrame > 900)
                {
                    sPending = false;
                }
                else if (InGameplay() && AbeIsStandingStill())
                {
                    Archipelago::VisitedLevel v = {};
                    v.level = static_cast<int>(sPendingLevel);
                    v.path = sPendingPath;
                    v.camera = gMap_5C3030.field_4_current_camera;
                    v.x = FP_GetExponent(sActiveHero_5C1B68->field_B8_xpos);
                    v.y = FP_GetExponent(sActiveHero_5C1B68->field_BC_ypos);
                    v.fullScale = sActiveHero_5C1B68->field_CC_sprite_scale == FP_FromDouble(1.0);
                    sVisited[VisitKey(v.level, v.path)] = v;
                    SaveVisitedLine(v);
                    sPending = false;
                }
            }
    }

    void OnScreenChanged(LevelIds level, s16 path)
    {
        static LevelIds sLastLevel = LevelIds::eNone;
        if (level == sLastLevel && path == sLastPath)
        {
            return;
        }
        sLastLevel = level;
        sLastPath = path;

        sPending = false;
        if (level == LevelIds::eMenu_0 || level == LevelIds::eCredits_16 || level == LevelIds::eNone)
        {
            return;
        }

        LoadVisited();
        if (sVisited.count(VisitKey(static_cast<int>(level), path)) == 0)
        {
            sPending = true;
            sPendingLevel = level;
            sPendingPath = path;
            sPendingSinceFrame = sGnFrame_5C1B84;
        }
    }

    void OnMudokonRescued(LevelIds level, s16 path, s8 zulag, s16 total, s32 id)
    {
        char buffer[160] = {};

        std::snprintf(
            buffer,
            sizeof(buffer),
            "{\"event\": \"rescue\", \"level\": %u, \"path\": %d, \"zulag\": %d, \"total\": %d, \"id\": %d}",
            static_cast<int>(level), path, zulag, total, id
        );

        WriteEventLog(buffer);
    }

    void OnAbeEnteredPortal(LevelIds level, s16 path, s16 camera)
    {
        char buffer[160] = {};

        std::snprintf(
            buffer,
            sizeof(buffer),
            "{\"event\": \"abe_entered_portal\", \"level\": %u, \"path\": %d, \"camera\": %d}",
            static_cast<int>(level), path, camera
        );

        WriteEventLog(buffer);
    }

    void GoalComplete(LevelIds level, s16 path, s16 camera)
    {
        char buffer[160] = {};

        std::snprintf(
            buffer,
            sizeof(buffer),
            "{\"event\": \"goal_completed\", \"level\": %u, \"path\": %d, \"camera\": %d}",
            static_cast<int>(level), path, camera
        );

        WriteEventLog(buffer);
    }

    bool IsLevelGateUnlocked(const char* name)
    {
        return unlocks.find(name) != unlocks.end();
    }

    bool FinalDoorOpen()
    {
        return sMudokonsRequired <= 0 || ItemCount("Mudokon") >= sMudokonsRequired;
    }

    const std::map<int, VisitedLevel> VisitedLevels()
    {
        LoadVisited();
        std::map<int, VisitedLevel> uniqueLevels;
        for (const auto& entry : sVisited)
        {
            const VisitedLevel& visit = entry.second;
            uniqueLevels[visit.level] = visit;
        }
        return uniqueLevels;
    }

    const std::map<int, VisitedLevel> VisitedPaths(const VisitedLevel& visit)
    {
        LoadVisited();
        std::map<int, VisitedLevel> uniquePaths;
        for (const auto& entry : sVisited)
        {
            const VisitedLevel& pathVisit = entry.second;
            if (pathVisit.level == visit.level)
            {
                uniquePaths[pathVisit.path] = pathVisit;
            }
        }
        return uniquePaths;
    }

    // Label each key for each level, technically you need all the previous keys
    // as well, however the game is pretty linear so we can safely just check
    // the key for the current level
    const char* KeyForLevel(LevelIds level)
    {
        switch (level)
        {
            case LevelIds::eMudancheeVault_4:
            case LevelIds::eMudancheeVault_Ender_7:
                return "Mudanchee Vault Key";
            case LevelIds::eMudomoVault_3:
            case LevelIds::eMudomoVault_Ender_11:
                return "Mudomo Vault Key";
            case LevelIds::eFeeCoDepot_5:
            case LevelIds::eFeeCoDepot_Ender_12:
                return "FeeCo Depot Key";
            case LevelIds::eBarracks_6:
            case LevelIds::eBarracks_Ender_13:
                return "Slig Barracks Key";
            case LevelIds::eBonewerkz_8:
            case LevelIds::eBonewerkz_Ender_14:
                return "Bonewerkz Key";
            case LevelIds::eBrewery_9:
            case LevelIds::eBrewery_Ender_10:
                return "Soulstorm Brewery Key";
            default:
                return nullptr;
        }
    }

    // Do we have the key? This won't actively block you, however
    // it will not record for the level selector, the idea being that
    // secret areas set in the levels gated with a key should continue working
    // as normal, accessing a secret area will require using the level select
    // to go to the level that the secret area lives in.
    bool LevelAllowed(LevelIds level)
    {
        const char* key = KeyForLevel(level);
        return !sLevelKeys || key == nullptr || ItemCount(key) != 0;
    }

    bool IsDestinationLocked(LevelIds toLevel)
    {
        if (!sLevelKeys)
        {
            return false;
        }
        // For the level special cases, run this function to close the doors
        for (const GatewayDoor& g : kGatewayDoors)
        {
            if (gMap_5C3030.field_0_current_level == g.level
                && gMap_5C3030.field_2_current_path == g.path
                && gMap_5C3030.field_4_current_camera == g.camera)
            {
                return ItemCount(g.key) == 0;
            }
        }
        if (toLevel == gMap_5C3030.field_0_current_level)
        {
            return false;
        }
        return !LevelAllowed(toLevel);
    }

    void OnLockedDoorTried(LevelIds level)
    {
        LOG_INFO("Locked door tried for level " << static_cast<int>(level));
        const char* key = KeyForLevel(level);
        AddMessage(key ? std::string("Locked: needs ") + key : std::string("Locked"));
    }

    LevelIds WellDestination(const Path_WellExpress* pExpress)
    {
        const bool enabled = SwitchStates_Get_466020(pExpress->field_2_switch_id) != 0;
        return enabled ? pExpress->field_24_enabled_well_level : pExpress->field_1C_disabled_well_level;
    }

    void OnPossessed(AETypes type)
    {
        const char* name = PossessionName(type);
        if (!name)
        {
            return;
        }

        static std::set<std::tuple<int, int, int>> sSent;
        const int level = static_cast<int>(gMap_5C3030.field_0_current_level);
        const int path = gMap_5C3030.field_2_current_path;
        if (!sSent.insert({
            static_cast<int>(type),
            level,
            path
        }).second)
        {
            return;
        }

        char_type buffer[160] = {};
        std::snprintf(
            buffer,
            sizeof(buffer),
            "{\"event\": \"possess\", \"type\": \"%s\", \"level\": %d, \"path\": %d}", name, level, path
        );
        WriteEventLog(buffer);
    }

    s32 ChantFrames(s32 vanillaFrames)
    {
        // Increase the chant speed by 2x
        constexpr s32 kChantSpeed = 2;
        return (vanillaFrames + kChantSpeed - 1) / kChantSpeed;
    }

}

#endif