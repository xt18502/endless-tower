cmake_minimum_required(VERSION 3.20)
project(CosmeticService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 8006：业务实现抽成静态库，供进程与单元测试共用。
# 旧的 Services/Trading 保留在仓库中，但不加入构建，也不再注册 TradingService。
set(COSMETIC_CORE_SOURCES
    src/CosmeticServiceImpl.cpp
    src/CosmeticBackfill.cpp
    src/CosmeticCatalog.cpp
    src/CosmeticCallGuard.cpp
    src/SteamInventoryGateway.cpp
    src/InMemoryCosmeticRepository.cpp
    src/MySqlCosmeticRepository.cpp
    src/CosmeticRepositoryFactory.cpp
)

add_library(CosmeticCore STATIC ${COSMETIC_CORE_SOURCES})

target_include_directories(CosmeticCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

# Proto：protoc 生成的 gRPC 代码静态库（Common/proto -> Common/CMakeLists.txt）
target_link_libraries(CosmeticCore PUBLIC
    Common
    Proto
)

target_compile_definitions(CosmeticCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(CosmeticService
    src/main.cpp
)

target_link_libraries(CosmeticService PRIVATE
    CosmeticCore
)

target_compile_definitions(CosmeticService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()

install(TARGETS CosmeticService DESTINATION bin/services)
