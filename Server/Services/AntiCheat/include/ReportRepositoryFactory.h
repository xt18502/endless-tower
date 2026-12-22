#pragma once

#include "IReportRepository.h"

#include <memory>

// 有 MySQL 用 MySQL 实现，否则降级内存实现（服务仍可启动，工单不持久）
std::shared_ptr<IReportRepository> CreateReportRepository();
