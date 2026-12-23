#pragma once

#include "CoreMinimal.h"

// 8005 SeasonService 的客户端结构（由 season.proto 映射，禁止手写网络结构体）

struct FSeasonInfo
{
    uint32 SeasonID = 0;
    FString SeasonName;
    // Unix 秒
    uint64 StartTime = 0;
    uint64 EndTime = 0;
    bool bActive = false;
};

struct FSeasonTaskInfo
{
    uint32 TaskID = 0;
    FString TaskName;
    uint32 TaskType = 0;
    uint32 TargetValue = 0;
    uint32 Progress = 0;
    bool bCompleted = false;
};

struct FLeaderboardEntry
{
    uint64 SteamID = 0;
    FString PlayerName;
    uint32 Rank = 0;
    uint32 FloorReached = 0;
    uint32 Score = 0;
};
