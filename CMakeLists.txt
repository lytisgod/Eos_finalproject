cmake_minimum_required(VERSION 3.16)
project(dual_rpi_game VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DUAL_RPI_BUILD_HOST "Build targets that require the Host's SDL2 development packages" ON)
option(DUAL_RPI_BUILD_THREADED_SERVER "Also build the two-thread Host server" OFF)

include(CTest)

add_executable(cpp_smoke tests/smoke/cpp_smoke.cpp)

add_library(eos_protocol STATIC common/protocol/input_packet.cpp)
target_include_directories(eos_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(eos_session_transport STATIC common/protocol/session_transport.cpp)
target_link_libraries(eos_session_transport PUBLIC eos_protocol)

add_library(eos_game STATIC common/game/simulation.cpp common/game/quiz.cpp)
target_include_directories(eos_game PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(eos_evdev_state STATIC client/input/evdev_state.cpp)
target_include_directories(eos_evdev_state PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(eos_evdev STATIC client/input/evdev_devices.cpp client/input/evdev_input.cpp)
target_link_libraries(eos_evdev PUBLIC eos_evdev_state)

add_executable(evdev_probe client/input/evdev_probe.cpp)
target_link_libraries(evdev_probe PRIVATE eos_evdev)

add_executable(phase5_client client/network/phase5_client.cpp)
target_link_libraries(phase5_client PRIVATE eos_evdev eos_session_transport)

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

    add_executable(quiz_test tests/unit/quiz_test.cpp)
    target_link_libraries(quiz_test PRIVATE eos_game eos_protocol)
    add_test(NAME phase7_quiz_rules COMMAND quiz_test)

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

    find_package(SDL2_image 2.6 CONFIG QUIET)
    if(TARGET SDL2_image::SDL2_image)
        set(EOS_SDL2_IMAGE_TARGET SDL2_image::SDL2_image)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2_IMAGE REQUIRED IMPORTED_TARGET SDL2_image>=2.6)
        set(EOS_SDL2_IMAGE_TARGET PkgConfig::SDL2_IMAGE)
    endif()
    find_package(SDL2_mixer CONFIG REQUIRED)

    add_executable(sdl2_smoke tests/smoke/sdl2_smoke.cpp)
    target_link_libraries(sdl2_smoke PRIVATE ${EOS_SDL2_TARGET})

    set(EOS_HOST_SOURCES
        host/app/phase3_main.cpp
        host/network/remote_input.cpp
        host/rendering/arena_renderer.cpp
        host/rendering/gif_animation.cpp
        host/rendering/quiz_overlay.cpp
        host/rendering/sdl_input.cpp
    )
    add_executable(phase3_game ${EOS_HOST_SOURCES})
    target_link_libraries(phase3_game PRIVATE eos_game eos_session_transport ${EOS_SDL2_TARGET}
        ${EOS_SDL2_IMAGE_TARGET} SDL2_mixer::SDL2_mixer)

    if(DUAL_RPI_BUILD_THREADED_SERVER)
        find_package(Threads REQUIRED)
        add_executable(threaded_server host/app/threaded_server_main.cpp ${EOS_HOST_SOURCES})
        target_compile_definitions(threaded_server PRIVATE EOS_THREADED_SERVER)
        target_link_libraries(threaded_server PRIVATE eos_game eos_session_transport ${EOS_SDL2_TARGET}
            ${EOS_SDL2_IMAGE_TARGET} SDL2_mixer::SDL2_mixer Threads::Threads)
    endif()

    set(EOS_GAME_ASSET_DIRS "${CMAKE_CURRENT_BINARY_DIR}/assets")
    foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
        list(APPEND EOS_GAME_ASSET_DIRS "${CMAKE_CURRENT_BINARY_DIR}/${config}/assets")
    endforeach()
    foreach(asset_dir IN LISTS EOS_GAME_ASSET_DIRS)
        foreach(asset IN ITEMS arena_background.png gum.jpg bgm.ogg
                               pro_p1.gif pro_p2.gif winner.gif loser.gif result_music.mp3)
            configure_file("${asset}" "${asset_dir}/${asset}" COPYONLY)
        endforeach()
    endforeach()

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
        if(Python3_Interpreter_FOUND)
            add_test(NAME phase5_network_game
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/phase5_test.py"
                    "$<TARGET_FILE:phase3_game>" "$<TARGET_FILE:phase5_client>"
            )
            set_tests_properties(phase5_network_game PROPERTIES
                ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
                TIMEOUT 18
            )
            add_test(NAME phase7_network_quiz
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/phase7_quiz_test.py"
                    "$<TARGET_FILE:phase3_game>"
            )
            set_tests_properties(phase7_network_quiz PROPERTIES
                ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
                TIMEOUT 32
            )
            if(DUAL_RPI_BUILD_THREADED_SERVER)
                add_test(NAME phase5_threaded_network_game
                    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/phase5_test.py"
                        "$<TARGET_FILE:threaded_server>" "$<TARGET_FILE:phase5_client>"
                )
                add_test(NAME phase7_threaded_network_quiz
                    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/phase7_quiz_test.py"
                        "$<TARGET_FILE:threaded_server>"
                )
                add_test(NAME phase3_threaded_slow_display
                    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/threaded_display_test.py"
                        "$<TARGET_FILE:threaded_server>"
                )
                set_tests_properties(phase3_threaded_slow_display phase5_threaded_network_game phase7_threaded_network_quiz
                    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;PYTHONDONTWRITEBYTECODE=1" TIMEOUT 32
                )
            endif()
        endif()
    endif()
endif()
