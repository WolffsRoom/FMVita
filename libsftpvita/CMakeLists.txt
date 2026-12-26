add_library(sftpvita STATIC
  server.c
  sftp.c
  path.c
)
target_include_directories(sftpvita
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../libftpvita
)
# sftp_server_init is deprecated in favour of a callback API that would not let
# us choose the file calls.
target_compile_options(sftpvita PRIVATE -Wno-deprecated-declarations)
target_link_libraries(sftpvita PUBLIC ssh ftpvita)
