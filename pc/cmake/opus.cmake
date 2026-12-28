# Opus (third_party/opus, release 1.6.1, BSD-3-Clause), the voice chat's codec (src/audio/voice_chat.cpp): the plain C
# sources in floating point, without the processors' own variants and the neural parts of the release's dnn folder.
# One voice is encoded and up to three are decoded fifty times a second: some tenths of a millisecond each.
file(GLOB opus_sources CONFIGURE_DEPENDS third_party/opus/src/*.c third_party/opus/celt/*.c third_party/opus/silk/*.c third_party/opus/silk/float/*.c)
add_library(opus STATIC ${opus_sources})
target_include_directories(opus PUBLIC third_party/opus/include
  PRIVATE third_party/opus third_party/opus/celt third_party/opus/silk third_party/opus/silk/float)
target_compile_definitions(opus PRIVATE OPUS_BUILD USE_ALLOCA HAVE_LRINTF HAVE_LRINT PACKAGE_VERSION="1.6.1")
if(MSVC)
  target_compile_options(opus PRIVATE /wd4305 /wd4334 /wd4133)
endif()
