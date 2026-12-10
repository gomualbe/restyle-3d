# restyle-3d

Static-recompilation port of the Nintendo 3DS game FabStyle to Windows (SDL2 + OpenGL).
MIT licensed. No game data, ROM or generated code is ever committed: the user supplies
their own ROM and extracts it locally.

See `docs/superpowers/specs/` for the design and `AGENT.md` for contributor rules.

## Build (Windows)

Requires Visual Studio 2022 (clang-cl), CMake >= 3.25 and Ninja on PATH.

    scripts\build.cmd
    ctest --preset win-clang

## Python tools

    py -3.10 -m venv .venv
    .venv\Scripts\python -m pip install -e .[dev]
    .venv\Scripts\python -I -m pytest -q
