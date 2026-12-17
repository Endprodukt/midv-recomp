# The CHD reader (MAME's compressed hard disk images; California Speed's game is on one). Owned by src/machine/chd_reader.*
# LZMA: Igor Pavlov's public-domain decoder (third_party/lzma, only the files the decoder needs); deflate: miniz.
add_library(chd STATIC
  src/machine/chd_reader.cpp
  third_party/lzma/LzmaDec.c)
target_include_directories(chd PUBLIC src PRIVATE third_party/lzma)
target_link_libraries(chd PUBLIC miniz)
target_compile_features(chd PUBLIC cxx_std_20)

# development tool: prints a CHD's header and metadata, verifies every hunk against the header's data SHA-1, dumps sectors
add_executable(chdtest tools/chdtest/chdtest.cpp)
target_link_libraries(chdtest PRIVATE chd)
include(${CMAKE_CURRENT_LIST_DIR}/ide.cmake)
