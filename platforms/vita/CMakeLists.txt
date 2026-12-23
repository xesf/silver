# PlayStation Vita build, on VitaSDK's toolchain file (after ../aitd's).
#
#   make vita                     from the repository root, or
#   cmake -S platforms/vita -B build/vita && cmake --build build/vita
#
# Makes build/vita/silver.vpk. It holds no game data: the game's files
# go in ux0:data/silver (docs/platforms.md).

cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VITASDK})
        set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain")
    else()
        message(FATAL_ERROR "VITASDK is not set")
    endif()
endif()

project(silver C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
if(NOT SLV_VERSION)
    file(READ ${ROOT}/VERSION SLV_VERSION)
    string(STRIP "${SLV_VERSION}" SLV_VERSION)
endif()

# APP_VER is XX.YY: 0.MINOR.PATCH becomes MINOR.PATCH.
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" _ "${SLV_VERSION}")
if(CMAKE_MATCH_2)
    math(EXPR minor "${CMAKE_MATCH_1} * 10 + ${CMAKE_MATCH_2}")
    math(EXPR patch "${CMAKE_MATCH_3}")
    if(minor LESS 10)
        set(minor "0${minor}")
    endif()
    if(patch LESS 10)
        set(patch "0${patch}")
    endif()
    set(VITA_VERSION "${minor}.${patch}")
else()
    set(VITA_VERSION "01.00")
endif()

# The engine sources, from the list every platform shares.
file(READ ${ROOT}/sources.mk sources)
string(REGEX MATCH "ENGINE_SRC :=[^\n]*\n([^\n]+\n)+" block "${sources}")
string(REGEX MATCHALL "src/[A-Za-z0-9_/]+\\.c" files "${block}")
set(ENGINE_SRC "")
foreach(file ${files})
    list(APPEND ENGINE_SRC ${ROOT}/${file})
endforeach()

set(exe silver)
add_executable(${exe} ${ENGINE_SRC} ${ROOT}/src/platforms/vita.c ${ROOT}/src/platforms/vita_core.c
               ${ROOT}/src/platforms/scale.c ${ROOT}/src/platforms/dither.c
               ${ROOT}/src/platforms/files.c ${ROOT}/src/platforms/posix.c)
set_property(SOURCE ${ROOT}/src/main.c APPEND PROPERTY COMPILE_DEFINITIONS main=slv_main)
target_include_directories(${exe} PRIVATE ${ROOT}/src)
set_target_properties(${exe} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
# newlib shows POSIX (setenv, fseeko) to -std=c99 only when asked. gcc's
# -Wformat-truncation: see the Makefile's Linux part. An enum is one byte
# here when it fits, so a check for a negative one is always false.
target_compile_definitions(${exe} PRIVATE SLV_VERSION="${SLV_VERSION}" _POSIX_C_SOURCE=200809L)
target_compile_options(${exe} PRIVATE -pedantic -O2 -fwrapv -fsigned-char -Wall -Wextra -Wno-unused-parameter
                       -Wno-format-truncation -Wno-type-limits)
# fopen: vita.c's, with a larger buffer.
target_link_options(${exe} PRIVATE -Wl,--wrap=fopen)
target_link_libraries(${exe} SceDisplay_stub SceCtrl_stub SceTouch_stub SceAudio_stub ScePower_stub
                      SceAppUtil_stub SceSysmem_stub SceIofilemgr_stub m)
vita_create_self(${exe}.self ${exe})

# The LiveArea: our own drawing (tools/icons.py), no game art.
set(art ${CMAKE_CURRENT_SOURCE_DIR}/sce_sys)
vita_create_vpk(${exe}.vpk SLVR00001 ${exe}.self
                VERSION ${VITA_VERSION} NAME "Silver"
                FILE ${art}/icon0.png sce_sys/icon0.png
                     ${art}/bg.png sce_sys/livearea/contents/bg.png
                     ${art}/startup.png sce_sys/livearea/contents/startup.png
                     ${art}/template.xml sce_sys/livearea/contents/template.xml)
