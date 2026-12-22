#pragma once

#include "IBreakthroughRepository.h"

#include <memory>

std::shared_ptr<IBreakthroughRepository> CreateBreakthroughRepository();
