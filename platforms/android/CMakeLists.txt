# Android native library, built per ABI by build.sh with the NDK's toolchain
# file: libsilver.so, the engine and src/platforms/android.c
# (NativeActivity, ANativeWindow, AAudio) with the NDK's
# android_native_app_glue.

cmake_minimum_required(VERSION 3.16)
project(silver_android C)

set(SLV_VERSION_NAME "0.0.0" CACHE STRING "The version, e.g. 0.1.0")

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

# The engine sources, from the list every platform shares.
file(READ ${ROOT}/sources.mk sources)
string(REGEX MATCH "ENGINE_SRC :=[^\n]*\n([^\n]+\n)+" block "${sources}")
string(REGEX MATCHALL "src/[A-Za-z0-9_/]+\\.c" files "${block}")
set(ENGINE_SRC "")
foreach(file ${files})
    list(APPEND ENGINE_SRC ${ROOT}/${file})
endforeach()

set(GLUE ${ANDROID_NDK}/sources/android/native_app_glue)
add_library(silver SHARED ${ENGINE_SRC} ${ROOT}/src/platforms/files.c ${ROOT}/src/platforms/posix.c
            ${ROOT}/src/platforms/android.c ${GLUE}/android_native_app_glue.c)
set_property(TARGET silver PROPERTY C_STANDARD 99)
target_include_directories(silver PRIVATE ${ROOT}/src ${GLUE})
target_compile_definitions(silver PRIVATE _DEFAULT_SOURCE SLV_VERSION="${SLV_VERSION_NAME}")
# android_main calls main.c's main under this name.
set_source_files_properties(${ROOT}/src/main.c PROPERTIES COMPILE_DEFINITIONS main=slv_main)

# -fsigned-char: the original was written for x86, where char is signed.
target_compile_options(silver PRIVATE -O2 -fwrapv -fsigned-char
    -Wall -Wextra -Wno-unused-parameter)

# The glue's entry point is only reached from the system, by name.
target_link_options(silver PRIVATE -u ANativeActivity_onCreate)
target_link_libraries(silver PRIVATE android aaudio log m)
