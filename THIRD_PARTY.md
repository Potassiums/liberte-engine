# Third-party code

The libraries are fetched by `cmake/Dependencies.cmake`, pinned to a commit and a checksum. None of them is in this
repository.

| Library | Version | Commit or file | Licence | In a game? | For |
|---|---|---|---|---|---|
| [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) | main, 12 Nov 2026 | `648f745142a9` | MIT | yes | Drawing |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | 1.4.352 | `015e25c3c91b` | Apache-2.0 or MIT | yes (headers) | Vulkan's declarations |
| [GLFW](https://github.com/glfw/glfw) | 3.5.1 | `d9d6f0f1f967` | Zlib | yes | Window and input |
| [glm](https://github.com/g-truc/glm) | 1.0.3 | `8d1fd52e5ab5` | MIT (or Happy Bunny) | yes (headers) | Math |
| [EnTT](https://github.com/skypjack/entt) | 4.0.0 | `85c6bba01404` | MIT | yes (headers) | Storage of entities and components |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics) | 5.7.0 | `cf16769bb0ed` | MIT | yes | What is solid, falls and collides |
| [stb_image](https://github.com/nothings/stb) | 2.34 | `21866938dc82` | public domain or MIT | yes | Reading JPEG |
| [Lua](https://www.lua.org) | 5.4.9 | `312b9efaa106` | MIT | yes | Scripts; built as C++ |
| [sol2](https://github.com/ThePhD/sol2) | 3.5.0 | `c1f95a773c6f` | MIT | yes (headers) | Reading what a script wants to be given |
| [miniaudio](https://github.com/mackron/miniaudio) | 0.11.26 | `877ea4a7c260` | public domain or MIT-0 | yes | Reading WAV, FLAC and MP3, and the way to the speakers |
| [Dear ImGui](https://github.com/ocornut/imgui), docking | 1.93.1 | `144727fad6de` | MIT | no | The editor's interface |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | `2d0a9359a60c` | MIT | no | Tests |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | 1.10.2611 | `dxc_2026_11_26.zip`, `linux_dxc_2026_11_25.x86_x64.tar.gz` | University of Illinois (LLVM), parts MIT, `dxil.dll` under Microsoft's terms | no | HLSL to SPIR-V while building, and in the editor for materials made of nodes: for that `dxcompiler.dll` (or `libdxcompiler.so`) is copied beside it, without `dxil.dll` |

In this repository, in the editor (`editor/Fonts`), as they are in the release:

| Font | Version | By | Licence |
|---|---|---|---|
| [Inter](https://github.com/rsms/inter), Regular, Medium and SemiBold | 4.1 | The Inter Project Authors | SIL Open Font License 1.1, `Inter-LICENSE.txt` beside it |

In this repository, for the tests only (`tests/Assets/Skies`), as they were downloaded, 1024 x 512:

| Picture | By | From | Licence |
|---|---|---|---|
| `kloofendal_48d_partly_cloudy_puresky.hdr` | Greg Zaal, sky by Jarod Guest | [Poly Haven](https://polyhaven.com/a/kloofendal_48d_partly_cloudy_puresky) | CC0 |
| `studio_small_09.hdr` | Sergej Majboroda | [Poly Haven](https://polyhaven.com/a/studio_small_09) | CC0 |

Only for developers, by `tools/BuildValidationLayers.cmake`, never shipped:

| Library | Version | Commit | Licence |
|---|---|---|---|
| [Vulkan-ValidationLayers](https://github.com/KhronosGroup/Vulkan-ValidationLayers) | 1.4.352 | `aaf110dd4cd2` | Apache-2.0 |
| [Vulkan-Utility-Libraries](https://github.com/KhronosGroup/Vulkan-Utility-Libraries) | 1.4.352 | `28d3b5930a6d` | Apache-2.0 |
| [SPIRV-Headers](https://github.com/KhronosGroup/SPIRV-Headers) | as the layers ask | `fe44b2002bf7` | MIT |
| [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools) | as the layers ask | `18b08af19b08` | Apache-2.0 |

Chosen and checked for the coming milestones, not fetched yet:

| Library | Version | Commit | Licence | Milestone |
|---|---|---|---|---|
| [Lua](https://github.com/lua/lua) | 5.4.9 | `312b9efaa106` | MIT | 5 |
| [sol2](https://github.com/ThePhD/sol2) | develop, 7 Mar 2025 | `c1f95a773c6f` | MIT | 5 |
