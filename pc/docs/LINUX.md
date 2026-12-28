# The Linux build (Steam Deck)

One program from the same sources as on Windows. The game programs, the launcher, the renderers and the input code are
not forked: `src/platform/linux` gives them the Windows calls they use.

## How it is made

| Part | Linux |
|---|---|
| `src/platform/linux/win32/` | the headers of the Windows calls that are used (`windows.h`, `dinput.h`, `audioclient.h`, `winsock2.h`, ...); first in the include path (`cmake/linux.cmake`) |
| `base.cpp` | files (`\` is `/`; a name that is not there as written is looked for in any case; `fopen` too, through the linker's `--wrap`), time, events, threads, processes, memory, modules (`dlopen`), a crash's report |
| `window.cpp` | windows, messages, keys, monitors, dialogs, `wgl*` and the Vulkan surface over SDL3 |
| `imgui_window.cpp` | the menu's window side (instead of `imgui_impl_win32.cpp`); a text field starts SDL's text input, which brings up Steam's keyboard |
| `audio.cpp` | the shared-mode part of WASAPI that `audio_wasapi.cpp` uses, over an SDL audio stream; the menu's sounds; the voice chat's microphone |
| `input.cpp` | DirectInput's part for wheels and plain joysticks, over SDL's joysticks and haptics (constant force, damper) |
| `net.cpp` | the lobby's HTTP (libcurl, loaded at run time), the network adapters; sockets are the system's |
| `splash.cpp`, `resources.cpp`, `main.cpp` | the loading picture, the pictures of `assets/cruisn_launcher.rc`, the start |
| `src/cpu/jit_abi.h` | the x86 translators write calls for Windows' calling convention; small stubs change the registers |

Pads are read by `src/input/sdl_pads.cpp` as on Windows, only always (there is no XInput), so an Xbox pad's bindings are
those of Steam's virtual pad. `#ifdef _WIN32` in the common sources marks the few places that differ: the crash report's
symbols, the display's names, the shortcut, the launcher's words (`kLinux`), the module maker's compiler, Vulkan's surface.
The menu's letters: `C:/Windows/Fonts/...` is answered with `fonts/` beside the program (`midv_path`).

Different on purpose:
* the pause menu is on the left stick's button as well as on Home (`input/actions.def`): Home is Steam's;
* the first start in Steam's gaming mode (`SteamDeck` / `SteamGamepadUI`) writes a configuration with Big Picture and the
  whole screen; an existing configuration is not touched;
* outputs: the network (TCP) only; MameHooker's window messages are Windows' own;
* no `--perf` stack watcher (`stall_watch`) and no `vblank_clock`: the pace comes from the presentation engine.

## Building

A Linux with GCC 13 or newer, CMake 3.25, Ninja, `libgl-dev`. In `pc`:

    cmake -B ~/midv/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCRUISN_ROMS=<folder with the ROM sets>
    ninja -C ~/midv/build package_linux

makes `package/MidV-Recomp-Linux` and the archive beside it, the modules included (GCC takes about a minute and a gigabyte
for each generated file, two to four minutes a module; as many at a time as the memory holds - use `ninja -j 1` for
`cruisn_modules`). `third_party/SDL3/lib/libSDL3.so.0` is SDL 3.4.18, made with `tools/linux/sdl3.sh`.
A change to the machine makes the test tools newer than the modules and Ninja would make them all again. Where what the
recompiler writes has not changed: `touch modules/*.so`, then `ninja -t restat` with the modules (their relative and
absolute names), and look with `ninja -n package_linux`.
The binaries need the glibc of the system they are built on: Ubuntu 24.04 gives 2.38 or newer.
On Windows WSL 2 does it (sources on `/mnt/...`, the build folder in the Linux file system).

## Tests

Without a screen: `SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy`, with the program's `--hidden --shot ...`. Over Wayland a
hidden window with Vulkan waits for ever at the first presentation (no frame is ever shown): use X11 or offscreen for that.
