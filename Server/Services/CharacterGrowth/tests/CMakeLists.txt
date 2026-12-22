cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(CharacterGrowthServiceTests
    BreakthroughTest.cpp
)

target_link_libraries(CharacterGrowthServiceTests PRIVATE
    CharacterGrowthCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(CharacterGrowthServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME CharacterGrowthServiceTests COMMAND CharacterGrowthServiceTests)
