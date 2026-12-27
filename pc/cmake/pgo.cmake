# Profile-guided optimisation of the program (MSVC; docs/PERFORMANCE.md, "The compiler learns from a race").
#   -DCRUISN_PGO=generate   the program counts what it runs, for tools/pgo/train.py
#   -DCRUISN_PGO=off        a plain build
# Otherwise the program is linked with the counts of the training runs, third_party/pgo/midv.pgd, if they are there (as Zig
# they are not in git). Functions changed since the training are compiled without counts. The results are the same bit
# for bit in all three; only the speed differs.
set(CRUISN_PGO "" CACHE STRING "profile-guided optimisation of the program: empty (with the counts in third_party/pgo), generate or off")
set(pgo_counts "${CMAKE_SOURCE_DIR}/third_party/pgo/midv.pgd")
set(pgo_mode "")
if(MSVC AND CRUISN_PGO STREQUAL "generate")
  set(pgo_mode generate)
elseif(MSVC AND CRUISN_PGO STREQUAL "" AND EXISTS "${pgo_counts}")
  set(pgo_mode use)
  # (the linker writes into the file it is given: a copy)
  configure_file("${pgo_counts}" "${CMAKE_BINARY_DIR}/pgo/midv.pgd" COPYONLY)
endif()
if(pgo_mode)
  message(STATUS "profile-guided optimisation: ${pgo_mode}")
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/pgo")
  add_compile_options($<$<CONFIG:Release>:/GL>)
  set(CMAKE_STATIC_LINKER_FLAGS_RELEASE "${CMAKE_STATIC_LINKER_FLAGS_RELEASE} /LTCG")
  set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /LTCG /INCREMENTAL:NO")
endif()
function(cruisn_pgo target)
  if(pgo_mode STREQUAL "generate")
    target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:/FASTGENPROFILE:PGD=${CMAKE_BINARY_DIR}/pgo/midv.pgd>")
  elseif(pgo_mode STREQUAL "use")
    target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:/USEPROFILE:PGD=${CMAKE_BINARY_DIR}/pgo/midv.pgd>")
  endif()
endfunction()
