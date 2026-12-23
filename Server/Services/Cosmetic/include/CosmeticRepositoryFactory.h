#pragma once

#include "ICosmeticRepository.h"

#include <memory>

// 按数据层可用性选择实现：MySQL 可用用持久化版本，否则降级为内存实现并告警
std::shared_ptr<ICosmeticRepository> CreateCosmeticRepository();
