#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "Tower/TowerFloorParams.h"
#include "TowerFloorActor.generated.h"

class ADummyTarget;
class APortalActor;
class UStaticMeshComponent;
class UStaticMesh;

/**
 * 一层塔的可玩布局：按 (TowerSeed, FloorNumber) 确定性生成房间 + 走廊（引擎方块），
 * 在房间里放 3–5 个假人，全部击败后在末房间生成传送门。
 *
 * 布局用 FRandomStream(Seed + FloorNumber * 7919)，同一 seed 与层号结果完全一致。
 */
UCLASS()
class ENDLESSTOWER_API ATowerFloorActor : public AActor
{
    GENERATED_BODY()

public:
    ATowerFloorActor();

    void BuildFloor(int32 InFloorNumber, int32 InSeed);

    /** 服务端模式：按 GenerateFloor 下发的参数铺层（房间数/怪物预算/怪物池由服务端决定） */
    void BuildFloorFromParams(const FTowerFloorParams& InParams);

    /** 本层布局摘要（md5:<hex>）：ReportFloorLayout 登记、SubmitCombatResult 回传 */
    const FString& GetLayoutDigest() const { return LayoutDigest; }

    /** 本层实际生成的怪物 id（按生成顺序），SubmitCombatResult 的 defeated_monster_ids 用它 */
    const TArray<int32>& GetMonsterIds() const { return MonsterIds; }

    /** 本层玩家出生点（世界坐标） */
    FVector GetStartLocation() const { return StartLocation; }

    /** 到最近墙面的水平距离（不在任何房间内时返回 -1），用于出生诊断 */
    float GetDistanceToNearestWall(const FVector& WorldLocation) const;

    void NotifyDummyDefeated(ADummyTarget* Dummy);

    int32 GetFloorNumber() const { return FloorNumber; }
    int32 GetAliveDummyCount() const { return AliveDummies; }

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    UStaticMeshComponent* AddBox(const FVector& RelativeCenter, const FVector& Size, const TCHAR* BaseName);
    void AddRoomWalls(const FVector& Center, float Width, float Depth, float WallHeight, float DoorGap, float Thickness, bool bDoorLeft, bool bDoorRight);

    /** 布局主体：本地模式与服务端模式共用，随机流只取 FloorSeed */
    void BuildLayout(const FTowerFloorParams& Params);
    void SpawnDummies(FRandomStream& Rng, int32 DummyCount);
    void SpawnPortal();
    FString ComputeLayoutDigest() const;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Geometry;

    UPROPERTY()
    TArray<TObjectPtr<ADummyTarget>> Dummies;

    UPROPERTY()
    TObjectPtr<APortalActor> Portal;

    UPROPERTY()
    TObjectPtr<UStaticMesh> BoxMesh;

    int32 FloorNumber = 1;
    int32 Seed = 0;
    int32 AliveDummies = 0;

    FVector StartLocation = FVector::ZeroVector;
    FVector PortalLocation = FVector::ZeroVector;

    /** 每个房间的世界 XY 范围 + 高度，用于放怪与传送门 */
    TArray<FBox> RoomBounds;

    /** 服务端下发的本层参数（本地模式下 FloorType/ParamsDigest 为空） */
    FTowerFloorParams ActiveParams;

    /** 本层布局摘要，BuildLayout 结束时算好，供网络层登记/结算回传 */
    FString LayoutDigest;

    /** 本层实际生成的怪物 id（按生成顺序） */
    TArray<int32> MonsterIds;
};
