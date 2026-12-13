cmake_minimum_required(VERSION 3.16)
project(dual_rpi_game VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DUAL_RPI_BUILD_HOST "Build targets that require the Host's SDL2 development package" ON)

include(CTest)

add_executable(cpp_smoke tests/smoke/cpp_smoke.cpp)

add_library(eos_protocol STATIC common/protocol/input_packet.cpp)
target_include_directories(eos_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(eos_game STATIC common/game/simulation.cpp)
target_include_directories(eos_game PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(eos_evdev_state STATIC client/input/evdev_state.cpp)
target_include_directories(eos_evdev_state PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(evdev_probe client/input/evdev_probe.cpp client/input/evdev_devices.cpp)
target_link_libraries(evdev_probe PRIVATE eos_evdev_state)

add_executable(udp_sender client/network/udp_sender.cpp)
target_link_libraries(udp_sender PRIVATE eos_protocol)

add_executable(udp_receiver host/network/udp_receiver.cpp)
target_link_libraries(udp_receiver PRIVATE eos_protocol)

if(BUILD_TESTING)
    add_test(NAME phase0_cpp_smoke COMMAND cpp_smoke)
    set_tests_properties(phase0_cpp_smoke PROPERTIES TIMEOUT 10)

    add_executable(input_packet_test tests/unit/input_packet_test.cpp)
    target_link_libraries(input_packet_test PRIVATE eos_protocol)
    add_test(NAME phase2_input_packet COMMAND input_packet_test)

    add_executable(game_simulation_test tests/unit/game_simulation_test.cpp)
    target_link_libraries(game_simulation_test PRIVATE eos_game)
    add_test(NAME phase3_game_simulation COMMAND game_simulation_test)

    add_executable(evdev_state_test tests/unit/evdev_state_test.cpp)
    target_link_libraries(evdev_state_test PRIVATE eos_evdev_state)
    add_test(NAME phase4_evdev_state COMMAND evdev_state_test)
    add_test(NAME phase4_evdev_list COMMAND evdev_probe --list)

    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME phase2_udp_loopback
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/phase2_udp_test.py"
                "$<TARGET_FILE:udp_receiver>" "$<TARGET_FILE:udp_sender>"
        )
        set_tests_properties(phase2_udp_loopback PROPERTIES TIMEOUT 15)
    endif()
endif()

if(DUAL_RPI_BUILD_HOST)
    find_package(SDL2 CONFIG QUIET)

    if(TARGET SDL2::SDL2)
        set(EOS_SDL2_TARGET SDL2::SDL2)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
        set(EOS_SDL2_TARGET PkgConfig::SDL2)
    endif()

    add_executable(sdl2_smoke tests/smoke/sdl2_smoke.cpp)
    target_link_libraries(sdl2_smoke PRIVATE ${EOS_SDL2_TARGET})

    add_executable(phase3_game
        host/app/phase3_main.cpp
        host/rendering/arena_renderer.cpp
        host/rendering/sdl_input.cpp
    )
    target_link_libraries(phase3_game PRIVATE eos_game ${EOS_SDL2_TARGET})

    if(BUILD_TESTING)
        add_test(NAME phase0_sdl2_dummy COMMAND sdl2_smoke --once)
        set_tests_properties(phase0_sdl2_dummy PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy"
            TIMEOUT 10
        )
        add_test(NAME phase3_sdl2_replay COMMAND phase3_game --verify)
        set_tests_properties(phase3_sdl2_replay PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy"
            TIMEOUT 30
        )
    endif()
endif()
