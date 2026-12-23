#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// 外观页的纯映射层：8006 目录 + 库存 → 按 set_id 成套的展示数据。
//
// 刻意不依赖 UObject/UMG/Slate，也不依赖 UE 的 Core：
//   1. 分组与状态归并是纯数据变换，放在 UMG 外更直观；
//   2. 客户端当前没有 UE 引擎可编译，这层可以在普通 C++ 里用真实 8006 回包做回归验证。
// InventoryWidget 只负责把 pb 映射后的客户端结构转成这里的入参，再把结果交给控件。
//
// 口径（不编造数据）：
//   - 套装是目录里的 set_id，套装名/稀有度/部位全部取自目录条目；
//   - 库存里有、目录里没有的条目单独归为“目录未登记”，不猜它的套装与稀有度；
//   - 目录里有、库存里没有 = 未拥有，不生成占位条目。
// ---------------------------------------------------------------------------
namespace CosmeticViewModel
{
    enum class EOwnership : uint8_t
    {
        NotOwned = 0, // 目录里有、库存里没有（或库存状态为 UNSPECIFIED）
        Owned = 1,
        Revoked = 2
    };

    struct FCatalogItem
    {
        std::string CosmeticId;
        std::string SetId; // 空 = 单件外观
        uint32_t Rarity = 0;
    };

    struct FInventoryItem
    {
        std::string CosmeticId;
        EOwnership Ownership = EOwnership::NotOwned;
    };

    struct FPart
    {
        std::string CosmeticId;
        uint32_t Rarity = 0;
        EOwnership Ownership = EOwnership::NotOwned;
    };

    struct FSet
    {
        std::string SetId;
        bool bCatalogued = true; // false = 库存里存在但目录里查不到
        std::vector<FPart> Parts;
    };

    struct FSnapshot
    {
        std::vector<FSet> Sets;
        uint32_t CatalogVersion = 0;
        uint32_t CatalogSetCount = 0;   // 目录套数（不含“目录未登记”分组）
        uint32_t CatalogEntryCount = 0;
        uint32_t InventoryItemCount = 0; // 实际收到的库存条数（判定空库存）
        uint32_t OwnedCount = 0;         // 以下三个计数只统计目录条目，三者相加 = 目录条数
        uint32_t RevokedCount = 0;
        uint32_t NotOwnedCount = 0;
        uint32_t UnlistedCount = 0;      // 库存里有、目录里没有的去重条数
        uint32_t UnlistedOwnedCount = 0;
        uint32_t UnlistedRevokedCount = 0;
        bool bInventoryTruncated = false;
    };

    // 同一 cosmetic_id 可能有多条发放记录（历史 REVOKED + 当前 OWNED）：
    // OWNED 优先，其次 REVOKED，避免把已重新发放的外观显示成已撤销。
    inline EOwnership MergeOwnership(EOwnership Current, EOwnership Incoming)
    {
        if (Current == EOwnership::Owned || Incoming == EOwnership::Owned)
        {
            return EOwnership::Owned;
        }
        if (Current == EOwnership::Revoked || Incoming == EOwnership::Revoked)
        {
            return EOwnership::Revoked;
        }
        return EOwnership::NotOwned;
    }

    // InventoryTotal 是服务端返回的 total（用于判断分页截断），Inventory 是本页实际收到的条目。
    inline FSnapshot Build(const std::vector<FCatalogItem>& Catalog, uint32_t CatalogVersion,
                           const std::vector<FInventoryItem>& Inventory, uint32_t InventoryTotal)
    {
        FSnapshot Snapshot;
        Snapshot.CatalogVersion = CatalogVersion;
        Snapshot.CatalogEntryCount = static_cast<uint32_t>(Catalog.size());
        Snapshot.InventoryItemCount = static_cast<uint32_t>(Inventory.size());
        Snapshot.bInventoryTruncated = InventoryTotal > Snapshot.InventoryItemCount;

        std::map<std::string, EOwnership> Ownership;
        for (const FInventoryItem& Item : Inventory)
        {
            Ownership[Item.CosmeticId] = MergeOwnership(Ownership[Item.CosmeticId], Item.Ownership);
        }

        std::map<std::string, size_t> GroupIndex;
        std::set<std::string> CatalogIds;
        for (const FCatalogItem& Entry : Catalog)
        {
            // 空 set_id 的单件外观各自成组，避免把互不相干的单件拼成一套
            const std::string Key =
                Entry.SetId.empty() ? std::string("\x01") + Entry.CosmeticId : Entry.SetId;

            auto Found = GroupIndex.find(Key);
            size_t Group = 0;
            if (Found == GroupIndex.end())
            {
                Group = Snapshot.Sets.size();
                GroupIndex.emplace(Key, Group);
                FSet NewSet;
                NewSet.SetId = Entry.SetId;
                Snapshot.Sets.push_back(std::move(NewSet));
                ++Snapshot.CatalogSetCount;
            }
            else
            {
                Group = Found->second;
            }

            FPart Part;
            Part.CosmeticId = Entry.CosmeticId;
            Part.Rarity = Entry.Rarity;
            const auto FoundOwnership = Ownership.find(Entry.CosmeticId);
            Part.Ownership = FoundOwnership == Ownership.end() ? EOwnership::NotOwned
                                                               : FoundOwnership->second;
            Snapshot.Sets[Group].Parts.push_back(std::move(Part));
            CatalogIds.insert(Entry.CosmeticId);
        }

        FSet Unlisted;
        Unlisted.bCatalogued = false;
        std::set<std::string> UnlistedIds;
        for (const FInventoryItem& Item : Inventory)
        {
            if (CatalogIds.count(Item.CosmeticId) > 0)
            {
                continue;
            }
            if (!UnlistedIds.insert(Item.CosmeticId).second)
            {
                continue;
            }

            FPart Part;
            Part.CosmeticId = Item.CosmeticId;
            Part.Ownership = Ownership[Item.CosmeticId];

            ++Snapshot.UnlistedCount;
            if (Part.Ownership == EOwnership::Owned)
            {
                ++Snapshot.UnlistedOwnedCount;
            }
            else if (Part.Ownership == EOwnership::Revoked)
            {
                ++Snapshot.UnlistedRevokedCount;
            }
            Unlisted.Parts.push_back(std::move(Part));
        }
        if (!Unlisted.Parts.empty())
        {
            Snapshot.Sets.push_back(std::move(Unlisted));
        }

        // 目录条目计数：已拥有 + 已撤销 + 未拥有 = 目录条数
        for (const FSet& Set : Snapshot.Sets)
        {
            if (!Set.bCatalogued)
            {
                continue;
            }
            for (const FPart& Part : Set.Parts)
            {
                switch (Part.Ownership)
                {
                case EOwnership::Owned:
                    ++Snapshot.OwnedCount;
                    break;
                case EOwnership::Revoked:
                    ++Snapshot.RevokedCount;
                    break;
                default:
                    ++Snapshot.NotOwnedCount;
                    break;
                }
            }
        }

        return Snapshot;
    }
}
