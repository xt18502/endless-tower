cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(SteamServiceTests
    SteamServiceTest.cpp
)

target_link_libraries(SteamServiceTests PRIVATE
    SteamCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(SteamServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME SteamServiceTests COMMAND SteamServiceTests)
