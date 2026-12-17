#include "Managers/TowerManager.h"

bool UTowerManager::Initialize()
{
    // Initialize default progress
    TowerProgress.CurrentFloor = 1;
    TowerProgress.HighestFloor = 0;
    TowerProgress.TotalPlayTime = 0;
    TowerProgress.TotalDefeats = 0;
    TowerProgress.LastSaveTime = FDateTime::Now().ToUnixTimestamp();
    TowerProgress.bInProgress = false;

    UE_LOG(LogTemp, Log, TEXT("TowerManager initialized"));
    return true;
}

void UTowerManager::Shutdown()
{
    SaveProgress();
    UE_LOG(LogTemp, Log, TEXT("TowerManager shutdown"));
}

void UTowerManager::SetTowerProgress(const FPlayerTowerProgress& Progress)
{
    TowerProgress = Progress;
    UE_LOG(LogTemp, Log, TEXT("Tower progress set: Current=%d, Highest=%d"), 
           TowerProgress.CurrentFloor, TowerProgress.HighestFloor);
}

FPlayerTowerProgress UTowerManager::GetTowerProgress() const
{
    return TowerProgress;
}

void UTowerManager::UpdateCurrentFloor(int32 NewFloor)
{
    TowerProgress.CurrentFloor = NewFloor;
    UpdateHighestFloor(NewFloor);
    UE_LOG(LogTemp, Log, TEXT("Current floor updated to: %d"), NewFloor);
}

void UTowerManager::UpdateHighestFloor(int32 NewFloor)
{
    if (NewFloor > TowerProgress.HighestFloor)
    {
        TowerProgress.HighestFloor = NewFloor;
        UE_LOG(LogTemp, Log, TEXT("Highest floor updated to: %d"), NewFloor);
    }
}

FFloorLayout UTowerManager::GenerateFloor(int32 FloorNumber, const TArray<FString>& PlayerTags)
{
    FFloorLayout Layout;
    Layout.FloorNumber = FloorNumber;
    Layout.Type = GetFloorType(FloorNumber);
    Layout.Difficulty = CalculateDifficulty(FloorNumber);
    Layout.RecommendedPower = Layout.Difficulty * 100;

    // Generate room count based on floor type
    switch (Layout.Type)
    {
    case EFloorType::Normal:
        Layout.RoomCount = FMath::RandRange(3, 5);
        break;
    case EFloorType::Elite:
        Layout.RoomCount = FMath::RandRange(4, 6);
        break;
    case EFloorType::Boss:
        Layout.RoomCount = FMath::RandRange(5, 8);
        break;
    }

    // Generate monsters and items
    int32 MonsterCount = Layout.Type == EFloorType::Boss ? 1 : 
                         (Layout.Type == EFloorType::Elite ? 3 : 5 + FloorNumber / 10);
    int32 ItemCount = Layout.Type == EFloorType::Boss ? 5 : 
                      (Layout.Type == EFloorType::Elite ? 3 : 2);

    Layout.MonsterIDs = GenerateMonsterList(FloorNumber, MonsterCount);
    Layout.ItemIDs = GenerateItemList(FloorNumber, ItemCount);

    UE_LOG(LogTemp, Log, TEXT("Generated floor %d (Type: %d, Rooms: %d, Difficulty: %d)"),
           FloorNumber, static_cast<int32>(Layout.Type), Layout.RoomCount, Layout.Difficulty);

    return Layout;
}

EFloorType UTowerManager::GetFloorType(int32 FloorNumber) const
{
    if (FloorNumber % BossInterval == 0)
    {
        return EFloorType::Boss;
    }
    if (FloorNumber % EliteInterval == 0)
    {
        return EFloorType::Elite;
    }
    return EFloorType::Normal;
}

void UTowerManager::CompleteFloor(int32 FloorNumber, bool Victory)
{
    if (Victory)
    {
        UpdateCurrentFloor(FloorNumber + 1);
        int32 ExpReward = CalculateExpReward(FloorNumber, GetFloorType(FloorNumber));
        int32 GoldReward = CalculateGoldReward(FloorNumber, GetFloorType(FloorNumber));

        UE_LOG(LogTemp, Log, TEXT("Floor %d completed: Exp=%d, Gold=%d"), FloorNumber, ExpReward, GoldReward);
    }
    else
    {
        TowerProgress.TotalDefeats++;
        UE_LOG(LogTemp, Log, TEXT("Floor %d failed, total defeats: %d"), FloorNumber, TowerProgress.TotalDefeats);
    }

    TowerProgress.LastSaveTime = FDateTime::Now().ToUnixTimestamp();
    SaveProgress();
}

int32 UTowerManager::CalculateExpReward(int32 FloorNumber, EFloorType Type) const
{
    int32 BaseReward = BaseExpReward * FloorNumber;
    switch (Type)
    {
    case EFloorType::Boss:
        return BaseReward * 3;
    case EFloorType::Elite:
        return BaseReward * 2;
    default:
        return BaseReward;
    }
}

int32 UTowerManager::CalculateGoldReward(int32 FloorNumber, EFloorType Type) const
{
    int32 BaseReward = BaseGoldReward * FloorNumber;
    switch (Type)
    {
    case EFloorType::Boss:
        return BaseReward * 3;
    case EFloorType::Elite:
        return BaseReward * 2;
    default:
        return BaseReward;
    }
}

void UTowerManager::SaveProgress()
{
    // TODO: Implement save to file or Steam cloud
    UE_LOG(LogTemp, Log, TEXT("Tower progress saved"));
}

void UTowerManager::LoadProgress()
{
    // TODO: Implement load from file or Steam cloud
    UE_LOG(LogTemp, Log, TEXT("Tower progress loaded"));
}

int32 UTowerManager::CalculateDifficulty(int32 FloorNumber) const
{
    return (FloorNumber / 10) + 1;
}

TArray<int32> UTowerManager::GenerateMonsterList(int32 FloorNumber, int32 Count) const
{
    TArray<int32> Monsters;
    for (int32 i = 0; i < Count; i++)
    {
        int32 MonsterID = 1000 + (FloorNumber * 10) + FMath::RandRange(0, 9);
        Monsters.Add(MonsterID);
    }
    return Monsters;
}

TArray<int32> UTowerManager::GenerateItemList(int32 FloorNumber, int32 Count) const
{
    TArray<int32> Items;
    for (int32 i = 0; i < Count; i++)
    {
        int32 ItemID = 2000 + (FloorNumber * 5) + FMath::RandRange(0, 4);
        Items.Add(ItemID);
    }
    return Items;
}