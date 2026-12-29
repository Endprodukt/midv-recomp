# The modules that come with the programs: the games' programs recompiled from the ROMs (see README.md beside this file).
#
#   CRUISN_ROMS       the folder with crusnusa.zip, crusnwld.zip, offroadc.zip and crusnexo.zip (MAME sets:
#                     merged, non-merged or split), and calspeed.zip with its disk in MAME's layout, calspeed/calspeed.chd; likewise
#                     sfrush.zip with sfrush/sfrush.chd and sfrushrk.zip with sfrushrk/sfrushrk.chd
#   CRUISN_MODULES    the versions a module is made for: the ones the game programs offer
#
# With CRUISN_ROMS set and Zig in third_party/zig, every build makes build/modules/<version>.dll (the headless tool runs
# the version from the ROMs and writes its code as C++, Zig compiles it: cruisn_mkmodule) and the package step puts them
# beside the programs (bundle.cmake). A module is made again when the headless tool or the processor cores change: it
# belongs to one build of the program. Without ROMs or without Zig nothing is made, and a program without its module
# translates the code when the ROMs are loaded.
set(CRUISN_ROMS "" CACHE PATH "folder with crusnusa.zip / crusnwld.zip / offroadc.zip / crusnexo.zip / calspeed.zip (+ calspeed/calspeed.chd) / sfrush.zip, sfrushrk.zip, sf2049.zip, sf2049se.zip, cartfury.zip (likewise): the modules that come with the programs are recompiled from them")
set(CRUISN_MODULES "4.5;world-2.4;world-2.5;world-1.3;offroad-1.63;exotica-2.4;calspeed-2.1a;sfrush-1.06;sfrushrk-1.2;sf2049-1.04;sf2049se-1.00;cartfury-1.00" CACHE STRING "versions a recompiled module is made for")
set(CRUISN_ZIG "${CMAKE_SOURCE_DIR}/third_party/zig/zig.exe")
set(CRUISN_MODULE_FILES "")
set(module_ext dll)
if(NOT WIN32)   # (Linux: the system's C++ compiler, and a shared object)
  set(CRUISN_ZIG "${CMAKE_CXX_COMPILER}")
  set(module_ext so)
endif()

add_executable(cruisn_mkmodule tools/recomp/mkmodule.cpp src/platform/recomp_make.cpp)
target_include_directories(cruisn_mkmodule PRIVATE src)
if(NOT WIN32)
  target_link_libraries(cruisn_mkmodule PRIVATE linux_base)
endif()

if(CRUISN_ROMS AND EXISTS "${CRUISN_ZIG}")
  set(module_dir ${CMAKE_BINARY_DIR}/modules)
  file(MAKE_DIRECTORY ${module_dir})
  foreach(v IN LISTS CRUISN_MODULES)
    # (Cruis'n Exotica is the Zeus 2 board: its own headless tool runs the program, src/main_zeus2_headless.cpp)
    set(generator cruisn_headless)
    set(generator_sources "")
    # (California Speed is the Seattle board, a MIPS CPU: src/main_seattle_headless.cpp, src/cpu/mips3/mips3_recomp.cpp; the
    #  game's program comes from the disk, calspeed/calspeed.chd beside the zip)
    set(extra_depends "")
    if(v MATCHES "^calspeed")
      set(zip "${CRUISN_ROMS}/calspeed.zip")
      set(generator calspeed_headless)
      set(generator_sources src/machine/seattle.cpp src/machine/seattle.h src/audio/dcs2.cpp src/audio/dcs2.h
                            src/emu/mame_sched.cpp src/emu/mame_sched.h src/machine/pci_ide.cpp src/machine/chd_reader.cpp
                            src/cpu/mips3/mips3.cpp src/cpu/mips3/mips3_recomp.cpp)
      set(extra_depends src/cpu/mips3/mips3.h src/cpu/mips3/mips3_ops.h src/cpu/mips3/mips3_recomp_registry.h src/cpu/mips3/mips3_rc_bridge.h)
    elseif(v MATCHES "^sf2049" OR v MATCHES "^cartfury")
      # (San Francisco Rush 2049, the Vegas board's Denver form: the same tool; sf2049.zip with sf2049/sf2049.chd, the
      #  Special Edition's sf2049se.zip with sf2049se/sf2049se.chd. CART Fury, the Vegas board with a Voodoo 3:
      #  cartfury.zip with cartfury/cartfury.chd)
      set(zip "${CRUISN_ROMS}/sf2049.zip")
      if(v MATCHES "^sf2049se")
        set(zip "${CRUISN_ROMS}/sf2049se.zip")
      elseif(v MATCHES "^cartfury")
        set(zip "${CRUISN_ROMS}/cartfury.zip")
      endif()
      if(NOT EXISTS "${zip}")
        message(STATUS "No ${zip}: no recompiled module of ${v}")
        continue()
      endif()
      set(generator calspeed_headless)
      set(generator_sources src/machine/seattle.cpp src/machine/seattle.h src/machine/vegas.cpp src/machine/vegas.h src/audio/dcs2.cpp src/audio/dcs2.h
                            src/emu/mame_sched.cpp src/emu/mame_sched.h src/machine/pci_ide.cpp src/machine/chd_reader.cpp
                            src/cpu/mips3/mips3.cpp src/cpu/mips3/mips3_recomp.cpp)
      set(extra_depends src/cpu/mips3/mips3.h src/cpu/mips3/mips3_ops.h src/cpu/mips3/mips3_recomp_registry.h src/cpu/mips3/mips3_rc_bridge.h)
    elseif(v MATCHES "^sfrush")
      # (San Francisco Rush and The Rock, the Flagstaff board: the same tool; the sound board CAGE has a TMS320C31. A ROM
      #  folder without them: no modules of these two, the others are made)
      set(zip "${CRUISN_ROMS}/sfrush.zip")
      if(v MATCHES "^sfrushrk")
        set(zip "${CRUISN_ROMS}/sfrushrk.zip")
      endif()
      if(NOT EXISTS "${zip}")
        message(STATUS "No ${zip}: no recompiled module of ${v}")
        continue()
      endif()
      set(generator calspeed_headless)
      set(generator_sources src/machine/seattle.cpp src/machine/seattle.h src/machine/rush.cpp src/audio/cage.cpp src/audio/cage.h
                            src/emu/mame_sched.cpp src/emu/mame_sched.h src/machine/pci_ide.cpp src/machine/chd_reader.cpp
                            src/cpu/mips3/mips3.cpp src/cpu/mips3/mips3_recomp.cpp)
      set(extra_depends src/cpu/mips3/mips3.h src/cpu/mips3/mips3_ops.h src/cpu/mips3/mips3_recomp_registry.h src/cpu/mips3/mips3_rc_bridge.h)
    elseif(v MATCHES "^exotica")
      set(zip "${CRUISN_ROMS}/crusnexo.zip")
      set(generator exotica_headless)
      set(generator_sources src/machine/midzeus2.cpp src/machine/midzeus2.h src/video/zeus2.cpp src/video/zeus2.h
                            src/audio/dcs2.cpp src/audio/dcs2.h src/emu/mame_sched.cpp src/emu/mame_sched.h)
    elseif(v MATCHES "^world")
      set(zip "${CRUISN_ROMS}/crusnwld.zip")
    elseif(v MATCHES "^offroad")
      set(zip "${CRUISN_ROMS}/offroadc.zip")
    else()
      set(zip "${CRUISN_ROMS}/crusnusa.zip")
    endif()
    add_custom_command(OUTPUT ${module_dir}/${v}.${module_ext}
      COMMAND cruisn_mkmodule --generator $<TARGET_FILE:${generator}> --zig ${CRUISN_ZIG} --src ${CMAKE_SOURCE_DIR}/src
              --rom ${zip} --ver ${v} --out ${module_dir}/${v}.${module_ext} --work ${module_dir}/work-${v} --cache ${module_dir}/zig-cache
      DEPENDS ${generator} cruisn_mkmodule ${generator_sources} src/compat/cruisn_rc_module.cpp src/compat/cruisn_rc_host.h src/compat/emu_compat.h
              src/cpu/tms320c3x/320c3x_ops.ipp src/cpu/tms320c3x/tms320c3x.cpp src/cpu/tms320c3x/tms320c3x.h
              src/cpu/adsp2100/adsp2100.cpp src/cpu/adsp2100/adsp2100.h src/cpu/adsp2100/2100ops.hxx src/cpu/adsp2100/adsp2100_jit.hxx
              ${extra_depends}
      COMMENT "Recompiling the program of version ${v} from ${zip}"
      VERBATIM)
    list(APPEND CRUISN_MODULE_FILES ${module_dir}/${v}.${module_ext})
  endforeach()
  add_custom_target(cruisn_modules ALL DEPENDS ${CRUISN_MODULE_FILES})
  message(STATUS "Recompiled modules: ${CRUISN_MODULES} from ${CRUISN_ROMS}")
elseif(CRUISN_ROMS)
  message(WARNING "CRUISN_ROMS is set, but there is no Zig in third_party/zig: no recompiled modules are made")
endif()
