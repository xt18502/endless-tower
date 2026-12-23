#pragma once

#include "ISteamRepository.h"

#include <memory>

// MySQL 可用时返回 MySqlSteamRepository，否则降级为进程内实现
std::shared_ptr<ISteamRepository> CreateSteamRepository();
