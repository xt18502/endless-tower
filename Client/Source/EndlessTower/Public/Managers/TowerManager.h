#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "TowerManager.generated.h"

UENUM(BlueprintType)
enum class EFloorType : uint8
{
    Normal,
    Elite,
    Boss
};

USTRUCT(BlueprintType)
struct FFloorLayout
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 FloorNumber;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    EFloorType Type;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 RoomCount;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    TArray<int32> MonsterIDs;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    TArray<int32> ItemIDs;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 Difficulty;

    UPROPERTY(BlueprintReadOnly, Category = "Floor")
    int32 RecommendedPower;
};

USTRUCT(BlueprintType)
struct FPlayerTowerProgress
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int32 CurrentFloor;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int32 HighestFloor;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int64 TotalPlayTime;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int32 TotalDefeats;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    int64 LastSaveTime;

    UPROPERTY(BlueprintReadOnly, Category = "Progress")
    bool bInProgress;
};

UCLASS()
class ENDLESSTOWER_API UTowerManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // Tower progress
    void SetTowerProgress(const FPlayerTowerProgress& Progress);
    FPlayerTowerProgress GetTowerProgress() const;
    void UpdateCurrentFloor(int32 NewFloor);
    void UpdateHighestFloor(int32 NewFloor);

    // Floor generation
    FFloorLayout GenerateFloor(int32 FloorNumber, const TArray<FString>& PlayerTags);
    EFloorType GetFloorType(int32 FloorNumber) const;

    // Floor completion
    void CompleteFloor(int32 FloorNumber, bool Victory);
    int32 CalculateExpReward(int32 FloorNumber, EFloorType Type) const;
    int32 CalculateGoldReward(int32 FloorNumber, EFloorType Type) const;

    // Save/load
    void SaveProgress();
    void LoadProgress();

protected:
    FPlayerTowerProgress TowerProgress;
    const int32 EliteInterval = 10;
    const int32 BossInterval = 20;
    const int32 BaseExpReward = 100;
    const int32 BaseGoldReward = 50;

    // Helper functions
    int32 CalculateDifficulty(int32 FloorNumber) const;
    TArray<int32> GenerateMonsterList(int32 FloorNumber, int32 Count) const;
    TArray<int32> GenerateItemList(int32 FloorNumber, int32 Count) const;
};
