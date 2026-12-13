cmake_minimum_required(VERSION 3.16)
project(dual_rpi_game VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DUAL_RPI_BUILD_HOST "Build targets that require the Host's SDL2 development package" ON)

include(CTest)

add_executable(cpp_smoke tests/smoke/cpp_smoke.cpp)

if(BUILD_TESTING)
    add_test(NAME phase0_cpp_smoke COMMAND cpp_smoke)
    set_tests_properties(phase0_cpp_smoke PROPERTIES TIMEOUT 10)
endif()

if(DUAL_RPI_BUILD_HOST)
    find_package(SDL2 CONFIG QUIET)
    add_executable(sdl2_smoke tests/smoke/sdl2_smoke.cpp)

    if(TARGET SDL2::SDL2)
        target_link_libraries(sdl2_smoke PRIVATE SDL2::SDL2)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
        target_link_libraries(sdl2_smoke PRIVATE PkgConfig::SDL2)
    endif()

    if(BUILD_TESTING)
        add_test(NAME phase0_sdl2_dummy COMMAND sdl2_smoke --once)
        set_tests_properties(phase0_sdl2_dummy PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy"
            TIMEOUT 10
        )
    endif()
endif()
