cmake_minimum_required(VERSION 3.20)
project(SkillSystemService VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 业务实现抽成静态库，供 8002 进程与单元测试共用
set(SKILL_CORE_SOURCES
    src/SkillSystemServiceImpl.cpp
    src/SkillManager.cpp
    src/SkillProficiencyManager.cpp
    src/SkillResonanceServiceImpl.cpp
    src/ResonanceManager.cpp
    src/InMemorySkillVariantRepository.cpp
    src/MySqlSkillVariantRepository.cpp
    src/SkillVariantRepositoryFactory.cpp
    src/VariantCatalog.cpp
)

set(SKILL_CORE_HEADERS
    include/SkillSystemServiceImpl.h
    include/SkillManager.h
    include/SkillProficiencyManager.h
    include/SkillResonanceServiceImpl.h
    include/ResonanceManager.h
    include/VariantTypes.h
    include/VariantCatalog.h
    include/ISkillVariantRepository.h
    include/InMemorySkillVariantRepository.h
    include/MySqlSkillVariantRepository.h
    include/SkillVariantRepositoryFactory.h
)

add_library(SkillSystemCore STATIC
    ${SKILL_CORE_SOURCES}
    ${SKILL_CORE_HEADERS}
)

target_include_directories(SkillSystemCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/Common/include
    ${CMAKE_SOURCE_DIR}/Common/proto
)

target_link_libraries(SkillSystemCore PUBLIC
    Common
    Proto
)

target_compile_definitions(SkillSystemCore PUBLIC
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_executable(SkillSystemService
    src/main.cpp
)

target_link_libraries(SkillSystemService PRIVATE
    SkillSystemCore
)

install(TARGETS SkillSystemService DESTINATION bin/services)

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()
