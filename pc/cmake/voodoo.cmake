# The 3dfx Voodoo 1 (Atari Seattle: California Speed). Owned by src/video/voodoo/*
# MAME's voodoo device ported by tools/port_voodoo.py (voodoo.*, voodoo_render.*, voodoo_regs.h, rgbutil.*); the
# framework it needs in voodoo_compat.*, the public class in voodoo1.*. The MAME scheduler port is in target machine.
add_library(voodoo1 STATIC
  src/video/voodoo/voodoo.cpp
  src/video/voodoo/voodoo_2.cpp
  src/video/voodoo/voodoo_banshee.cpp
  src/video/voodoo/voodoo_render.cpp
  src/video/voodoo/rgbutil.cpp
  src/video/voodoo/voodoo_compat.cpp
  src/video/voodoo/voodoo1.cpp)
target_include_directories(voodoo1 PUBLIC src)
target_link_libraries(voodoo1 PUBLIC machine)
target_compile_features(voodoo1 PUBLIC cxx_std_20)
if(MSVC)
  # the rasterizer's templates (MAME's predefined rasterizers) make one big object file
  target_compile_options(voodoo1 PRIVATE /bigobj)
endif()

# development test, headless: programs the Voodoo as a game would, draws, writes a PNG
add_executable(voodootest tools/voodootest/voodootest.cpp)
target_link_libraries(voodootest PRIVATE voodoo1)

# the picture against MAME's: its recorded writes to the chip into this one (tools/mamecmp/README.md)
add_executable(voodoo_replay tools/mamecmp/voodoo_replay.cpp)
target_link_libraries(voodoo_replay PRIVATE voodoo1)

# the Voodoo on the GPU (California Speed's internal resolution, widescreen, textures)
include(cmake/voodoo_gpu.cmake)
