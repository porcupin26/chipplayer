cmake_minimum_required(VERSION 3.22)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0 CACHE STRING "Oldest iOS it runs on")
else()
  set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Oldest macOS it runs on")
endif()
project(ChipPlayer VERSION 0.18.0 LANGUAGES C CXX ASM)
if(MSVC)
  message(FATAL_ERROR "UADE needs GCC or Clang. On Windows build with MinGW-w64, see README.md.")
endif()

option(CHIPPLAYER_APP "Build the player itself, not only its engine and tests" ON)
option(CHIPPLAYER_LIGHT_SID "A SID that takes a third of the time and is slightly less exact" OFF)
option(CHIPPLAYER_GAMES "Play the game a tune comes from, see docs/games.md" ON)
if(EMSCRIPTEN OR IOS)                            # iOS loads no emulators from outside; not for TVs yet; a web page has its own way, packaging/web/game.js
  set(CHIPPLAYER_GAMES OFF)
endif()
option(CHIPPLAYER_TESTS "Build the test programs" ON)
option(CHIPPLAYER_BUNDLE_TUNES "Put the tunes from tunes/ into the player" ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Assertions name their source files. Those names start at the project, not at the folder it was built in.
add_compile_options(-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}/=)
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
find_package(Threads REQUIRED)
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")

# --- libresidfp: the SID chip -------------------------------------------------
set(RESIDFP_BRANCH_HINTS 1)
set(RESIDFP_INLINING 1)
set(RESIDFP_INLINE inline)
set(HAVE_BUILTIN_EXPECT 1)
set(PACKAGE_VERSION 1.3.1)
set(LIB_MAJOR 1)
set(LIB_MINOR 3)
set(LIB_LEVEL 1)
set(residfp third_party/libresidfp/src)
configure_file(${residfp}/siddefs-fp.h.in "${generated}/residfp/siddefs-fp.h" @ONLY)
configure_file(${residfp}/residfp/sidversion.h.in "${generated}/residfp/residfp/sidversion.h" @ONLY)
file(GLOB residfp_sources CONFIGURE_DEPENDS ${residfp}/*.cpp ${residfp}/resample/*.cpp)
add_library(residfp STATIC ${residfp_sources} ${residfp}/residfp/residfp.cpp ${residfp}/version.cc)
target_include_directories(residfp PUBLIC ${residfp} "${generated}/residfp")
target_compile_definitions(residfp PUBLIC RESIDFP_EXTERN= $<$<BOOL:${CHIPPLAYER_LIGHT_SID}>:RESIDFP_LIGHT>)
target_link_libraries(residfp PUBLIC Threads::Threads)
target_compile_options(residfp PRIVATE -w -ffast-math -fno-unsafe-math-optimizations)

# --- libsidplayfp: the C64 that runs SID tunes ----------------------------------
set(LIB_MAJOR 3)
set(LIB_MINOR 3)
set(LIB_LEVEL 0)
set(sidplay third_party/libsidplayfp/src)
configure_file(${sidplay}/sidplayfp/sidversion.h.in "${generated}/sidplayfp/sidplayfp/sidversion.h" @ONLY)
file(GLOB_RECURSE sidplay_sources CONFIGURE_DEPENDS ${sidplay}/*.cpp)
add_library(sidplayfp STATIC ${sidplay_sources} ${sidplay}/libs/emu8950/emu8950.c ${sidplay}/libs/emu8950/emuadpcm.c)
target_include_directories(sidplayfp PUBLIC ${sidplay} "${generated}/sidplayfp" PRIVATE ${sidplay}/sidtune)
target_compile_definitions(sidplayfp
  PUBLIC HAVE_CXX17 SID_EXTERN=
  PRIVATE PACKAGE_NAME="libsidplayfp" PACKAGE_VERSION="3.3.0" PACKAGE_URL="https://github.com/libsidplayfp/libsidplayfp"
          HAVE_STRCASECMP HAVE_STRNCASECMP)
target_compile_options(sidplayfp PRIVATE -w)

# --- UADE: the Amiga that runs the original replayers ---------------------------------
set(uade third_party/uade)
set(uade_sources ${uade}/embed/embed.c ${uade}/src/frontends/common/amifilemagic.c ${uade}/generated/cpudefs.c ${uade}/generated/cpustbl.c)
foreach(name audio cia custom fpp md-support memory missing newcpu readcpu sd-sound-generic sinctable uade uademain)
  list(APPEND uade_sources ${uade}/src/${name}.c)
endforeach()
set(cpu_parts "")
foreach(part RANGE 1 8) # the CPU's instructions, compiled in eight pieces
  add_library(uade-cpu${part} OBJECT ${uade}/generated/cpuemu.c)
  target_compile_definitions(uade-cpu${part} PRIVATE PART_${part})
  list(APPEND cpu_parts uade-cpu${part})
endforeach()
add_library(uade STATIC ${uade_sources})
foreach(target uade ${cpu_parts})
  target_include_directories(${target} PRIVATE ${uade}/embed ${uade}/src ${uade}/src/include ${uade}/src/frontends/include ${uade}/generated)
  target_compile_options(${target} PRIVATE -w -std=gnu11 -fno-strict-aliasing -include "${CMAKE_CURRENT_SOURCE_DIR}/${uade}/embed/prefix.h")
  if(NOT "${target}" STREQUAL "uade")
    target_sources(uade PRIVATE $<TARGET_OBJECTS:${target}>)
  endif()
endforeach()
target_include_directories(uade INTERFACE third_party) # not embed/ itself: its assert.h is for the core alone

set(players "${generated}/players.S")
file(GLOB_RECURSE player_files CONFIGURE_DEPENDS ${uade}/players/*)
add_custom_command(OUTPUT "${players}"
  COMMAND ${CMAKE_COMMAND} "-DOUT=${players}" "-DDIR=${CMAKE_CURRENT_SOURCE_DIR}/${uade}" -DTABLE=paulaFiles -DWASM=${EMSCRIPTEN} "-DFILES=eagleplayer.conf score" -DFOLDERS=players
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-files.cmake"
  DEPENDS cmake/embed-files.cmake ${uade}/score ${uade}/eagleplayer.conf ${player_files}
  VERBATIM)

# --- libxmp: tracker modules ----------------------------------------------------------------
include(third_party/libxmp/sources.cmake)
set(xmp_sources third_party/libxmp/tap.c)
foreach(name ${LIBXMP_SRC_LIST} ${LIBXMP_SRC_LIST_DEPACKERS} ${LIBXMP_SRC_LIST_PROWIZARD})
  list(APPEND xmp_sources third_party/libxmp/${name})
endforeach()
add_library(xmp STATIC ${xmp_sources})
target_include_directories(xmp PUBLIC third_party PRIVATE third_party/libxmp third_party/libxmp/include third_party/libxmp/src)
target_compile_definitions(xmp PUBLIC LIBXMP_STATIC PRIVATE _REENTRANT HAVE_POWF=1 $<$<NOT:$<BOOL:${WIN32}>>:HAVE_DIRENT=1 HAVE_FNMATCH=1 HAVE_MKSTEMP=1 HAVE_UMASK=1>)
target_compile_options(xmp PRIVATE -w)
if(NOT WIN32)
  target_link_libraries(xmp PUBLIC m)
endif()

# --- OpenMPT: the same, for the formats of the PC above all ------------------------------------
set(mpt third_party/openmpt)
file(GLOB mpt_sources CONFIGURE_DEPENDS ${mpt}/src/openmpt/all/*.cpp ${mpt}/src/openmpt/base/*.cpp ${mpt}/src/openmpt/logging/*.cpp ${mpt}/src/openmpt/random/*.cpp
     ${mpt}/common/*.cpp ${mpt}/src/openmpt/fileformat_base/*.cpp ${mpt}/src/openmpt/soundbase/*.cpp ${mpt}/src/openmpt/soundfile_data/*.cpp
     ${mpt}/soundlib/*.cpp ${mpt}/soundlib/plugins/*.cpp ${mpt}/soundlib/plugins/dmo/*.cpp ${mpt}/sounddsp/*.cpp)
add_library(mpt STATIC ${mpt_sources} ${mpt}/tap.cpp ${mpt}/include/miniz/miniz.c ${mpt}/include/minimp3/minimp3.c ${mpt}/include/stb_vorbis/stb_vorbis.c)
target_include_directories(mpt PUBLIC third_party PRIVATE ${mpt} ${mpt}/src ${mpt}/common ${mpt}/include)
target_compile_definitions(mpt PRIVATE LIBOPENMPT_BUILD MPT_WITH_MINIZ MPT_WITH_MINIMP3 MPT_WITH_STBVORBIS STB_VORBIS_NO_PULLDATA_API STB_VORBIS_NO_STDIO)
target_compile_options(mpt PRIVATE -w)
set_target_properties(mpt PROPERTIES CXX_STANDARD 20)

# --- Hively: AHX and HivelyTracker ---------------------------------------------------------------
add_library(hively STATIC third_party/hively/tap.c)
target_include_directories(hively PUBLIC third_party)
target_compile_options(hively PRIVATE -w -fno-strict-aliasing)

# --- ymfm: Yamaha's FM chips ------------------------------------------------------------------------
file(GLOB ymfm_sources CONFIGURE_DEPENDS third_party/ymfm/*.cpp)
add_library(ymfm STATIC ${ymfm_sources})
target_include_directories(ymfm SYSTEM PUBLIC third_party)
target_compile_options(ymfm PRIVATE -w)

# --- MAME: chips that play samples ----------------------------------------------------------------------
file(GLOB mame_sources CONFIGURE_DEPENDS third_party/mame-chips/emu/cores/*.c)
add_library(mame STATIC ${mame_sources} third_party/mame-chips/qsound.cpp)
target_compile_options(mame PRIVATE -w)
if(NOT WIN32)
  target_link_libraries(mame PUBLIC m)
endif()

# --- The Atari ST, the Atari 8-bit computers and the ZX Spectrum --------------------------------------------------------------------------------------
file(GLOB atari_sources CONFIGURE_DEPENDS third_party/atariaudio/*.cpp third_party/atariaudio/external/Musashi/*.cpp)
add_library(atari STATIC ${atari_sources})
target_include_directories(atari SYSTEM PUBLIC third_party)
target_compile_definitions(atari PRIVATE NDEBUG) # it takes anything that a file does for granted otherwise
target_compile_options(atari PRIVATE -w)
add_library(ayfly STATIC third_party/ayfly/players.cpp)
target_include_directories(ayfly SYSTEM PUBLIC third_party)
target_compile_options(ayfly PRIVATE -w)
add_library(asap STATIC third_party/asap/asap.c)
target_include_directories(asap SYSTEM PUBLIC third_party)
target_compile_options(asap PRIVATE -w)
if(NOT WIN32)
  target_link_libraries(asap PUBLIC m)
endif()

# The way to all of these. It asks each chip what it can do, which needs C++20.
file(GLOB snes_sources CONFIGURE_DEPENDS third_party/snes-spc/*.cpp)
add_library(snes STATIC ${snes_sources})
target_include_directories(snes SYSTEM PUBLIC third_party)
target_compile_definitions(snes PUBLIC BLARGG_LITTLE_ENDIAN=1 PRIVATE NDEBUG) # like every machine that this runs on
target_compile_options(snes PRIVATE -w)
add_library(chips STATIC src/arcade/chips.cpp src/arcade/snes.cpp src/arcade/handmade.cpp)
target_include_directories(chips PUBLIC src)
target_link_libraries(chips PUBLIC ymfm mame snes asap)
target_compile_options(chips PRIVATE -Wall -Wextra)
set_target_properties(chips PROPERTIES CXX_STANDARD 20)

# --- The bundled tunes: see tunes/README.md ----------------------------------------------------------
if(CHIPPLAYER_BUNDLE_TUNES)
  set(bundle_what "-DFILES=index.tsv" "-DFOLDERS=c64 amiga")
  file(GLOB tune_files CONFIGURE_DEPENDS tunes/index.tsv tunes/c64/* tunes/amiga/*)
endif()
set(bundle "${generated}/bundle.S")
add_custom_command(OUTPUT "${bundle}"
  COMMAND ${CMAKE_COMMAND} "-DOUT=${bundle}" "-DDIR=${CMAKE_CURRENT_SOURCE_DIR}/tunes" -DTABLE=bundledFiles -DWASM=${EMSCRIPTEN} ${bundle_what}
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-files.cmake"
  DEPENDS cmake/embed-files.cmake ${tune_files}
  VERBATIM)

# --- ChipPlayer's own code, free of any window system ------------------------------------------------
set(font_data "${generated}/fonts.cpp")
add_custom_command(OUTPUT "${font_data}"
  COMMAND ${CMAKE_COMMAND} "-DOUT=${font_data}" "-DDIR=${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-fonts.cmake"
  DEPENDS cmake/embed-fonts.cmake third_party/fonts/DejaVuSansCondensed-subset.ttf
          third_party/fonts/DejaVuSansCondensed-Bold-subset.ttf third_party/fonts/DejaVuSansMono-Bold-subset.ttf
  VERBATIM)
add_library(core STATIC
  src/core/files.cpp src/core/json.cpp
  src/sid/chip.cpp src/sid/tune.cpp src/arcade/vgm.cpp src/arcade/board.cpp src/arcade/voices.cpp src/arcade/hits.cpp
  src/arcade/atari.cpp src/arcade/sap.cpp src/arcade/spectrum.cpp src/arcade/mdx.cpp src/arcade/s98.cpp src/arcade/western.cpp src/arcade/z80.cpp src/arcade/consoles.cpp src/arcade/cpu6502.cpp src/arcade/cpugb.cpp
  src/amiga/chip.cpp src/amiga/modulefile.cpp src/amiga/amiga.cpp src/amiga/tracker.cpp src/amiga/hively.cpp src/amiga/slots.cpp
  src/amiga/samplefile.cpp src/amiga/module.cpp "${players}"
  src/player/song.cpp src/player/player.cpp src/player/bundle.cpp "${bundle}"
  src/net/server.cpp
  src/ui/canvas.cpp src/ui/app.cpp src/ui/panels.cpp src/ui/arcade.cpp src/ui/browser.cpp src/ui/stats.cpp src/ui/remote.cpp "${font_data}")
target_include_directories(core PUBLIC src)
target_include_directories(core SYSTEM PRIVATE third_party/stb)
target_compile_definitions(core PUBLIC CHIPPLAYER_VERSION="${PROJECT_VERSION}")
target_compile_options(core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
target_link_libraries(core PUBLIC chips atari asap ayfly residfp sidplayfp uade xmp mpt hively Threads::Threads)
if(CHIPPLAYER_GAMES)
  target_sources(core PRIVATE src/game/machine.cpp src/game/controls.cpp src/game/shelf.cpp src/ui/games.cpp)
  target_compile_definitions(core PUBLIC CHIPPLAYER_GAMES)
endif()
if(WIN32)
  target_sources(core PRIVATE src/net/http_windows.cpp)
  target_compile_definitions(core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(core PUBLIC winhttp shell32 ole32 uuid)
elseif(APPLE)
  enable_language(OBJCXX)
  target_sources(core PRIVATE src/net/http_apple.mm)
  set_source_files_properties(src/net/http_apple.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_link_libraries(core PUBLIC "-framework Foundation")
elseif(ANDROID)
  target_sources(core PRIVATE src/net/http_android.cpp)
elseif(EMSCRIPTEN)
  target_sources(core PRIVATE src/net/http_web.cpp)
else()
  target_sources(core PRIVATE src/net/http_linux.cpp)
  target_link_libraries(core PUBLIC ${CMAKE_DL_LIBS})
endif()

if(IOS AND NOT CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
  set(CHIPPLAYER_TESTS OFF)                      # only a simulated phone runs programs that are no apps
endif()
if(CHIPPLAYER_TESTS AND NOT ANDROID)
  enable_testing()
  if(IOS)
    set(CMAKE_CROSSCOMPILING_EMULATOR xcrun simctl spawn booted)
    set(CMAKE_MACOSX_BUNDLE OFF)
  endif()
  foreach(name engine server ui bundle remote)
    add_executable(test-${name} tests/${name}.cpp)
    target_link_libraries(test-${name} PRIVATE core)
    if(MINGW)
      target_link_options(test-${name} PRIVATE -static)
    endif()
    add_test(NAME ${name} COMMAND test-${name})
  endforeach()
  if(CHIPPLAYER_GAMES)
    foreach(name try-game try-overlay)
      add_executable(${name} tools/${name}.cpp)
      target_link_libraries(${name} PRIVATE core)
      target_include_directories(${name} PRIVATE tests)
    endforeach()
  endif()
  # Plays any files you give it, and says how that went.
  add_executable(tune-info tests/tune-info.cpp)
  target_link_libraries(tune-info PRIVATE core)
  if(MINGW)
    target_link_options(tune-info PRIVATE -static)
  endif()
endif()

if(EMSCRIPTEN) # the app for Samsung TVs, see packaging/tizen
  add_executable(chipplayer src/main_web.cpp)
  target_link_libraries(chipplayer PRIVATE core)
  target_link_options(chipplayer PRIVATE -sMODULARIZE -sEXPORT_NAME=ChipPlayer -sINITIAL_MEMORY=256MB -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=2MB
    -sPTHREAD_POOL_SIZE=6 -sMIN_CHROME_VERSION=69 -sENVIRONMENT=web,worker -sEXPORTED_FUNCTIONS=_main,_malloc,_free -sEXPORTED_RUNTIME_METHODS=ccall -Wno-compatibility)
  return()
endif()
if(NOT CHIPPLAYER_APP)
  return()
endif()

# --- The app -----------------------------------------------------------------------------------------
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
if(ANDROID) # its Java half loads it as a library of its own
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(third_party/SDL EXCLUDE_FROM_ALL)

if(ANDROID)
  add_library(main SHARED src/main.cpp src/engine_android.cpp src/screen_android.cpp)
  set(app main)
  target_link_libraries(main PRIVATE core SDL3::SDL3 log android)
else()
  add_executable(chipplayer src/main.cpp)
  set(app chipplayer)
  target_link_libraries(chipplayer PRIVATE core SDL3::SDL3)
endif()
target_compile_options(${app} PRIVATE -Wall -Wextra)
if(WIN32)
  enable_language(RC)
  target_sources(chipplayer PRIVATE packaging/windows/chipplayer.rc)
  set_target_properties(chipplayer PROPERTIES WIN32_EXECUTABLE ON OUTPUT_NAME ChipPlayer)
  target_link_options(chipplayer PRIVATE -municode -static $<$<CONFIG:Release>:-s>) # SDL's entry point is wWinMain
elseif(IOS)
  target_sources(chipplayer PRIVATE src/ios.mm)
  set_source_files_properties(src/ios.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_link_libraries(chipplayer PRIVATE "-framework UIKit" "-framework AVFoundation" "-framework MediaPlayer" "-framework UniformTypeIdentifiers")
  set_target_properties(chipplayer PROPERTIES MACOSX_BUNDLE ON OUTPUT_NAME ChipPlayer
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Info.plist.in")
elseif(APPLE)
  set(icon "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/ChipPlayer.icns")
  target_sources(chipplayer PRIVATE "${icon}")
  set_source_files_properties("${icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(chipplayer PROPERTIES MACOSX_BUNDLE ON OUTPUT_NAME ChipPlayer
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in")
elseif(NOT ANDROID)
  target_link_options(chipplayer PRIVATE $<$<CONFIG:Release>:-s>)
  include(GNUInstallDirs)
  install(TARGETS chipplayer DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES packaging/linux/chipplayer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES packaging/icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps RENAME chipplayer.png)
  install(FILES README.md LICENSE THIRD-PARTY.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
  set(CPACK_PACKAGE_NAME chipplayer)
  set(CPACK_PACKAGE_FILE_NAME "ChipPlayer-${PROJECT_VERSION}-linux-${CMAKE_SYSTEM_PROCESSOR}")
  set(CPACK_PACKAGE_CONTACT "porcupin26 <https://github.com/porcupin26/chipplayer>")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Player for Commodore 64 SID tunes and Amiga and PC modules")
  set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
  set(CPACK_DEBIAN_PACKAGE_SECTION sound)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= 2.35)")
  set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libcurl4 | libcurl4t64 | libcurl3-gnutls | libcurl3t64-gnutls")
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
  set(CPACK_RPM_PACKAGE_LICENSE "GPL-2.0-or-later")
  set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
  set(CPACK_RPM_PACKAGE_URL "https://github.com/porcupin26/chipplayer")
  set(CPACK_RPM_PACKAGE_AUTOREQ ON)
  set(CPACK_RPM_PACKAGE_REQUIRES "libcurl")
  set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/share/applications /usr/share/icons /usr/share/icons/hicolor
      /usr/share/icons/hicolor/512x512 /usr/share/icons/hicolor/512x512/apps /usr/share/doc)
  include(CPack)
endif()
