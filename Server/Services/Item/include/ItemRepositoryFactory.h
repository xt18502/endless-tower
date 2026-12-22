#pragma once

#include "IItemRepository.h"

#include <memory>

// 有可用 MySQL 连接时返回 MySQL 实现，否则降级为内存实现（会打印告警）。
std::shared_ptr<IItemRepository> CreateItemRepository();
