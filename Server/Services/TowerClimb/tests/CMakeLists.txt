cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(MatchmakingServiceTests
    MatchmakingServiceTest.cpp
)

target_link_libraries(MatchmakingServiceTests PRIVATE
    TowerClimbCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(MatchmakingServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME MatchmakingServiceTests COMMAND MatchmakingServiceTests)
