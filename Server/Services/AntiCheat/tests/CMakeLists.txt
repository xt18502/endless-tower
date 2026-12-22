cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(AntiCheatServiceTests
    AntiCheatReportTest.cpp
    AdminServiceTest.cpp
)

target_link_libraries(AntiCheatServiceTests PRIVATE
    AntiCheatCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(AntiCheatServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME AntiCheatServiceTests COMMAND AntiCheatServiceTests)
