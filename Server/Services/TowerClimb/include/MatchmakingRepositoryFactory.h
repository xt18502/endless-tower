#pragma once

#include "IMatchmakingRepository.h"

#include <memory>

// 按数据层可用性选择 MySQL / 内存实现（内存用于测试与无 MySQL 降级）
std::shared_ptr<IMatchmakingRepository> CreateMatchmakingRepository();
