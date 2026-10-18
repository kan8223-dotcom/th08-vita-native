cmake_minimum_required(VERSION 3.20)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "Vita toolchain")
  else()
    message(FATAL_ERROR "Set VITASDK to the VitaSDK directory")
  endif()
endif()
# Release build type: the measured build used -O3 -DNDEBUG from it, then the
# -O2 below (the last -O wins).
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
project(th08_vita_native LANGUAGES C CXX)
include("${VITASDK}/share/vita.cmake" REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(TH08_VITA_TITLEID "TH08UP000" CACHE STRING "Vita title ID")
set(TH08_VITA_VERSION "1.0.0")
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
set(TDLS "${ROOT}/third_party/touhou_dls_common")
set(GEN "${CMAKE_BINARY_DIR}/generated")
# Keep build-machine paths out of the executable (__FILE__ in asserts).
add_compile_options("-ffile-prefix-map=${ROOT}=." "-ffile-prefix-map=${CMAKE_BINARY_DIR}=build")

# ---- generated headers: UI strings (Shift-JIS) and the embedded GXM programs
set(GXP_DIR "${ROOT}/src/modern/vita/shaders")
set(GXP_FILES "${GXP_DIR}/draw_v.gxp" "${GXP_DIR}/proven_tint_f.gxp" "${GXP_DIR}/th08_diffuse_a4_f.gxp"
    "${GXP_DIR}/th08_texture_a4_f.gxp" "${GXP_DIR}/th08_fog_a4_f.gxp")
add_custom_command(
    OUTPUT "${GEN}/i18n.hpp"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${GEN}"
    COMMAND "${Python3_EXECUTABLE}" "${ROOT}/scripts/generate_i18n.py" -o "${GEN}/i18n.hpp" --shift-jis "${ROOT}/config/i18n.csv"
    DEPENDS "${ROOT}/config/i18n.csv" "${ROOT}/scripts/generate_i18n.py"
    VERBATIM)
add_custom_command(
    OUTPUT "${GEN}/modern/vita/gxm_programs.h"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${GEN}/modern/vita"
    COMMAND "${Python3_EXECUTABLE}" "${ROOT}/tools/embed_gxp.py" "${GEN}/modern/vita/gxm_programs.h" ${GXP_FILES}
    DEPENDS ${GXP_FILES} "${ROOT}/tools/embed_gxp.py" VERBATIM)
add_custom_target(th08_generated DEPENDS "${GEN}/i18n.hpp" "${GEN}/modern/vita/gxm_programs.h")

# ---- game: the r270 sources (GensokyoClub/th08 -> N0zoM1z0/th08 -> th08-psp-native),
# the Win32/D3D8 compatibility layer and the GXM device (src/modern/vita)
set(GAME_SOURCES
    AnmManager.cpp AsciiManager.cpp AsciiManagerBossMarker.cpp AsciiManagerGauge.cpp AsciiManagerGuiMode.cpp
    AsciiManagerScale.cpp Background.cpp BulletManager.cpp EclDependencies.cpp EclExIns.cpp EclGlobals.cpp
    EclHelpers.cpp EclManager.cpp EclOperandsFloat.cpp EclOperandsInt.cpp EclRun.cpp EffectManager.cpp Ending.cpp
    EnemyManager.cpp EnemyManagerUpdate.cpp EnemyTimeline.cpp GameManager.cpp Global.cpp Gui.cpp ItemManager.cpp
    Midi.cpp MusicRoom.cpp Player.cpp PlayerBomb.cpp ReplaySyncAudit.cpp ReplayManager.cpp ResultScreen.cpp
    ScoreDat.cpp ScreenEffect.cpp SoundPlayer.cpp Spellcard.cpp Supervisor.cpp TextHelper.cpp TitleScreen.cpp
    main.cpp utils.cpp zwave.cpp pbg/Lzss.cpp pbg/PbgArchive.cpp pbg/PbgFile.cpp)
list(TRANSFORM GAME_SOURCES PREPEND "${ROOT}/src/")
add_executable(th08 ${GAME_SOURCES}
    ${ROOT}/src/modern/linux/d3dx8_compat.cpp
    ${ROOT}/src/modern/linux/linux_compat.cpp
    ${ROOT}/src/modern/linux/linux_runtime.cpp
    ${ROOT}/src/modern/vita/d3d8_gxm.cpp
    ${ROOT}/src/modern/vita/GxmRenderer.cpp
    ${ROOT}/src/modern/headless/headless.cpp
    ${ROOT}/vita/PosixShims.cpp
    "${GEN}/modern/vita/gxm_programs.h")
add_dependencies(th08 th08_generated)
# linux_runtime.cpp keeps its host main(); vita/main.cpp calls it by this name.
set_source_files_properties(${ROOT}/src/modern/linux/linux_runtime.cpp PROPERTIES COMPILE_DEFINITIONS "main=th08_headless_runtime_main")
target_compile_features(th08 PRIVATE cxx_std_17)
target_include_directories(th08 BEFORE PRIVATE
    ${ROOT}/vita/include ${ROOT}/vita/include-sys
    "${ROOT}/src" "${GEN}" "${ROOT}/src/modern/linux/include" "${ROOT}" "${ROOT}/psp")
target_include_directories(th08 PRIVATE "${VITASDK}/arm-vita-eabi/include/SDL2")
target_compile_definitions(th08 PRIVATE
    TH08_MODERN_PORT TH08_MODERN_LINUX WIN32_LEAN_AND_MEAN SDL_MAIN_HANDLED TH08_HEADLESS=1
    TH08_VITA_HEADLESS=1 TH08_VITA_NATIVE=1
    # The PSP r270 product's player scan sidecar: bitsets of the active shots /
    # damage / cancel regions, walked in the same index order (same results).
    TH08_PSP_PLAYER_SCAN_SIDECAR=1)
# -O2, no contraction, no exceptions/RTTI (as the PSP build).  AAPCS short enums
# would change the reconstructed VC7 struct layouts (C_ASSERT); AAPCS `char` is
# unsigned, but the decompile relies on signed char (src/inttypes.hpp).
target_compile_options(th08 PRIVATE
    -O2 -fpermissive -fno-exceptions -fno-rtti -fno-strict-aliasing -ffp-contract=off -Wno-write-strings
    "-include${ROOT}/vita/include/headless_fallbacks.hpp"
    "-include${ROOT}/src/modern/linux/linux_compat.hpp"
    -fno-short-enums -fsigned-char "-include${ROOT}/vita/include-sys/vita_compat_pre.h")

# ---- MIDI: gm.dls synthesizer (touhou_dls_common) and its glue, without the game's flags
add_library(th08_vita_midi STATIC ${ROOT}/src/modern/vita/VitaMidi.cpp
    ${TDLS}/src/blob.cpp ${TDLS}/src/synth_tables.cpp ${TDLS}/src/msgs_control.cpp ${TDLS}/src/synth.cpp
    ${TDLS}/src/zun_seq.cpp ${TDLS}/src/smf_scan.cpp ${TDLS}/src/subset.cpp ${TDLS}/src/dls.cpp
    ${TDLS}/src/manifest.cpp ${TDLS}/src/sha256.cpp)
target_include_directories(th08_vita_midi PRIVATE ${TDLS}/include)
target_compile_options(th08_vita_midi PRIVATE -O2 -fno-exceptions -fno-rtti -ffp-contract=off)

# ---- start-up: data check, icon from the user's exe, gm.dls -> midi-th08.tdsb, font
add_library(th08_vita_boot STATIC ${ROOT}/vita/main.cpp ${ROOT}/vita/Platform.cpp ${ROOT}/vita/Startup.cpp
    ${ROOT}/vita/BootScreen.cpp ${ROOT}/vita/ExeIcon.cpp ${ROOT}/vita/MidiBuild.cpp ${ROOT}/vita/MidiBuildGame.cpp)
target_include_directories(th08_vita_boot PRIVATE ${ROOT}/vita ${TDLS}/include)
target_compile_features(th08_vita_boot PRIVATE cxx_std_17)
target_compile_options(th08_vita_boot PRIVATE -O2 -fno-exceptions -fno-rtti -ffp-contract=off -Wformat)
set_source_files_properties(${ROOT}/vita/Startup.cpp PROPERTIES COMPILE_DEFINITIONS
  "TH08_VITA_TITLEID=\"${TH08_VITA_TITLEID}\"")

target_link_libraries(th08 PRIVATE th08_vita_boot th08_vita_midi -Wl,--start-group
    SDL2_ttf freetype bz2 png z vita2d SDL2
    SceGxm_stub SceDisplay_stub SceCtrl_stub SceAppMgr_stub SceAppUtil_stub SceAudio_stub SceAudioIn_stub
    SceSysmodule_stub SceIofilemgr_stub SceCommonDialog_stub SceTouch_stub SceHid_stub SceMotion_stub ScePower_stub
    SceProcessmgr_stub SceKernelThreadMgr_stub SceSysmem_stub pthread m -Wl,--end-group)
target_link_options(th08 PRIVATE -Wl,-Map=th08.map)
vita_create_self(eboot.bin th08 UNSAFE)

file(GLOB_RECURSE TH08_LICENSE_FILES RELATIVE ${ROOT} CONFIGURE_DEPENDS licenses/*)
set(TH08_LICENSE_ARGS)
foreach(f ${TH08_LICENSE_FILES})
  list(APPEND TH08_LICENSE_ARGS ${f} ${f})
endforeach()
vita_create_vpk(th08-vita-native.vpk ${TH08_VITA_TITLEID} eboot.bin
  VERSION "01.00" NAME "Touhou 8 Native Vita"
  FILE assets/icon0.png sce_sys/icon0.png
  assets/NotoSansJP-Regular.ttf NotoSansJP-Regular.ttf
  README.md README.md README_EN.md README_EN.md LICENSE LICENSE CREDITS.md CREDITS.md THIRD_PARTY.md THIRD_PARTY.md
  ${TH08_LICENSE_ARGS})
