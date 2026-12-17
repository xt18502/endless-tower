#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "NetworkManager.generated.h"

class GRPCChannel;

UCLASS()
class ENDLESSTOWER_API UNetworkManager : public UObject
{
    GENERATED_BODY()

public:
    bool Initialize();
    void Shutdown();

    // gRPC client functions
    bool ConnectToServer(const FString& ServerAddress);
    void Disconnect();
    bool IsConnected() const;

    // Character growth
    void GetPlayerInfo(uint64 SteamID, TFunction<void(bool, const FString&)> Callback);
    void LevelUp(uint64 SteamID, uint64 CurrentExp, uint64 AddExp, TFunction<void(bool, int32)> Callback);
    void AllocateAttribute(uint64 SteamID, const FString& AttributeType, uint32 Points, TFunction<void(bool)> Callback);

    // Skill system
    void GetPlayerSkills(uint64 SteamID, TFunction<void(bool, const TArray<FSkillInfo>&)> Callback);
    void EquipSkill(uint64 SteamID, uint32 SkillID, uint32 SlotIndex, bool Equip, TFunction<void(bool)> Callback);
    void UpdateProficiency(uint64 SteamID, uint32 SkillID, uint32 Exp, TFunction<void(bool, uint32, uint32)> Callback);

    // Tower climb
    void GetTowerProgress(uint64 SteamID, TFunction<void(bool, int32, int32)> Callback);
    void GenerateFloor(uint64 SteamID, int32 FloorNumber, const TArray<FString>& PlayerTags, TFunction<void(bool, const FFloorInfo&)> Callback);
    void CompleteFloor(uint64 SteamID, int32 FloorNumber, bool Victory, TFunction<void(bool, int32, int32)> Callback);

    // Season
    void GetCurrentSeason(TFunction<void(bool, const FSeasonInfo&)> Callback);
    void GetLeaderboard(TFunction<void(bool, const TArray<FLeaderboardEntry>&)> Callback);

    // Trading
    void GetListings(TFunction<void(bool, const TArray<FListingInfo>&)> Callback);
    void CreateListing(uint64 SellerID, uint32 ItemID, uint32 Price, TFunction<void(bool, uint64)> Callback);
    void PurchaseItem(uint64 ListingID, uint64 BuyerID, uint32 Price, TFunction<void(bool, uint32)> Callback);

    // Anti-cheat
    void ReportPlayerAction(uint64 SteamID, const FString& ActionType, uint32 Value, TFunction<void(bool, bool)> Callback);

protected:
    TUniquePtr<GRPCChannel> GrpcChannel;
    bool bConnected;

    // Helper functions
    FString GetServiceAddress(const FString& ServiceName);
};

// Data structures for gRPC responses
typedef struct FSkillInfo
{
    uint32 SkillID;
    uint32 Level;
    uint32 Proficiency;
    bool bIsEquipped;
    uint32 SlotIndex;
} FSkillInfo;

typedef struct FFloorInfo
{
    int32 FloorNumber;
    int32 FloorType;
    int32 RoomCount;
    int32 Difficulty;
    int32 RecommendedPower;
    TArray<uint32> MonsterIDs;
    TArray<uint32> ItemIDs;
} FFloorInfo;

typedef struct FSeasonInfo
{
    int32 SeasonID;
    FString SeasonName;
    int64 StartTime;
    int64 EndTime;
    bool bIsActive;
} FSeasonInfo;

typedef struct FLeaderboardEntry
{
    uint64 SteamID;
    FString PlayerName;
    int32 Rank;
    int32 FloorReached;
    int32 Score;
} FLeaderboardEntry;

typedef struct FListingInfo
{
    uint64 ListingID;
    uint64 SellerID;
    uint32 ItemID;
    uint32 Price;
    int32 Status;
} FListingInfo;