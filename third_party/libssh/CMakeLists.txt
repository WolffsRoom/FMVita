# libssh is not part of VitaSDK, so it is built here. The first build downloads
# the release tarball; the checksum pins it. vita.patch and the options are from
# pythoninthegrass/vita_ssh (libs/libssh).
include(ExternalProject)

set(LIBSSH_PREFIX ${CMAKE_CURRENT_BINARY_DIR}/install)
file(MAKE_DIRECTORY ${LIBSSH_PREFIX}/include)

ExternalProject_Add(libssh_build
  URL https://www.libssh.org/files/0.12/libssh-0.12.2.tar.xz
  URL_HASH SHA256=49560f677d96e3706a904ac2de1116e25f3680937d51e5c92198fcba4a1c1e9f
  PATCH_COMMAND patch -p1 -i ${CMAKE_CURRENT_SOURCE_DIR}/vita.patch
  CMAKE_ARGS
    -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}
    -DCMAKE_INSTALL_PREFIX=${LIBSSH_PREFIX}
    -DCMAKE_INSTALL_LIBDIR=lib
    -DCMAKE_BUILD_TYPE=Release
    -DBUILD_SHARED_LIBS=OFF
    # vita-elf-create rejects the relocations of position independent code.
    -DCMAKE_POSITION_INDEPENDENT_CODE=OFF
    -DWITH_EXAMPLES=OFF
    -DWITH_NACL=OFF
    -DOPENSSL_ROOT_DIR=$ENV{VITASDK}/arm-vita-eabi
    -DOPENSSL_USE_STATIC_LIBS=TRUE
    -DTHREADS_HAVE_PTHREAD_ARG=NO
    # Threads made with sceKernelCreateThread have no TLS block.
    -DHAVE_GCC_THREAD_LOCAL_STORAGE=OFF
  BUILD_BYPRODUCTS ${LIBSSH_PREFIX}/lib/libssh.a
)

add_library(ssh STATIC IMPORTED GLOBAL)
set_target_properties(ssh PROPERTIES
  IMPORTED_LOCATION ${LIBSSH_PREFIX}/lib/libssh.a
  INTERFACE_INCLUDE_DIRECTORIES ${LIBSSH_PREFIX}/include
  # Without these the public headers leave out the server side.
  INTERFACE_COMPILE_DEFINITIONS "WITH_SERVER;LIBSSH_STATIC"
  INTERFACE_LINK_LIBRARIES "crypto;z;pthread"
)
add_dependencies(ssh libssh_build)
