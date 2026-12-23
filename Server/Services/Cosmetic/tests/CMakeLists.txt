cmake_minimum_required(VERSION 3.20)

find_package(GTest CONFIG REQUIRED)

add_executable(CosmeticServiceTests
    CosmeticServiceTest.cpp
)

target_link_libraries(CosmeticServiceTests PRIVATE
    CosmeticCore
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(CosmeticServiceTests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
)

add_test(NAME CosmeticServiceTests COMMAND CosmeticServiceTests)
