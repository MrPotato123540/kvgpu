# Where `engine/` comes from and what we changed

`engine/` is a copy of one version of HPL2 Handyman, not a GitHub fork.

| | |
|---|---|
| Source | https://github.com/FridiNaTor1/HPL2-handyman |
| Commit | `daf0a23a38434958081c5877363ea343695fd5e9` (version 1.5) |
| Imported | 29 December 2026 |
| Licence | GPL-3.0-or-later, text in `engine/LICENSE` |

The licence file and the copyright lines in the sources are unchanged.

[`HPL2_DIFFERENCES.md`](HPL2_DIFFERENCES.md) compares this engine with the one of *A Machine for Pigs*.

## Left out

These files were never in this repository, nor in its history.

| File | Reason |
|---|---|
| `HPL2/dependencies.zip` | Contains the Autodesk FBX SDK, FMOD headers and compiled libraries that we may not distribute. The two open parts that the build needs (OALWrapper, binreloc) are in `engine/HPL2/dependencies/`. The other libraries come from the distribution; Newton and AngelScript are built from pinned sources. |
| `amnesia-the-dark-descent/src/game/platform/vita/gxm-shader-cache-v1/` | Vita shaders compiled with Sony's closed compiler. Not used on Linux. |
| `Lux.ico`, `Lux.icns`, `launcher_bg.jpg`, `App.ico`, `icon0.png`, the Linux and Android icons | Artwork with the game's branding. |
| `amnesia-the-dark-descent/src/launcher/glut32.lib` | Compiled library of unknown origin, for the old Windows launcher. |

The Windows, macOS, Android and Vita packages can therefore not be built from this copy. We only target Linux.

## Our changes

Files changed on the first day also carry a note `kvgpu, 2026-12-29`.

| Date | File | Change |
|---|---|---|
| 2026-12-29 | `.gitignore` | Removed the `dependencies/` line, those sources are now in the repository. |
| 2026-12-29 | `amnesia-the-dark-descent/src/game/CMakeLists.txt` | A plain 16×16 icon made by CMake replaces the game's icon. |
| 2026-12-29 | 76 files in `HPL2/core/` and `amnesia-the-dark-descent/src/game/` | `HPL2_VITA` is split into `HPL2_FORWARD_RENDERER` (single pass renderer), `HPL2_LOW_SPEC` (small textures, memory and physics settings) and `HPL2_VITA` (Sony platform only). |
| 2026-12-29 | `HPL2/core/.../impl/*KvGpu*`, `ForwardBackend.h`, `PerfProbe`, `InputScript`, `game-common/LuxBench` | New: the engine side of our GPU, time measurement, scripted key presses, `--bench` and draw statistics. |
| 2026-12-29 | `HPL2/core/sources/impl/PlatformUnix.cpp` | The FLTK header is only needed with SDL1. |
| 2026-12-29 | `HPL2/core/sources/gui/GuiGfxElement.cpp` | Fixed a crash with a text cursor that has no animation. |
| 2026-12-29 | `HPL2/dependencies/OALWrapper/` | Stored with the changes that Handyman's `PatchOALWrapper.cmake` makes, so the build does not modify files in the repository. |
| 2026-12-30 | `HPL2/core/.../resources/DerivedCache`, `BinaryBuffer.cpp`, `WorldLoaderHplMap.cpp`, `MeshLoaderCollada.cpp`, `World.cpp` | Prepared maps, models and path networks go to `~/.cache/hpl2` instead of the game folder. |
| 2026-12-30 | `HPL2/core/sources/engine/Engine.cpp` | Sleeps 1 ms instead of spinning when idle; game logic is timed separately. |
| 2026-12-30 | `HPL2/core/sources/scene/SubMeshEntity.cpp`, `include/scene/SkinningKernel.h`, `tests/SkinningKernelTest.cpp` | Skinning is in a file of its own and uses vector instructions. |
| 2026-12-30 | `HPL2/core/sources/graphics/RenderList.cpp` | With our GPU, solid objects are sorted front to back instead of by state. |
| 2026-12-30 | `amnesia-the-dark-descent/src/launcher/glut.h` | Deleted. Its notice allows distribution but does not mention changes. Only the SDL1 launcher for Windows used it. |
| 2026-12-30 | `HPL2/core/include/graphics/TriangleOrder.h`, `sources/impl/LowLevelGraphicsKvGpu.cpp`, `tests/TriangleOrderTest.cpp` | Triangles are reordered for the GPU's vertex cache when a mesh loads. |
| 2026-12-30 | `HPL2/core/sources/system/String.cpp`, `sources/impl/LowLevelSystemSDL.cpp`, `sources/impl/PlatformUnix.cpp`, `cmake/PatchOALWrapper.cmake`, `OALWrapper/sources/OAL_Helper.cpp` | UTF-8 text no longer depends on the system's locale. |
| 2027-01-01 | `CMakeLists.txt` | New: builds `HPL2/core` once and both games with it. |
| 2027-01-01 | `game-common/` | New folder for code that both games use: `LuxBench` and four policy headers of Handyman, moved here from `amnesia-the-dark-descent/src/game/`. |
| 2027-01-01 | `amnesia-the-dark-descent/src/game/CMakeLists.txt`, `src/BuildScripts/` | The program is called `amnesia-the-dark-descent`, before it was `Amnesia.bin.x86_64`. |
| 2027-01-01 | `HPL2/core/include/engine/GameRules.h`, `graphics/PostEffect_ColorGrading`, and lights, animations, models, physics, sounds and maps in `HPL2/core/` | What *A Machine for Pigs* needs, see [`HPL2_DIFFERENCES.md`](HPL2_DIFFERENCES.md). Nothing changes for *The Dark Descent*. |

## A Machine for Pigs

`engine/amnesia-a-machine-for-pigs/` is the game code of the second game. It uses the same `engine/HPL2`.

| | |
|---|---|
| Source | https://github.com/FrictionalGames/AmnesiaAMachineForPigs, folder `Game/src/game` |
| Commit | `88f378f158cdd702e110335818e3b397e4c14ae2` |
| Imported | 1 January 2027 |
| Licence | GPL-3.0-or-later, same text as `engine/LICENSE` |

The first commit holds the `.cpp` and `.h` files of that folder unchanged. Left out: the icons and project files for Windows and macOS, the unused `_old/` folder, both launchers, and the game's own copy of HPL2.

Files changed after that carry a note `Modified: kvgpu, 2027-01-01`. The changes are those that Handyman and we made to *The Dark Descent*, applied to the second game: SDL2 input, 64-bit and GCC fixes, screen effects on our GPU, fixed graphics settings, `--bench` and the exit code. Not taken over: Android and Vita code, the import of custom stories, the size of hint texts and the ultrawide correction. `LuxInsanityHandler.cpp` and `LuxProp_OilBarrel.cpp` are not compiled, as in the original project.
