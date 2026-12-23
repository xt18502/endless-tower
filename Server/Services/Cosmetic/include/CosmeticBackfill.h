#pragma once

#include "ICosmeticRepository.h"
#include "ISteamInventoryGateway.h"

#include <cstdint>

// steam_item_id 补发补偿报告（清单 §8-3）：网关未配置时 error_code=-7 且不写任何回填。
struct CosmeticBackfillReport
{
    int32_t error_code = 0;
    uint32_t scanned = 0;
    uint32_t backfilled = 0;
    uint32_t failed = 0;
    uint32_t skipped = 0;  // 并发下已被回填/撤销
};

// 扫描 state=OWNED AND steam_item_id=0 的发放，逐条经 Steam 网关补发并回填。
// - 单条失败只记录原因并继续，不中断整批；
// - batch_size=0 取默认 100；max_items=0 表示不限制。
CosmeticBackfillReport RunSteamItemBackfill(ICosmeticRepository& repository,
                                            ISteamInventoryGateway& gateway,
                                            uint32_t batch_size = 100,
                                            uint32_t max_items = 0);
