cmake_minimum_required(VERSION 3.20)
project(ItemService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 业务实现抽成静态库，供 8004 进程与单元测试共用
set(ITEM_CORE_SOURCES
    src/ItemServiceImpl.cpp
    src/ItemCallGuard.cpp
    src/ItemSigner.cpp
    src/InMemoryItemRepository.cpp
    src/MySqlItemRepository.cpp
    src/ItemRepositoryFactory.cpp
)

add_library(ItemCore STATIC ${ITEM_CORE_SOURCES})

target_include_directories(ItemCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(ItemCore PUBLIC
    Common
    Proto
)

target_compile_definitions(ItemCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(ItemService
    src/main.cpp
)

target_link_libraries(ItemService PRIVATE
    ItemCore
)

target_compile_definitions(ItemService PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()

install(TARGETS ItemService DESTINATION bin/services)
