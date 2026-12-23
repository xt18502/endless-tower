#pragma once

#include "CoreMinimal.h"

// 8006 CosmeticService 的客户端结构（由 cosmetic.proto 映射）。
// 契约备注：GrantCosmetic / RevokeCosmetic / SyncInventory / ReconcileMarket / ApplyRefund
// 在 proto 里标注为“仅内部服务与 Steam 回调”，客户端直连会被服务端拒绝；
// 客户端如实透传服务端状态（当前一律 UNIMPLEMENTED → NetworkError::ServiceUnimplemented），
// 不伪造外观数据。真正给客户端用的只读接口是 GetCosmeticCatalog / GetCosmeticInventory。

enum class ECosmeticState : uint8
{
    Unspecified = 0,
    Owned = 1,
    Revoked = 2
};

struct FCosmeticCatalogEntry
{
    FString CosmeticID;
    uint64 ItemDefID = 0;
    FString NameKey;
    FString SetID; // 空表示单件外观
    uint32 Rarity = 0;
    bool bTradable = false;
    bool bMarketable = false;
    uint32 ContentVersion = 0;
};

struct FCosmeticCatalog
{
    TArray<FCosmeticCatalogEntry> Entries;
    uint32 ContentVersion = 0;
};

struct FCosmeticItem
{
    FString CosmeticID;
    uint64 SteamItemID = 0; // 0 = 尚未回填
    ECosmeticState State = ECosmeticState::Unspecified;
    FString GrantID;
    uint64 AcquiredAt = 0;
};

struct FCosmeticInventoryPage
{
    TArray<FCosmeticItem> Items;
    uint32 Total = 0;
    uint64 LastSyncedAt = 0; // 0 = 从未同步
};

struct FCosmeticGrantResult
{
    FString GrantID;
    uint64 SteamItemID = 0;
    ECosmeticState State = ECosmeticState::Unspecified;
    bool bReplayed = false;
};

struct FCosmeticRevokeResult
{
    bool bRevoked = false;
    bool bReplayed = false;
};

struct FCosmeticSyncResult
{
    uint32 SyncedCount = 0;
    uint32 AddedCount = 0;
    uint32 RemovedCount = 0;
    uint32 DriftedCount = 0;
    uint64 LastSyncedAt = 0;
};

struct FMarketChange
{
    FString CosmeticID;
    uint64 SteamItemID = 0;
    uint64 OwnerSteamID = 0;
    uint64 ChangedAt = 0;
};

struct FCosmeticReconcileResult
{
    uint32 ChangedCount = 0;
    TArray<FMarketChange> Changes;
};

struct FCosmeticRefundResult
{
    FString GrantID;
    ECosmeticState State = ECosmeticState::Unspecified;
    bool bReplayed = false;
};
