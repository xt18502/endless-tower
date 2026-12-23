#pragma once

#include "ISeasonRepository.h"

#include <memory>

// MySQL 可用时返回 MySqlSeasonRepository，否则降级为进程内实现
std::shared_ptr<ISeasonRepository> CreateSeasonRepository();
