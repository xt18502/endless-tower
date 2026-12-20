#pragma once

#include "CoreMinimal.h"
#include "TowerFloorParams.generated.h"

/**
 * 服务端下发的塔层生成参数（tower_climb.proto GenerateFloorResponse 的客户端投影）。
 *
 * D-04 口径：服务端只给种子与生成参数（房间数、怪物池、预算），塔层布局由客户端本地 PCG 生成；
 *  - ParamsDigest 必须原样回传 BeginCombat，服务端比对后判 4001；
 *  - 布局摘要（md5:<hex>）由客户端按实际布局算出，ReportFloorLayout 登记一次，
 *    SubmitCombatResult 再带一次，两次不一致判 4003。
 */
USTRUCT(BlueprintType)
struct ENDLESSTOWER_API FTowerFloorParams
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 FloorNumber = 0;

    /** 1 普通；2 精英；3 BOSS；4 赛季 */
    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 FloorType = 1;

    /** 确定性随机种子：同一 (params_digest, floor_seed) 必须生成同一布局 */
    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 FloorSeed = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 RoomCount = 0;

    /** 怪物数量上限（本层放多少只） */
    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 MonsterBudget = 0;

    /** 怪物池：只给池子，站位由客户端决定 */
    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    TArray<int32> MonsterPool;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    TArray<int32> ItemPool;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 EliteCount = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 BossId = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 Difficulty = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 EnvironmentId = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 RecommendedPower = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 PcgVersion = 0;

    /** 相对玩家等级的难度偏移（百分比，-15 ~ +15） */
    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    int32 DifficultyDelta = 0;

    /** BeginCombat 必须原样回传的参数摘要 */
    UPROPERTY(BlueprintReadOnly, Category = "Tower|Floor")
    FString ParamsDigest;

    bool IsValid() const
    {
        return FloorNumber > 0 && FloorSeed != 0;
    }
};
