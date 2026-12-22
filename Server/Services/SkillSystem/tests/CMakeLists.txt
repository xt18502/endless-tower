cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(SkillSystemServiceTests
    UnlockVariantTest.cpp
)

target_link_libraries(SkillSystemServiceTests PRIVATE
    SkillSystemCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(SkillSystemServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME SkillSystemServiceTests COMMAND SkillSystemServiceTests)
