# Dear ImGui

[Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut, release `v1.92.9b` (the release KF4 holyland
vendors), copied from the release unchanged. MIT licence: see `LICENSE.txt`.

It draws the F1 menu (`port/ui/menu.cpp`, docs/F1_MENU.md) over the game's picture.

| file | what it is |
| --- | --- |
| `imgui*.cpp`, `imgui*.h`, `imconfig.h`, `imstb_*.h` | the library |
| `backends/imgui_impl_sdl3.*` | the platform backend: SDL3's events, the mouse, the keyboard and game controllers |
| `backends/imgui_impl_opengl3.*`, `backends/imgui_impl_opengl3_loader.h` | the renderer backend: OpenGL 3.3 or GLES 3.0 (detected at run time; the port gives it SDL's GL functions through `imgl3wInit2`) |

Not copied: the demo, the examples, the misc folder and the other backends.

Keep these files as they are upstream, so they can be updated by copying a newer release over them. The port's own
code goes in `port/ui/`.
