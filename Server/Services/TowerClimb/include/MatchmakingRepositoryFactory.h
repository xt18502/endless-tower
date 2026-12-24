#pragma once

#include "IMatchmakingRepository.h"
#include "TowerGateCatalog.h"

#include <memory>

// 按数据层可用性选择 MySQL / 内存实现（内存用于测试与无 MySQL 降级）。
// gate_catalog 供 MySQL 实现按 tower_id 解析门号。
std::shared_ptr<IMatchmakingRepository> CreateMatchmakingRepository(
    std::shared_ptr<const TowerGateCatalog> gate_catalog);
