cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(ItemServiceTests
    ItemServiceTest.cpp
)

target_link_libraries(ItemServiceTests PRIVATE
    ItemCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(ItemServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME ItemServiceTests COMMAND ItemServiceTests)
