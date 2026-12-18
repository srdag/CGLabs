# Computer Graphics. Labs 1–4

[Описание на русском](README.ru.md) · [Отчёт по лабораторным № 1–4 (PDF)](CG_Labs_1-4.pdf)

## Getting started

The four CGLabs targets cover the regular octahedron, lighting, texture mapping and shadow mapping. Build them with CMake 3.24+, a C++20 compiler and Vulkan SDK 1.4.321+ with glslc or glslangValidator.

This project uses C++20 standard and thus requires either of those compilers:
- GCC 10.X
- Clang 10
- Microsoft Visual Studio 2022

This is officially tested on *Windows* and *GNU/Linux platforms*, no *macOS* support yet.
If you have a working macOS solution of this code, consider submitting a PR so others
can build this example code without a hassle!

<ins>**1. Downloading the repository**</ins>

Start by cloning the repository with `git clone --depth 1 https://github.com/srdag/CGLabs.git`

Change into the cloned directory with `cd CGLabs` before configuring. This repository does not contain any submodules, it utilizes CMake's `FetchContent` feature instead.

<ins>**2. Configuring the project**</ins>

Run either one of the CMake lines to download dependencies and configure the project:

```bash
cmake --preset debug      # for GNU/Linux (GCC/Clang)
cmake --preset msvc-debug # for Windows (Visual Studio 2022)
```

If you wish to build in `release` mode, change `debug` to `release`.

If changes are made (added/removed files), or if you want to regenerate project files, rerun the command above.

<ins>**3. Building**</ins>

To build the project, use the line below. You are most likely using `debug` preset, so
the directory that will eventually contain your build files is named `build-debug`.

Likewise for `release` that directory will be named `build-release`

Run one those commands, depending on which preset you chose:

```bash
cmake --build build-debug --parallel # for debug
cmake --build build-release --parallel # for release
```

### Running

After building, run `lab1` through `lab4` from `build-release/bin` or `build-debug/bin`. Keep the SPIR-V files and texture next to the executables. CMake compiles the shaders as part of the build.
