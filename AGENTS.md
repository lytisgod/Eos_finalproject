# Repository Guidelines

## Preserve the Existing Server Architecture

- Build the new server alongside the existing one, with its own entry point and opt-in CMake target. Keep the current `phase3_game` Host and `phase5_client` paths intact, including their build options, launch commands, and UDP compatibility. Both `phase3_game --demo` and `phase3_game --listen` must remain usable.
- When reusing code from `common/`, preserve the existing Host and Client behavior. Verify server changes by building both existing configurations and running `phase3_sdl2_replay`, `phase5_network_game`, and `phase7_network_quiz` in the Host build.

## Project Structure & Module Organization

- `host/` runs the authoritative game simulation and SDL2 display in `phase3_game`. It reads P1 input locally and receives P2 input over UDP in network mode.
- `client/` contains the headless `phase5_client`, Linux evdev input, and input diagnostics. `common/` holds shared game rules, input types, and UDP packet and session code.
- `tests/` is split into `unit/`, `smoke/`, and `integration/`. Setup and architecture notes live in `README.md` and `docs/`.
- Game images and audio live at the repository root and CMake copies them into the Host build’s `assets/` directory. `Kbuild` builds the seven-segment and buzzer drivers from `Ctest.c` and `buzzertest.c`.

## Build, Test & Development Commands

Use CMake 3.16 or newer and a C++17 compiler. The Host also needs SDL2, SDL2_image 2.6 or newer, and SDL2_mixer development packages.

```sh
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build-host --parallel 2
(cd build-host && ctest --output-on-failure)
./build-host/phase3_game --demo
```

For the Client, configure with `cmake -S . -B build-headless -DDUAL_RPI_BUILD_HOST=OFF`, then use the same build and test commands with `build-headless`. See `README.md` for two-Pi launch commands and GPIO setup. On the Host Pi, build the drivers against matching kernel headers with `make -C "/lib/modules/$(uname -r)/build" M="$PWD" modules`.

## Coding Style & Naming

Use four spaces, `snake_case` filenames, and `.hpp` for C++ headers. Use `PascalCase` for C++ types, `lowerCamelCase` for functions and variables, and a trailing `_` for private data members. Follow neighboring kernel C code for driver changes. Run `git diff --check` before submitting.

## Testing Guidelines

CTest runs C++ test executables, SDL smoke and replay tests, and Python 3 loopback tests when the relevant dependencies are available. Name tests `*_test.cpp` or `*_test.py` and register them as `phaseN_*`. Cover rule and packet changes with unit tests and use loopback tests for Host–Client behavior. Run `ctest --output-on-failure -R '^phase7_'` from `build-host` for quiz changes. Check GPIO changes on the Host Pi and report the result.

## Commits & Pull Requests

History favors short subjects such as `phase 7` and `Add EOS final project plan`. Keep subjects brief and name the change. In PRs, describe the behavior, list verification results, link related issues when applicable, and include screenshots for visible changes.
