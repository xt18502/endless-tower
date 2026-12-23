cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(SeasonServiceTests
    SeasonServiceTest.cpp
)

target_link_libraries(SeasonServiceTests PRIVATE
    SeasonCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(SeasonServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME SeasonServiceTests COMMAND SeasonServiceTests)
