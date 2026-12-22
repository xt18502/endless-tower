#pragma once

#include "IAdminRepository.h"

#include <memory>

// 依据 DatabasePool 是否可用选择 MySQL 或内存实现
std::shared_ptr<IAdminRepository> CreateAdminRepository();
