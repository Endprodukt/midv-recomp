# The Linux build. The programs are the Windows ones; what they ask Windows for is answered by src/platform/linux (files,
# threads, processes, sockets by the system's own, windows, sound and controllers by SDL3). docs/LINUX.md.
#
#   cmake -S pc -B <build folder on Linux> -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build <build folder>
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Microsoft's compiler does not use the rules these switch off, and the sources were written with it
add_compile_options(-fno-strict-aliasing -fwrapv -ffp-contract=off -fno-math-errno -w
  "$<$<COMPILE_LANGUAGE:CXX>:-fpermissive>" -include ${CMAKE_SOURCE_DIR}/src/platform/linux/msvc.h)
add_compile_options($<$<CONFIG:Release>:-g1>)
include_directories(BEFORE ${CMAKE_SOURCE_DIR}/src/platform/linux/win32)
# the C++ runtime inside the programs, as on Windows: a distribution's own may be older
add_link_options(-static-libstdc++ -static-libgcc -Wl,--wrap=fopen)

add_library(linux_base STATIC src/platform/linux/base.cpp src/platform/linux/net.cpp)
target_include_directories(linux_base PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(linux_base PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

# SDL3 (third_party/SDL3/lib, built from the release's source with tools/linux/sdl3.sh): beside the programs
# (the program looks for libSDL3.so.0 beside itself, and names no folder of the machine it was built on)
set(CMAKE_INSTALL_RPATH "$ORIGIN")
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
file(COPY "${CMAKE_SOURCE_DIR}/third_party/SDL3/lib/libSDL3.so.0" DESTINATION "${CMAKE_BINARY_DIR}/bin")
add_library(SDL3 SHARED IMPORTED)
set_target_properties(SDL3 PROPERTIES IMPORTED_LOCATION "${CMAKE_SOURCE_DIR}/third_party/SDL3/lib/libSDL3.so.0"
  INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/SDL3/include")

# the pictures the programs carry: the list of assets/cruisn_launcher.rc, and the games' icons as PNG files
file(STRINGS assets/cruisn_launcher.rc rc_lines)
set(res_asm "")
set(res_list "")
set(res_files "")
set(res_n 0)
foreach(line IN LISTS rc_lines)
  set(res_name "")
  if(line MATCHES "^([A-Z0-9_]+) RCDATA \"([^\"]+)\"")
    set(res_name "${CMAKE_MATCH_1}")
    set(res_file "${CMAKE_SOURCE_DIR}/assets/${CMAKE_MATCH_2}")
  elseif(line MATCHES "^([0-9]+) ICON \"([^\"]+)\\.ico\"")
    set(res_name "ICON_${CMAKE_MATCH_1}")
    set(res_file "${CMAKE_SOURCE_DIR}/assets/${CMAKE_MATCH_2}-icon.png")
  endif()
  if(res_name)
    math(EXPR res_n "${res_n}+1")
    string(APPEND res_asm "asm(\".section .rodata\\n.balign 16\\nmidv_res_${res_n}:\\n.incbin \\\"${res_file}\\\"\\nmidv_end_${res_n}:\\n.previous\");\nextern \"C\" const unsigned char midv_res_${res_n}[], midv_end_${res_n}[];\n")
    string(APPEND res_list "\t{\"${res_name}\", midv_res_${res_n}, midv_end_${res_n}},\n")
    list(APPEND res_files "${res_file}")
  endif()
endforeach()
set(res_cpp "${CMAKE_BINARY_DIR}/midv_resources.cpp")
file(CONFIGURE OUTPUT "${res_cpp}" CONTENT "struct MidvResource { const char *name; const unsigned char *data, *end; };\nextern const MidvResource midv_resources[];\n@res_asm@const MidvResource midv_resources[] = {\n@res_list@\t{nullptr, nullptr, nullptr}};\n" @ONLY)
set_source_files_properties("${res_cpp}" PROPERTIES OBJECT_DEPENDS "${res_files}")

add_library(linux_window STATIC src/platform/linux/window.cpp src/platform/linux/audio.cpp src/platform/linux/input.cpp
  src/platform/linux/resources.cpp "${res_cpp}")
target_include_directories(linux_window PUBLIC src third_party/vulkan/include)
target_link_libraries(linux_window PUBLIC linux_base SDL3 GL)
