# Caldera Renderer

A Vulkan 1.3 renderer with Slang shaders, written in C++20. It is a learning and
portfolio project: each rendering technique is built and measured here. It
started from the [How to Vulkan](https://github.com/SaschaWillems/HowToVulkan) sample.

What it does today:

- Dynamic rendering, synchronization2, buffer device address, bindless textures (descriptor indexing)
- A small frame graph that declares passes and places the barriers between them
- Slang shaders compiled at runtime
- glTF 2.0 scenes (`.gltf` and `.glb`) with a node hierarchy
- Free-fly camera; the camera pose can be saved to and loaded from JSON
- ImGui panels, GPU timestamps per pass, and a `--bench` mode

How the frame is built: [ARCHITECTURE.md](ARCHITECTURE.md).

## Requirements

- Windows 10/11 x64 (only the Win32 surface is implemented so far)
- A GPU and driver with Vulkan 1.3
- [Vulkan SDK](https://vulkan.lunarg.com/sdk/home) 1.4.x. Its Slang and SDL3 are used, so tick **SDL3** in the installer if it is offered. The installer sets `VULKAN_SDK` and adds `%VULKAN_SDK%\Bin` to `PATH`, where `SDL3.dll` and `slang.dll` are found at run time.
- [LLVM/Clang](https://releases.llvm.org/) and [Ninja](https://ninja-build.org/). Tested with clang++ and Ninja; MSVC and the Visual Studio generator have not been tried.
- Visual Studio 2022 or its Build Tools (Clang links against the MSVC runtime and the Windows SDK)
- CMake 3.20+, Git

All other dependencies (tinygltf, ImGui, KTX, nlohmann/json, minilog) are fetched by CMake on first configure.

## Build

```powershell
git clone https://github.com/Helgust/caldera-renderer.git
cd caldera-renderer
cmake -S . -B build-release -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
```

The first configure downloads the dependencies and takes a few minutes.

## Get scenes

Scenes are not stored in the repo. The renderer opens `assets/scenes/DamagedHelmet` by default and fails if it is missing. To fetch DamagedHelmet and Sponza from the [Khronos glTF samples](https://github.com/KhronosGroup/glTF-Sample-Assets) (about 65 MB) without the whole 2.7 GB repo, run this from the repo root:

```powershell
git clone --depth 1 --filter=blob:none --sparse https://github.com/KhronosGroup/glTF-Sample-Assets.git deps/src/glTF-Sample-Assets
git -C deps/src/glTF-Sample-Assets sparse-checkout set Models/DamagedHelmet Models/Sponza
New-Item -ItemType Directory -Force assets/scenes
Copy-Item -Recurse deps/src/glTF-Sample-Assets/Models/DamagedHelmet, deps/src/glTF-Sample-Assets/Models/Sponza assets/scenes/
```

Any other model from that repo goes in the same way: add `Models/<Name>` to `sparse-checkout set`, then copy it to `assets/scenes/`.

## Run

```powershell
build-release\CalderaRenderer.exe
build-release\CalderaRenderer.exe --scene assets/scenes/Sponza/glTF/Sponza.gltf
```

The executable switches its working directory to the source folder it was built from, so relative paths resolve from the repo root. The binary is therefore tied to its checkout and cannot be copied to another machine.

| Option | Meaning |
|---|---|
| `--scene, -s <path>` | glTF file to load |
| `--device, -d <index>` | Pick a GPU by index (default: auto) |
| `--size <WxH>` | Window size (default `1280x720`) |
| `--camera <file>` | Start from a saved camera pose |
| `--bench <frames>` | Average CPU and GPU pass timings over N frames after a warm-up, log them, and exit |

Controls: hold the right mouse button to look; WASD to move; Shift/Ctrl to go up and down; Q/E to roll.

The log is written to `caldera.log` in the repo root.
