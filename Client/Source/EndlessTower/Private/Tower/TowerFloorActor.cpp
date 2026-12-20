#include "Tower/TowerFloorActor.h"

#include "Character/DummyTarget.h"
#include "CollisionQueryParams.h"
#include "Components/StaticMeshComponent.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "Managers/UIManager.h"
#include "Math/RandomStream.h"
#include "Misc/SecureHash.h"
#include "Tower/PortalActor.h"
#include "UObject/ConstructorHelpers.h"

ATowerFloorActor::ATowerFloorActor()
{
    PrimaryActorTick.bCanEverTick = false;

    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded())
    {
        BoxMesh = CubeMesh.Object;
    }
}

UStaticMeshComponent* ATowerFloorActor::AddBox(const FVector& RelativeCenter, const FVector& Size, const TCHAR* BaseName)
{
    if (BoxMesh == nullptr)
    {
        return nullptr;
    }

    UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(
        this,
        *FString::Printf(TEXT("%s_%d"), BaseName, Geometry.Num()));
    if (Box == nullptr)
    {
        return nullptr;
    }

    Box->SetMobility(EComponentMobility::Movable);
    Box->SetupAttachment(RootComponent);
    Box->RegisterComponent();
    Box->SetStaticMesh(BoxMesh);
    Box->SetRelativeLocation(RelativeCenter);
    // 引擎方块原始尺寸 100cm
    Box->SetRelativeScale3D(Size / 100.0f);
    Box->SetCollisionProfileName(TEXT("BlockAll"));

    Geometry.Add(Box);
    return Box;
}

void ATowerFloorActor::AddRoomWalls(const FVector& Center, float Width, float Depth, float WallHeight, float DoorGap, float Thickness, bool bDoorLeft, bool bDoorRight)
{
    const float SegmentY = FMath::Max(0.0f, (Depth - DoorGap) * 0.5f);
    const float OffsetY = DoorGap * 0.5f + SegmentY * 0.5f;

    // 左右墙沿 Y 展开；有走廊的一侧留门洞，没有的一侧整面封死（防止走出楼层坠空）
    if (bDoorLeft)
    {
        AddBox(Center + FVector(-Width * 0.5f, -OffsetY, WallHeight * 0.5f), FVector(Thickness, SegmentY, WallHeight), TEXT("Wall"));
        AddBox(Center + FVector(-Width * 0.5f, OffsetY, WallHeight * 0.5f), FVector(Thickness, SegmentY, WallHeight), TEXT("Wall"));
    }
    else
    {
        AddBox(Center + FVector(-Width * 0.5f, 0.0f, WallHeight * 0.5f), FVector(Thickness, Depth, WallHeight), TEXT("Wall"));
    }

    if (bDoorRight)
    {
        AddBox(Center + FVector(Width * 0.5f, -OffsetY, WallHeight * 0.5f), FVector(Thickness, SegmentY, WallHeight), TEXT("Wall"));
        AddBox(Center + FVector(Width * 0.5f, OffsetY, WallHeight * 0.5f), FVector(Thickness, SegmentY, WallHeight), TEXT("Wall"));
    }
    else
    {
        AddBox(Center + FVector(Width * 0.5f, 0.0f, WallHeight * 0.5f), FVector(Thickness, Depth, WallHeight), TEXT("Wall"));
    }

    // 前后墙沿 X 展开：整面封死，只留左右两个通向走廊的门
    AddBox(Center + FVector(0.0f, -Depth * 0.5f, WallHeight * 0.5f), FVector(Width, Thickness, WallHeight), TEXT("Wall"));
    AddBox(Center + FVector(0.0f, Depth * 0.5f, WallHeight * 0.5f), FVector(Width, Thickness, WallHeight), TEXT("Wall"));
}

void ATowerFloorActor::BuildFloor(int32 InFloorNumber, int32 InSeed)
{
    // 本地模式（bUseServerTower=False）：没有服务端参数，按 (Seed, Floor) 造一套等价参数，
    // 之后与服务端模式共用 BuildLayout，保证两条路径的布局算法完全一致。
    FTowerFloorParams Params;
    Params.FloorNumber = InFloorNumber;
    Params.FloorSeed = InSeed + InFloorNumber * 7919;
    Params.FloorType = 1;
    Params.RoomCount = 3;
    Params.PcgVersion = 1;

    // 房间尺寸与怪物数用同一种子但独立随机流，避免改变房间摇尺寸的序列
    FRandomStream LocalRng(Params.FloorSeed + 7919);
    Params.MonsterBudget = LocalRng.RandRange(3, 5);

    BuildLayout(Params);
}

void ATowerFloorActor::BuildFloorFromParams(const FTowerFloorParams& InParams)
{
    if (!InParams.IsValid())
    {
        UE_LOG(LogTemp, Error, TEXT("[TowerFloor] 服务端参数非法（floor=%d seed=%d），拒绝铺层"),
            InParams.FloorNumber, InParams.FloorSeed);
        return;
    }

    BuildLayout(InParams);
}

void ATowerFloorActor::BuildLayout(const FTowerFloorParams& Params)
{
    ActiveParams = Params;
    FloorNumber = Params.FloorNumber;
    Seed = Params.FloorSeed;

    Geometry.Reset();
    Dummies.Reset();
    RoomBounds.Reset();
    MonsterIds.Reset();
    LayoutDigest.Reset();
    Portal = nullptr;
    AliveDummies = 0;

    // 服务端字段可能在 0/缺失时被上层兜底，这里再守一道，绝不铺出 0 房间 / 0 假人
    if (Seed == 0)
    {
        Seed = 20261219 + FMath::Max(1, FloorNumber) * 7919;
        UE_LOG(LogTemp, Warning, TEXT("[TowerFloor] 种子为 0，回退默认种子 seed=%d"), Seed);
    }

    int32 NumRooms = Params.RoomCount;
    if (NumRooms <= 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TowerFloor] RoomCount=%d 非法，回退 3 间房"), Params.RoomCount);
        NumRooms = 3;
    }
    NumRooms = FMath::Clamp(NumRooms, 1, 12);

    int32 DummyCount = Params.MonsterBudget;
    if (DummyCount <= 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TowerFloor] MonsterBudget=%d 非法，回退 3 只怪"), Params.MonsterBudget);
        DummyCount = 3;
    }

    // 同一 (Seed, Floor) 必然得到同一布局；服务端模式下种子由 GenerateFloor 下发
    FRandomStream Rng(Seed);

    // 墙高 600：角色跳跃约 90cm，任何跳跃都翻不出去
    constexpr float WallHeight = 600.0f;
    constexpr float DoorGap = 300.0f;
    constexpr float WallThickness = 40.0f;
    constexpr float CorridorWidth = 300.0f;

    // 先把房间尺寸/走廊长度摇出来，才能让第一间房的中心正好落在原点
    TArray<float> RoomWidths;
    TArray<float> RoomDepths;
    TArray<float> CorridorLengths;
    RoomWidths.Reserve(NumRooms);
    RoomDepths.Reserve(NumRooms);
    for (int32 Index = 0; Index < NumRooms; ++Index)
    {
        RoomWidths.Add(Rng.FRandRange(900.0f, 1300.0f));
        RoomDepths.Add(Rng.FRandRange(900.0f, 1300.0f));
    }
    for (int32 Index = 0; Index < NumRooms - 1; ++Index)
    {
        CorridorLengths.Add(Rng.FRandRange(400.0f, 700.0f));
    }

    // 第一间房中心对齐塔层原点（不再以原点为墙边），出生点距墙 450–650cm
    float CursorX = -RoomWidths[0] * 0.5f;

    for (int32 RoomIndex = 0; RoomIndex < NumRooms; ++RoomIndex)
    {
        const float RoomWidth = RoomWidths[RoomIndex];
        const float RoomDepth = RoomDepths[RoomIndex];
        const FVector RoomCenter(CursorX + RoomWidth * 0.5f, 0.0f, 0.0f);

        // 地板
        AddBox(RoomCenter + FVector(0.0f, 0.0f, -10.0f), FVector(RoomWidth, RoomDepth, 20.0f), TEXT("Floor"));
        AddRoomWalls(RoomCenter, RoomWidth, RoomDepth, WallHeight, DoorGap, WallThickness, RoomIndex > 0, RoomIndex < NumRooms - 1);

        RoomBounds.Add(FBox(
            FVector(RoomCenter.X - RoomWidth * 0.5f, -RoomDepth * 0.5f, 0.0f),
            FVector(RoomCenter.X + RoomWidth * 0.5f, RoomDepth * 0.5f, WallHeight)));

        CursorX += RoomWidth;

        if (RoomIndex < NumRooms - 1)
        {
            const float CorridorLength = CorridorLengths[RoomIndex];
            const FVector CorridorCenter(CursorX + CorridorLength * 0.5f, 0.0f, 0.0f);

            AddBox(CorridorCenter + FVector(0.0f, 0.0f, -10.0f), FVector(CorridorLength, CorridorWidth, 20.0f), TEXT("CorridorFloor"));
            AddBox(CorridorCenter + FVector(0.0f, -(CorridorWidth * 0.5f + WallThickness * 0.5f), WallHeight * 0.5f),
                FVector(CorridorLength, WallThickness, WallHeight), TEXT("CorridorWall"));
            AddBox(CorridorCenter + FVector(0.0f, CorridorWidth * 0.5f + WallThickness * 0.5f, WallHeight * 0.5f),
                FVector(CorridorLength, WallThickness, WallHeight), TEXT("CorridorWall"));

            CursorX += CorridorLength;
        }
    }

    const FVector FirstCenter = RoomBounds[0].GetCenter();
    const FVector LastCenter = RoomBounds.Last().GetCenter();
    StartLocation = GetActorLocation() + FVector(FirstCenter.X, FirstCenter.Y, 120.0f);
    PortalLocation = GetActorLocation() + FVector(LastCenter.X, LastCenter.Y, 0.0f);

    // 出生点若与其它碰撞体（地图自带墙体/地面）重叠，逐级抬高，避免卡墙/卡地板
    if (UWorld* World = GetWorld())
    {
        FCollisionQueryParams SpawnQueryParams(SCENE_QUERY_STAT(FloorSpawnCheck), false, this);
        const FCollisionShape Capsule = FCollisionShape::MakeCapsule(42.0f, 96.0f);
        for (int32 Attempt = 0; Attempt < 8; ++Attempt)
        {
            if (!World->OverlapBlockingTestByChannel(StartLocation, FQuat::Identity, ECC_Pawn, Capsule, SpawnQueryParams))
            {
                break;
            }

            StartLocation.Z += 100.0f;
            UE_LOG(LogTemp, Warning, TEXT("[TowerFloor] 出生点被碰撞体占用，抬高至 Z=%.0f"), StartLocation.Z);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TowerFloor] 出生点 (%.0f, %.0f, %.0f)，距最近墙 %.0fcm"),
        StartLocation.X, StartLocation.Y, StartLocation.Z, GetDistanceToNearestWall(StartLocation));

    SpawnDummies(Rng, DummyCount);
    AliveDummies = Dummies.Num();

    // 布局摘要要在怪物落位之后算（摘要含怪物 id 与站位）
    LayoutDigest = ComputeLayoutDigest();

    UE_LOG(LogTemp, Log, TEXT("[TowerFloor] 第 %d 层生成完成: seed=%d, 房间=%d, 假人=%d, 组件=%d, digest=%s"),
        FloorNumber, Seed, RoomBounds.Num(), Dummies.Num(), Geometry.Num(), *LayoutDigest);
}

FString ATowerFloorActor::ComputeLayoutDigest() const
{
    // 规范化串：v1|floor|seed|rooms=..|r{i}=minX,minY,maxX,maxY|m{i}=id@x,y
    // 服务端只保存摘要，ReportFloorLayout 与 SubmitCombatResult 必须与这里完全一致。
    FString Canonical = FString::Printf(TEXT("v1|%d|%d|rooms=%d"), FloorNumber, Seed, RoomBounds.Num());

    for (int32 Index = 0; Index < RoomBounds.Num(); ++Index)
    {
        const FBox& Room = RoomBounds[Index];
        Canonical += FString::Printf(TEXT("|r%d=%.1f,%.1f,%.1f,%.1f"),
            Index, Room.Min.X, Room.Min.Y, Room.Max.X, Room.Max.Y);
    }

    for (int32 Index = 0; Index < Dummies.Num(); ++Index)
    {
        const ADummyTarget* Dummy = Dummies[Index];
        if (Dummy == nullptr)
        {
            continue;
        }

        const FVector Location = Dummy->GetActorLocation();
        const int32 MonsterId = MonsterIds.IsValidIndex(Index) ? MonsterIds[Index] : 0;
        Canonical += FString::Printf(TEXT("|m%d=%d@%.1f,%.1f"), Index, MonsterId, Location.X, Location.Y);
    }

    return FString::Printf(TEXT("md5:%s"), *FMD5::HashAnsiString(*Canonical));
}

void ATowerFloorActor::SpawnDummies(FRandomStream& Rng, int32 DummyCount)
{
    UWorld* World = GetWorld();
    if (World == nullptr || RoomBounds.Num() == 0)
    {
        return;
    }

    const FVector RelativeStart = StartLocation - GetActorLocation();

    for (int32 Index = 0; Index < DummyCount; ++Index)
    {
        FVector RelativeLocation = FVector::ZeroVector;

        // 重试几次，避开出生点（避免玩家和假人重叠）
        for (int32 Attempt = 0; Attempt < 8; ++Attempt)
        {
            const int32 RoomIndex = Rng.RandRange(0, RoomBounds.Num() - 1);
            const FBox& Room = RoomBounds[RoomIndex];

            RelativeLocation = FVector(
                Rng.FRandRange(Room.Min.X + 250.0f, Room.Max.X - 250.0f),
                Rng.FRandRange(Room.Min.Y + 250.0f, Room.Max.Y - 250.0f),
                90.0f);

            if (FVector::Dist2D(RelativeLocation, RelativeStart) > 350.0f)
            {
                break;
            }
        }

        FActorSpawnParameters SpawnParams;
        SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

        ADummyTarget* Dummy = World->SpawnActor<ADummyTarget>(
            ADummyTarget::StaticClass(),
            GetActorLocation() + RelativeLocation,
            FRotator::ZeroRotator,
            SpawnParams);

        if (Dummy)
        {
            Dummy->SetOwningFloor(this);
            Dummies.Add(Dummy);

            // 怪物 id 从服务端下发的池子里取；本地模式没有池子，用层号派生的占位 id
            const int32 MonsterId = ActiveParams.MonsterPool.Num() > 0
                ? ActiveParams.MonsterPool[Rng.RandRange(0, ActiveParams.MonsterPool.Num() - 1)]
                : (1000 + FloorNumber * 10 + Rng.RandRange(0, 9));
            MonsterIds.Add(MonsterId);
        }
    }
}

void ATowerFloorActor::NotifyDummyDefeated(ADummyTarget* Dummy)
{
    --AliveDummies;

    UE_LOG(LogTemp, Log, TEXT("[TowerFloor] 第 %d 层剩余假人: %d"), FloorNumber, FMath::Max(0, AliveDummies));

    if (AliveDummies <= 0)
    {
        SpawnPortal();
    }
}

void ATowerFloorActor::SpawnPortal()
{
    if (Portal != nullptr)
    {
        return;
    }

    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return;
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    Portal = World->SpawnActor<APortalActor>(
        APortalActor::StaticClass(),
        PortalLocation,
        FRotator::ZeroRotator,
        SpawnParams);

    UE_LOG(LogTemp, Log, TEXT("[TowerFloor] 第 %d 层清空，传送门已生成: %s"), FloorNumber, Portal ? TEXT("成功") : TEXT("失败"));

    if (UEndlessTowerGameInstance* GameInstance = Cast<UEndlessTowerGameInstance>(GetGameInstance()))
    {
        if (UUIManager* UIManager = GameInstance->GetUIManager())
        {
            UIManager->ShowSuccess(FString::Printf(TEXT("第 %d 层已清空，传送门已开启"), FloorNumber), 2.5f);
        }
    }
}

void ATowerFloorActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    for (const TObjectPtr<ADummyTarget>& Dummy : Dummies)
    {
        if (Dummy)
        {
            Dummy->Destroy();
        }
    }
    Dummies.Reset();

    if (Portal)
    {
        Portal->Destroy();
        Portal = nullptr;
    }

    Super::EndPlay(EndPlayReason);
}

float ATowerFloorActor::GetDistanceToNearestWall(const FVector& WorldLocation) const
{
    const FVector Relative = WorldLocation - GetActorLocation();

    float Best = -1.0f;
    for (const FBox& Room : RoomBounds)
    {
        if (Relative.X < Room.Min.X || Relative.X > Room.Max.X ||
            Relative.Y < Room.Min.Y || Relative.Y > Room.Max.Y)
        {
            continue;
        }

        const float DistX = FMath::Min(Relative.X - Room.Min.X, Room.Max.X - Relative.X);
        const float DistY = FMath::Min(Relative.Y - Room.Min.Y, Room.Max.Y - Relative.Y);
        const float Dist = FMath::Min(DistX, DistY);
        Best = (Best < 0.0f) ? Dist : FMath::Min(Best, Dist);
    }

    return Best;
}
