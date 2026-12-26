cmake_minimum_required(VERSION 3.5)

# VitaSDK defines
if( NOT DEFINED CMAKE_TOOLCHAIN_FILE )
  if( DEFINED ENV{VITASDK} )
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
  message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

# Project start
project(FileManager)
include("${VITASDK}/share/vita.cmake" REQUIRED)
set(VITA_APP_NAME "FileManager")
set(VITA_TITLEID  "FILEMNGR1")
set(VITA_VERSION  "06.02")

# Flags and includes
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11 -Wl,-q -Wall -Os -Wno-unused-variable -Wno-unused-but-set-variable -Wno-format-truncation -fno-lto")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--section-start,.sceModuleInfo=0xE00000")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c+ + 11 -fno-rtti -fno-exceptions")
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d PARENTAL_LEVEL=1")
set(VITA_MAKE_FSELF_FLAGS "${VITA_MAKE_FSELF_FLAGS} -a 0x2808000000000000")

add_subdirectory(modules/kernel)
add_subdirectory(modules/user)
add_subdirectory(modules/patch)
add_subdirectory(modules/usbdevice)
add_subdirectory(libftpvita)
add_subdirectory(third_party/libssh)
add_subdirectory(libsftpvita)

include_directories(
  modules/kernel
  modules/user
)

link_directories(
  ${CMAKE_CURRENT_BINARY_DIR}
)

# Builds
FUNCTION(ADD_RESOURCES out_var)
  SET(result)
  FOREACH(ref_f ${ARGN})
  if (IS_ABSOLUTE "${ref_f}")
    SET(out_f "${ref_f}.o")
    STRING(REPLACE "${CMAKE_CURRENT_BINARY_DIR}/" "" in_f "${ref_f}")
    SET(work_dir "${CMAKE_CURRENT_BINARY_DIR}")
  else()
    SET(out_f "${CMAKE_CURRENT_BINARY_DIR}/${ref_f}.o")
    SET(in_f "${ref_f}")
    SET(work_dir "${CMAKE_SOURCE_DIR}")
  endif()
  GET_FILENAME_COMPONENT(out_dir ${out_f} DIRECTORY)
  ADD_CUSTOM_COMMAND(OUTPUT ${out_f}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${out_dir}
    COMMAND ${CMAKE_LINKER} -r -b binary -o ${out_f} ${in_f}
    DEPENDS ${ref_f}
    WORKING_DIRECTORY ${work_dir}
    COMMENT "Building resource ${out_f}"
    VERBATIM
    )
  LIST(APPEND result ${out_f})
  ENDFOREACH()
  SET(${out_var} "${result}" PARENT_SCOPE)
ENDFUNCTION()

file(GLOB res_files RELATIVE
  ${CMAKE_SOURCE_DIR}
  resources/umass.skprx
  resources/default/*.png
  resources/default/*.txt
  resources/electron/*.png
  resources/electron/*.txt
  resources/*.png
  resources/*.txt
  resources/*.bin
  resources/gif_default/*.gif
  resources/image/*.png
  l10n/*.txt
)

# ugly hack
add_resources(vitashell_res
  ${res_files}
  ${CMAKE_CURRENT_BINARY_DIR}/modules/kernel/kernel.skprx
  ${CMAKE_CURRENT_BINARY_DIR}/modules/user/user.suprx
  ${CMAKE_CURRENT_BINARY_DIR}/modules/patch/patch.skprx
  ${CMAKE_CURRENT_BINARY_DIR}/modules/usbdevice/usbdevice.skprx
)

add_executable(VitaShell
  ${vitashell_res}
  src/main.c
  src/files/pfs.c
  src/ui/main_context.c
  src/ui/browser.c
  src/init.c
  src/system/usb.c
  src/network/qr.c
  src/network/sftp_ui.c
  src/network/server_log.c
  libsftpvita/vita_shims.c
  src/files/io_process.c
  src/files/makezip.c
  src/files/package_installer.c
  src/files/refresh.c
  src/network/network_update.c
  src/network/network_download.c
  src/ui/context_menu.c
  src/files/archive.c
  src/files/psarc.c
  src/viewers/photo.c
  src/viewers/audioplayer.c
  src/viewers/videoplayer.c
  src/files/file.c
  src/viewers/text.c
  src/viewers/hex.c
  src/viewers/sfo.c
  src/files/rif.c
  third_party/sqlite3.c
  src/system/coredump.c
  src/ui/settings.c
  src/ui/adhoc_dialog.c
  src/ui/property_dialog.c
  src/ui/uncommon_dialog.c
  src/ui/message_dialog.c
  src/ui/netcheck_dialog.c
  src/ui/ime_dialog.c
  src/config.c
  src/ui/theme.c
  src/language.c
  src/utils.c
  src/ui/buttons.c
  src/system/elf.c
  third_party/sha1.c
  third_party/minizip/zip.c
  third_party/minizip/ioapi.c
  src/files/bm.c
  third_party/strnatcmp.c
  src/audio/vita_audio.c
  src/audio/player.c
  src/audio/id3.c
  src/audio/oggplayer.c
  src/audio/mp3player.c
  src/audio/mp3xing.c
  src/audio/lrcparse.c
  third_party/libmad/bit.c
  third_party/libmad/decoder.c
  third_party/libmad/fixed.c
  third_party/libmad/frame.c
  third_party/libmad/huffman.c
  third_party/libmad/layer12.c
  third_party/libmad/layer3.c
  third_party/libmad/stream.c
  third_party/libmad/synth.c
  third_party/libmad/timer.c
)

# -iquote: only #include "..." searches these, so <...> still resolves to the SDK
foreach(dir src src/ui src/viewers src/files src/network src/system third_party)
  target_compile_options(VitaShell PRIVATE -iquote${CMAKE_SOURCE_DIR}/${dir})
endforeach()

add_dependencies(VitaShell vitashell_user_stubs)
add_dependencies(VitaShell kernel)
add_dependencies(VitaShell kernel.skprx-self)
add_dependencies(VitaShell user)
add_dependencies(VitaShell user.suprx-self)
add_dependencies(VitaShell patch)
add_dependencies(VitaShell patch.skprx-self)
add_dependencies(VitaShell usbdevice)
add_dependencies(VitaShell usbdevice.skprx-self)

target_link_libraries(VitaShell
  ${CMAKE_CURRENT_BINARY_DIR}/modules/user/libVitaShellUser_stub_weak.a
  sftpvita
  ftpvita
  vita2d
  vorbisfile
  vorbis
  ogg
  png
  jpeg
  z
  m
  c
  quirc
  onigmo
  archive
  zstd
  bz2
  lzma
  crypto
  expat
  taihen_stub
  SceAppMgr_stub
  SceAppUtil_stub
  SceAudio_stub
  SceAudiodec_stub
  SceAvPlayer_stub
  SceCamera_stub
  SceCommonDialog_stub
  SceCtrl_stub
  SceDisplay_stub
  SceFios2_stub
  SceGxm_stub
  SceIme_stub
  SceHttp_stub
  SceLibKernel_stub
  SceMtpIfDriver_stub
  SceMusicExport_stub
  SceNet_stub
  SceNetCtl_stub
  SceNpDrm_stub
  SceRegistryMgr_stub
  SceShellSvc_stub
  SceSqlite_stub
  SceSsl_stub
  SceSysmodule_stub
  ScePgf_stub
  ScePhotoExport_stub
  ScePower_stub
  ScePspnetAdhoc_stub
  ScePromoterUtil_stub
  SceTouch_stub
  SceUdcd_stub
  SceUsbstorVStorDriver_stub
  SceVideoExport_stub
  SceVshBridge_stub
)

# Create Vita artifacts
vita_create_self(eboot.bin VitaShell UNSAFE)
vita_create_vpk(FileManager.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE pkg/sce_sys/icon0.png sce_sys/icon0.png
       pkg/sce_sys/livearea/contents/bg0.png sce_sys/livearea/contents/bg0.png
       pkg/sce_sys/livearea/contents/default_gate.png sce_sys/livearea/contents/default_gate.png
       pkg/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
       l10n/bulgarian.txt l10n/bulgarian.txt
       l10n/chinese_s.txt l10n/chinese_s.txt
       l10n/chinese_t.txt l10n/chinese_t.txt
       l10n/danish.txt l10n/danish.txt
       l10n/dutch.txt l10n/dutch.txt
       l10n/french.txt l10n/french.txt
       l10n/german.txt l10n/german.txt
       l10n/greeklish.txt l10n/greeklish.txt
       l10n/hungarian.txt l10n/hungarian.txt
       l10n/italian.txt l10n/italian.txt
       l10n/japanese.txt l10n/japanese.txt
       l10n/korean.txt l10n/korean.txt
       l10n/norwegian.txt l10n/norwegian.txt
       l10n/polish.txt l10n/polish.txt
       l10n/portuguese.txt l10n/portuguese.txt
       l10n/portuguese_br.txt l10n/portuguese_br.txt
       l10n/russian.txt l10n/russian.txt
       l10n/spanish.txt l10n/spanish.txt
       l10n/swedish.txt l10n/swedish.txt
       l10n/turkish.txt l10n/turkish.txt
       Theme/GIF/theme.png Theme/GIF/theme.png
)

# for network update
add_custom_target(release
  COMMAND cp eboot.bin ../release/eboot.bin
  COMMAND cp FileManager.vpk_param.sfo ../release/param.sfo
  COMMAND cp FileManager.vpk ../release/FileManager.vpk
  COMMAND cp ../pkg/sce_sys/livearea/contents/template.xml ../release/template.xml
  DEPENDS eboot.bin
  DEPENDS FileManager.vpk
  DEPENDS FileManager.vpk_param.sfo
)

add_custom_target(send
  COMMAND curl -T eboot.bin ftp://$(PSVITAIP):1337/ux0:/app/${VITA_TITLEID}/
  DEPENDS eboot.bin
)

add_custom_target(copy
  COMMAND cp eboot.bin G:/app/${VITA_TITLEID}/eboot.bin
  DEPENDS eboot.bin
)
