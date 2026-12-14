# The modules that come with the programs: the games' programs recompiled from the ROMs (see README.md beside this file).
#
#   CRUISN_ROMS       the folder with crusnusa.zip, crusnwld.zip, offroadc.zip and wargods.zip (MAME sets: merged, non-merged or
#                     split; War Gods' disk image in the folder wargods beside its zip, as MAME has it)
#   CRUISN_MODULES    the versions a module is made for: the ones the game programs offer
#
# With CRUISN_ROMS set and Zig in third_party/zig, every build makes build/modules/<version>.dll (the headless tool runs
# the version from the ROMs and writes its code as C++, Zig compiles it: cruisn_mkmodule) and the package step puts them
# beside the programs (bundle.cmake). A module is made again when the headless tool or the processor cores change: it
# belongs to one build of the program. Without ROMs or without Zig nothing is made, and a program without its module
# translates the code when the ROMs are loaded.
set(CRUISN_ROMS "" CACHE PATH "folder with crusnusa.zip / crusnwld.zip / offroadc.zip: the modules that come with the programs are recompiled from them")
set(CRUISN_MODULES "4.5;world-2.4;world-2.5;offroad-1.63;wargods" CACHE STRING "versions a recompiled module is made for")
set(CRUISN_ZIG "${CMAKE_SOURCE_DIR}/third_party/zig/zig.exe")
set(CRUISN_MODULE_FILES "")

add_executable(cruisn_mkmodule tools/recomp/mkmodule.cpp src/platform/recomp_make.cpp)
target_include_directories(cruisn_mkmodule PRIVATE src)

if(CRUISN_ROMS AND EXISTS "${CRUISN_ZIG}")
  set(module_dir ${CMAKE_BINARY_DIR}/modules)
  file(MAKE_DIRECTORY ${module_dir})
  foreach(v IN LISTS CRUISN_MODULES)
    if(v MATCHES "^world")
      set(zip "${CRUISN_ROMS}/crusnwld.zip")
    elseif(v MATCHES "^offroad")
      set(zip "${CRUISN_ROMS}/offroadc.zip")
    elseif(v MATCHES "^wargods")
      set(zip "${CRUISN_ROMS}/wargods.zip")
    else()
      set(zip "${CRUISN_ROMS}/crusnusa.zip")
    endif()
    add_custom_command(OUTPUT ${module_dir}/${v}.dll
      COMMAND cruisn_mkmodule --generator $<TARGET_FILE:cruisn_headless> --zig ${CRUISN_ZIG} --src ${CMAKE_SOURCE_DIR}/src
              --rom ${zip} --ver ${v} --out ${module_dir}/${v}.dll --work ${module_dir}/work-${v} --cache ${module_dir}/zig-cache
      DEPENDS cruisn_headless cruisn_mkmodule src/compat/cruisn_rc_module.cpp src/compat/cruisn_rc_host.h src/compat/emu_compat.h
              src/cpu/tms320c3x/320c3x_ops.ipp src/cpu/tms320c3x/tms320c3x.cpp src/cpu/tms320c3x/tms320c3x.h
              src/cpu/adsp2100/adsp2100.cpp src/cpu/adsp2100/adsp2100.h src/cpu/adsp2100/2100ops.hxx src/cpu/adsp2100/adsp2100_jit.hxx
      COMMENT "Recompiling the program of version ${v} from ${zip}"
      VERBATIM)
    list(APPEND CRUISN_MODULE_FILES ${module_dir}/${v}.dll)
  endforeach()
  add_custom_target(cruisn_modules ALL DEPENDS ${CRUISN_MODULE_FILES})
  message(STATUS "Recompiled modules: ${CRUISN_MODULES} from ${CRUISN_ROMS}")
elseif(CRUISN_ROMS)
  message(WARNING "CRUISN_ROMS is set, but there is no Zig in third_party/zig: no recompiled modules are made")
endif()
