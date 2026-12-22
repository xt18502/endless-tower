cmake_minimum_required(VERSION 3.20)
project(AntiCheatService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 业务实现抽成静态库，供 8008 进程与单元测试共用
set(ANTICHEAT_CORE_SOURCES
    src/AntiCheatServiceImpl.cpp
    src/AntiCheatAdminServiceImpl.cpp
    src/AdminAuthGuard.cpp
    src/InMemoryAdminRepository.cpp
    src/MySqlAdminRepository.cpp
    src/AdminRepositoryFactory.cpp
    src/AntiCheatManager.cpp
    src/BehaviorAnalyzer.cpp
    src/InMemoryReportRepository.cpp
    src/MySqlReportRepository.cpp
    src/ReportRepositoryFactory.cpp
)

set(ANTICHEAT_CORE_HEADERS
    include/AntiCheatServiceImpl.h
    include/AntiCheatAdminServiceImpl.h
    include/AdminAuthGuard.h
    include/AdminTypes.h
    include/IAdminRepository.h
    include/InMemoryAdminRepository.h
    include/MySqlAdminRepository.h
    include/AdminRepositoryFactory.h
    include/AntiCheatManager.h
    include/BehaviorAnalyzer.h
    include/ReportTypes.h
    include/IReportRepository.h
    include/InMemoryReportRepository.h
    include/MySqlReportRepository.h
    include/ReportRepositoryFactory.h
)

add_library(AntiCheatCore STATIC
    ${ANTICHEAT_CORE_SOURCES}
    ${ANTICHEAT_CORE_HEADERS}
)

target_include_directories(AntiCheatCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(AntiCheatCore PUBLIC
    Common
    Proto
)

target_compile_definitions(AntiCheatCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(AntiCheatService
    src/main.cpp
)

target_link_libraries(AntiCheatService PRIVATE
    AntiCheatCore
)

install(TARGETS AntiCheatService DESTINATION bin/services)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()
