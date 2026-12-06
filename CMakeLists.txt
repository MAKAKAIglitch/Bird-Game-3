cmake_minimum_required(VERSION 3.24)

project(BirdGame3
    VERSION 0.1.0
    DESCRIPTION "Open-source open-world bird flight and combat game"
    LANGUAGES CXX
)

option(BG3_BUILD_TESTS "Build lightweight project self-tests" ON)

add_executable(birdgame
    src/main.cpp
)

target_compile_features(birdgame PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(birdgame PRIVATE /W4 /permissive-)
else()
    target_compile_options(birdgame PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BG3_BUILD_TESTS)
    enable_testing()
    add_test(NAME birdgame_self_test COMMAND birdgame --self-test)
endif()
