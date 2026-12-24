# Vendored copy of xerpi/libftpvita. The target name makes the existing
# "ftpvita" entry in target_link_libraries resolve to these sources instead of
# the archive installed with VitaSDK.
add_library(ftpvita STATIC
  ftpvita.c
  path_key.c
  transfer.c
)

target_include_directories(ftpvita PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
