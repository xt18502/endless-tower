#include "Tower/TowerFloorActor.h"

#include "Character/DummyTarget.h"
#include "Components/StaticMeshComponent.h"
#include "EndlessTowerGameInstance.h"
#include "Engine/World.h"
#include "Managers/UIManager.h"
#include "Math/RandomStream.h"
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
    FloorNumber = InFloorNumber;
    Seed = InSeed;

    Geometry.Reset();
    Dummies.Reset();
    RoomBounds.Reset();
    Portal = nullptr;
    AliveDummies = 0;

    // 同一 (Seed, Floor) 必然得到同一布局
    FRandomStream Rng(InSeed + InFloorNumber * 7919);

    constexpr int32 NumRooms = 3;
    constexpr float WallHeight = 320.0f;
    constexpr float DoorGap = 300.0f;
    constexpr float WallThickness = 40.0f;
    constexpr float CorridorWidth = 300.0f;

    float CursorX = 0.0f;

    for (int32 RoomIndex = 0; RoomIndex < NumRooms; ++RoomIndex)
    {
        const float RoomWidth = Rng.FRandRange(900.0f, 1300.0f);
        const float RoomDepth = Rng.FRandRange(900.0f, 1300.0f);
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
            const float CorridorLength = Rng.FRandRange(400.0f, 700.0f);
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

    const int32 DummyCount = Rng.RandRange(3, 5);
    SpawnDummies(Rng, DummyCount);
    AliveDummies = Dummies.Num();

    UE_LOG(LogTemp, Log, TEXT("[TowerFloor] 第 %d 层生成完成: seed=%d, 房间=%d, 假人=%d, 组件=%d"),
        FloorNumber, Seed, RoomBounds.Num(), Dummies.Num(), Geometry.Num());
}

void ATowerFloorActor::SpawnDummies(FRandomStream& Rng, int32 DummyCount)
{
    UWorld* World = GetWorld();
    if (World == nullptr || RoomBounds.Num() == 0)
    {
        return;
    }

    for (int32 Index = 0; Index < DummyCount; ++Index)
    {
        const int32 RoomIndex = Rng.RandRange(0, RoomBounds.Num() - 1);
        const FBox& Room = RoomBounds[RoomIndex];

        const FVector RelativeLocation(
            Rng.FRandRange(Room.Min.X + 250.0f, Room.Max.X - 250.0f),
            Rng.FRandRange(Room.Min.Y + 250.0f, Room.Max.Y - 250.0f),
            90.0f);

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
