# The Linux package: a folder that is unpacked anywhere (docs/LINUX.md) - the program, a starter script per game, SDL3,
# the menus' fonts, the recompiled modules, the documents. `ninja package_linux` makes it, and the archive beside it.
set(package_dir "${CMAKE_BINARY_DIR}/package/MidV-Recomp-Linux")
string(REPLACE ";" "|" package_modules "${CRUISN_MODULE_FILES}")
add_custom_target(package_linux
  COMMAND ${CMAKE_COMMAND} -DDST=${package_dir} -DSRC=${CMAKE_SOURCE_DIR} "-DPROGRAM=$<TARGET_FILE:cruisn_launcher>" "-DMODULE_LIST=${package_modules}"
          -P ${CMAKE_SOURCE_DIR}/cmake/linux_bundle.cmake
  DEPENDS cruisn_launcher ${CRUISN_MODULE_FILES} VERBATIM)
