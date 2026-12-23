#include "CosmeticBackfill.h"

#include "../../../Common/include/CommonDef.h"
#include "../../../Common/include/ErrorCode.h"
#include "../../../Common/include/Logger.h"

#include <string>

namespace
{
constexpr uint32_t kDefaultBatchSize = 100;
// Steam AddItem 的幂等键：按发放派生，重跑不会在 Steam 侧生成第二件
constexpr const char* kBackfillKeyPrefix = "backfill:";
}

CosmeticBackfillReport RunSteamItemBackfill(ICosmeticRepository& repository,
                                            ISteamInventoryGateway& gateway, uint32_t batch_size,
                                            uint32_t max_items)
{
    CosmeticBackfillReport report;

    if (!gateway.Available())
    {
        // 网关未配置：不扫、不写，交给调用方明确报 -7
        report.error_code = ErrorCode::SERVICE_UNAVAILABLE;
        LOG_ERROR("Steam item backfill aborted: Steam Inventory gateway is unavailable");
        return report;
    }
    if (batch_size == 0)
    {
        batch_size = kDefaultBatchSize;
    }

    uint64_t after_steam_id = 0;
    std::string after_grant_id;
    bool limit_reached = false;

    while (!limit_reached)
    {
        const auto batch =
            repository.ListPendingBackfill(batch_size, after_steam_id, after_grant_id);
        if (batch.empty())
        {
            break;
        }

        for (const auto& candidate : batch)
        {
            ++report.scanned;
            // 先推进游标：失败行留在 pending 集合里，但本轮不再重复尝试
            after_steam_id = candidate.steam_id;
            after_grant_id = candidate.record.grant_id;

            const uint64_t now = GetCurrentTimestamp();
            std::string error;
            const std::string idempotency_key = kBackfillKeyPrefix + candidate.record.grant_id;
            const uint64_t steam_item_id =
                gateway.AddItem(candidate.steam_id, candidate.record.cosmetic_id, idempotency_key,
                                &error);

            if (steam_item_id == 0)
            {
                ++report.failed;
                const std::string reason =
                    error.empty() ? std::string("steam add item failed") : error;
                repository.RecordBackfillFailure(candidate.steam_id, candidate.record.grant_id,
                                                 reason, now);
                LOG_WARN("STEAM_BACKFILL_FAILED steam_id={}, grant_id={}, cosmetic_id={}, "
                         "error={}",
                         candidate.steam_id, candidate.record.grant_id,
                         candidate.record.cosmetic_id, reason);
            }
            else if (repository.BackfillSteamItem(candidate.steam_id, candidate.record.grant_id,
                                                  steam_item_id, now))
            {
                ++report.backfilled;
                LOG_INFO("STEAM_BACKFILL_OK steam_id={}, grant_id={}, cosmetic_id={}, "
                         "steam_item_id={}",
                         candidate.steam_id, candidate.record.grant_id,
                         candidate.record.cosmetic_id, steam_item_id);
            }
            else
            {
                // 并发下已被回填或已撤销：Steam 侧可能多出一件，交由下一次对账处理
                ++report.skipped;
                LOG_WARN("STEAM_BACKFILL_SKIPPED steam_id={}, grant_id={} (state changed "
                         "concurrently)",
                         candidate.steam_id, candidate.record.grant_id);
            }

            if (max_items != 0 && report.scanned >= max_items)
            {
                limit_reached = true;
                break;
            }
        }
    }

    report.error_code = ErrorCode::SUCCESS;
    LOG_INFO("Steam item backfill done: scanned={}, backfilled={}, failed={}, skipped={}",
             report.scanned, report.backfilled, report.failed, report.skipped);
    return report;
}
