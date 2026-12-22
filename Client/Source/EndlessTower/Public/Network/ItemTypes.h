#pragma once

#include "CoreMinimal.h"

// 8004 ItemService 的客户端数据结构。
// 全部由生成的 pb 结构映射而来（映射代码集中在 NetworkManager.cpp 的 Convert* 函数），
// 这里只做进程内表示，不参与任何网络编解码，也不复制 proto 字段之外的语义。

// 背包页签。category / container 的具体取值见 NetworkManager.cpp 的 MakeInventoryFilter：
//   TowerStone  -> ITEM_TYPE_EQUIPMENT   / CONTAINER_UNSPECIFIED（塔之石是唯一装备，不占格、不入仓库）
//   Consumable  -> ITEM_TYPE_CONSUMABLE  / CONTAINER_CONSUMABLE（20 格）
//   Material    -> ITEM_TYPE_UNSPECIFIED / CONTAINER_MATERIAL（独立材料页，心核/秘典/赛季材料共用）
enum class EInventoryTab : uint8
{
    TowerStone = 0,
    Consumable,
    Material
};

// 材料单堆真实片数上限（服务端契约：单实例最多 999 片）。
// 客户端不合并、不截断 count，只在上限被突破时告警，避免把服务端数据“修正”成假数据。
constexpr uint32 MaxMaterialStackCount = 999;

// 可装备实体（GetInventoryResponse.items）
struct FInventoryItem
{
    FString InstanceID;
    uint32 ItemID = 0;
    // 真实数量：材料按片数给出，其余按自身堆叠上限
    uint32 Count = 0;
    bool bBound = false;
    int32 SlotIndex = -1; // -1 = 未装备
    uint32 Version = 0;
    int64 AcquiredAt = 0;
    FString Source;
    FString RunID;
    FString DropUID;
};

// 堆叠视图（GetInventoryResponse.stacks）
struct FInventoryStack
{
    FString InstanceID;
    uint32 ItemID = 0;
    int32 ItemType = 0;  // proto ItemType 枚举值
    uint32 Count = 0;    // 真实片数
    bool bBound = false;
    int32 Container = 0; // proto ItemContainer 枚举值
    FString SeasonID;
    int64 ExpiresAt = 0;
    int64 AcquiredAt = 0;
};

struct FInventoryPage
{
    TArray<FInventoryItem> Items;
    TArray<FInventoryStack> Stacks;
    // 与所选视图一致：container=MATERIAL 时是材料容器自身的占用/上限
    uint32 UsedSlots = 0;
    uint32 Capacity = 0;
    uint32 Total = 0;
};

struct FMailSummary
{
    FString MailID;
    FString Sender;
    FString Title;
    uint32 MailType = 0; // 0=系统 1=运营 2=补发
    int64 CreatedAt = 0;
    int64 ExpiresAt = 0;
    bool bClaimed = false;
    bool bRevoked = false;
    uint32 AttachmentCount = 0;
};

struct FMailboxPage
{
    TArray<FMailSummary> Mails;
    uint32 Total = 0;
};

struct FMailClaimResult
{
    TArray<FString> GrantedInstanceIDs;
    uint32 TotalItemCount = 0;
    bool bReplayed = false;
};

struct FTowerGateStatus
{
    FString TowerID;
    uint32 GateID = 0;
    uint32 RequiredFragments = 0;
    uint32 CurrentFragments = 0;
    bool bUnlocked = false;
    int64 UnlockedAt = 0;
};
