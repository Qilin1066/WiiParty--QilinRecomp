cmake_minimum_required(VERSION 3.25)
# macOS: what players run (the runtime) is built for macOS 10.15, the oldest
# macOS a Vulkan 1.3 MoltenVK runs on; so runtime code avoids std::format,
# which Apple's libc++ only has from 13.3. The developer tools (qilin, the
# tests) need 13.3 and are built for it.
# iPadOS and iOS (-DCMAKE_SYSTEM_NAME=iOS, tools/player-kit/ios.cmake): iOS
# 16, the oldest the iOS kit is built for (docs/platforms.md, the iPad).
if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 16.0 CACHE STRING "oldest iOS the runtime runs on")
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 10.15 CACHE STRING "oldest macOS the runtime runs on")
endif()
# The single source of the version number (see CHANGELOG.md for the scheme).
project(WiiPartyQilinRecomp VERSION 0.4.0 LANGUAGES C CXX)

# ---- Language: C++23 everywhere (recompiler, runtime, generated code) ----
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No C++ modules anywhere: without this, Ninja builds scan every C++ source
# for them with clang-scan-deps, which zig's Clang (the Linux download's
# compiler, and a Windows PC's without LLVM) doesn't have.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Minimum compilers for the C++23 language and library features we use:
# GCC 14, Clang 19, Xcode 16 (AppleClang 16), Visual Studio 2022 17.10
# (std::expected, std::print, std::ranges, std::string::contains).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
    message(FATAL_ERROR "GCC ${CMAKE_CXX_COMPILER_VERSION} is too old: C++23 <print> needs GCC 14 or newer")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
    # Clang 18 lacks the C++20 concepts level libstdc++ requires for std::expected.
    message(FATAL_ERROR "Clang ${CMAKE_CXX_COMPILER_VERSION} is too old: needs Clang 19 or newer")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16)
    message(FATAL_ERROR "AppleClang ${CMAKE_CXX_COMPILER_VERSION} is too old: needs Xcode 16 or newer")
elseif(MSVC AND MSVC_VERSION LESS 1940)
    message(FATAL_ERROR "MSVC ${MSVC_VERSION} is too old: needs Visual Studio 2022 17.10 or newer")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "64-bit hosts only (see docs/roadmap-and-design-targets.md)")
endif()

option(QILIN_WERROR "Treat warnings in our own code as errors" OFF)
# Symbols for PARTY_PROFILE's report on Windows (tools/analysis/profile_report.py): with MSVC,
# everything is compiled with /Zi and linked with /DEBUG, beside the executable's PDB. /OPT:REF
# and /OPT:ICF, which /DEBUG would turn off, are kept, so the code is the release build's. Off:
# the builds that are shipped have none.
option(QILIN_PROFILE_SYMBOLS "MSVC: a PDB for the profiler's report (/Zi, /DEBUG; the same code)" OFF)
if(MSVC AND QILIN_PROFILE_SYMBOLS)
    add_compile_options(/Zi)
    add_link_options(/DEBUG /OPT:REF /OPT:ICF)
endif()
# iPadOS and iOS: the game's runtime only (the iOS kit), for a device or the
# Simulator, as Toy Commander's. QILIN_IOS is defined for every compile: the
# host layer's iOS side (host/src/ios.cpp), the game's data from the app's
# Documents (party/src/main.cpp).
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(QILIN_IOS ON)
    add_compile_definitions(QILIN_IOS=1)
else()
    set(QILIN_IOS OFF)
endif()
# Android (the NDK's toolchain file, arm64-v8a; tools/player-kit/android.cmake):
# the game's runtime only (the Android kit), as Mario Kart: Double Dash!!'s.
# QILIN_ANDROID is defined for every compile: the host layer's Android side
# (the app's files, the background), SDL_main and the touch controls (party/src).
if(ANDROID)
    # x86_64 only for CI's self-test APK (android-apk.yml), which the emulator runs natively
    if(NOT CMAKE_ANDROID_ARCH_ABI MATCHES "^(arm64-v8a|x86_64)$")
        message(FATAL_ERROR "the experimental Android kit supports arm64-v8a (and x86_64, for CI's self-test) only")
    endif()
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    add_compile_definitions(QILIN_ANDROID=1)
endif()

# Floating point is bit-exact with the guest: the host compiler must not fuse
# a multiply and an add on its own (Broadway's fmadd family is fused, and is
# written as std::fma; nothing else is).
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

# Sanitizers (GCC and Clang): -DQILIN_SANITIZE=address,undefined builds everything with them,
# and the first report stops the program. The code lifted from the game is left out unless
# QILIN_SANITIZE_LIFTED is on (32 large files: several times the build time); the lifter's output
# is covered either way by the differential test, whose lifted code always gets them.
set(QILIN_SANITIZE "" CACHE STRING "Sanitizers to build with, e.g. address,undefined (GCC, Clang)")
option(QILIN_SANITIZE_LIFTED "With QILIN_SANITIZE: the game's lifted code too" OFF)
if(QILIN_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "QILIN_SANITIZE is for GCC and Clang")
    endif()
    add_compile_options(-fsanitize=${QILIN_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${QILIN_SANITIZE})
endif()

# For this machine's own CPU (a build that runs only here, as
# tools/build-party.sh makes): the Raspberry Pi 4's Cortex-A72, say,
# instead of the baseline ARMv8.0 or x86-64. Off by default (CI, downloads).
option(QILIN_NATIVE "Optimise for the CPU of the machine building (not portable)" OFF)
if(QILIN_NATIVE AND NOT MSVC)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        add_compile_options(-mcpu=native)
    else()
        add_compile_options(-march=native)
    endif()
elseif(QILIN_NATIVE AND MSVC)
    # MSVC has no "native": /arch:AVX2 (with FMA, for the Wii's fused
    # multiply-adds) when this machine runs it.
    try_run(qilin_avx2_runs qilin_avx2_compiles ${CMAKE_BINARY_DIR}/cpu_avx2 ${CMAKE_SOURCE_DIR}/cmake/cpu_avx2.cpp)
    if(qilin_avx2_compiles AND qilin_avx2_runs EQUAL 0)
        add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/arch:AVX2>)
        message(STATUS "QILIN_NATIVE: /arch:AVX2")
    else()
        message(STATUS "QILIN_NATIVE: this CPU has no AVX2 and FMA; the baseline instructions")
    endif()
endif()

# ---- Warnings for our own targets ----
add_library(qilin_warnings INTERFACE)
if(MSVC)
    target_compile_options(qilin_warnings INTERFACE "$<$<COMPILE_LANGUAGE:C,CXX>:/W4;/permissive-;/utf-8;/Zc:__cplusplus;/Zc:preprocessor>")
    # fopen/strerror etc. are standard C++; MSVC's "use the _s variants" advice is not.
    target_compile_definitions(qilin_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
    if(QILIN_WERROR)
        target_compile_options(qilin_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(qilin_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
    if(QILIN_WERROR)
        target_compile_options(qilin_warnings INTERFACE -Werror)
    endif()
endif()

# Developer tools on macOS: macOS 13.3 or later (std::format).
function(qilin_tool target)
    if(APPLE)
        target_compile_options(${target} PRIVATE -mmacosx-version-min=13.3)
        target_link_options(${target} PRIVATE -mmacosx-version-min=13.3)
    endif()
endfunction()

# ---- UTF-8 paths and command lines (runtime/include/qilin/path.hpp, command_line.hpp) ----
add_library(qilin_paths INTERFACE)
target_include_directories(qilin_paths INTERFACE runtime/include)
if(WIN32)
    target_link_libraries(qilin_paths INTERFACE shell32)  # CommandLineToArgvW: the UTF-16 command line
endif()

# ---- The DOL loader: runtime code too (no std::format) ----
add_library(qilin_dol STATIC recomp/src/dol.cpp recomp/src/sha256.cpp recomp/src/rel.cpp)
target_include_directories(qilin_dol PUBLIC recomp/src)
target_link_libraries(qilin_dol PUBLIC qilin_paths PRIVATE qilin_warnings)

# ---- Compressed disc images (compressed_disc.hpp): GCZ, WIA and RVZ, read in place ----
# The decompressors come from libchdr (BSD-3-Clause) v0.3.0, fetched and
# pinned as in Toy Commander, of which only the libraries it bundles are built:
# the LZMA SDK's decoder (public domain; LZMA, and LZMA2's chunks on top of
# it), miniz (Unlicense; zlib, for GCZ) and zstd's decompressor (taken under
# its BSD licence; RVZ). Its own CMake project is added by hand (SOURCE_SUBDIR
# points nowhere) so its test programs stay out of the build; its CHD library
# is never built (nothing links it). Runtime code: no std::format.
include(FetchContent)
include(cmake/fetch_file.cmake)
# (Downloaded by qilin_fetch_file, not by FetchContent, whose own tries stop at the first refusal by the server.)
if(NOT FETCHCONTENT_SOURCE_DIR_LIBCHDR)
    qilin_fetch_file(https://github.com/rtissera/libchdr/archive/93d8c239ff0d4e8d7722985992649fce12d2463b.tar.gz "${CMAKE_BINARY_DIR}/_deps/libchdr.tar.gz"
                     f38fb1b3e907c8927271a57ad6e3c02347eaa2d5803f910880b4b3c3021b3657)
endif()
FetchContent_Declare(libchdr
    URL ${CMAKE_BINARY_DIR}/_deps/libchdr.tar.gz
    URL_HASH SHA256=f38fb1b3e907c8927271a57ad6e3c02347eaa2d5803f910880b4b3c3021b3657
    SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(libchdr)
set(qilin_saved_shared ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)
set(WITH_SYSTEM_ZLIB OFF CACHE BOOL "" FORCE)
set(WITH_SYSTEM_ZSTD OFF CACHE BOOL "" FORCE)
set(WITH_LZMA_ASM OFF CACHE BOOL "" FORCE)  # plain C: no assembler needed on any target
add_subdirectory(${libchdr_SOURCE_DIR} ${libchdr_BINARY_DIR} EXCLUDE_FROM_ALL SYSTEM)
set(BUILD_SHARED_LIBS ${qilin_saved_shared})
# bzip2 is a separate dependency for WIA and RVZ. Build the library only.
if(NOT FETCHCONTENT_SOURCE_DIR_BZIP2)
    qilin_fetch_file(https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz "${CMAKE_BINARY_DIR}/_deps/bzip2.tar.gz"
                     ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269)
endif()
FetchContent_Declare(bzip2
    URL ${CMAKE_BINARY_DIR}/_deps/bzip2.tar.gz
    URL_HASH SHA256=ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
    SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(bzip2)
add_library(qilin_bzip2 STATIC
    ${bzip2_SOURCE_DIR}/blocksort.c ${bzip2_SOURCE_DIR}/huffman.c
    ${bzip2_SOURCE_DIR}/crctable.c ${bzip2_SOURCE_DIR}/randtable.c
    ${bzip2_SOURCE_DIR}/compress.c ${bzip2_SOURCE_DIR}/decompress.c
    ${bzip2_SOURCE_DIR}/bzlib.c)
target_include_directories(qilin_bzip2 SYSTEM PUBLIC ${bzip2_SOURCE_DIR})
# bzlib.h uses DLL function pointers on Windows unless BZ_EXPORT is defined.
target_compile_definitions(qilin_bzip2 PUBLIC
    $<$<PLATFORM_ID:Windows>:BZ_EXPORT;NOMINMAX>)
configure_file("${bzip2_SOURCE_DIR}/LICENSE" "${CMAKE_BINARY_DIR}/_deps/bzip2-LICENSE.txt" COPYONLY)
set(QILIN_DECOMPRESSORS chdr-lzma miniz zstd qilin_bzip2)
foreach(library IN LISTS QILIN_DECOMPRESSORS)
    set_target_properties(${library} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(${library} PRIVATE /W0)  # third-party code: its warnings aren't ours
    else()
        target_compile_options(${library} PRIVATE -w)
    endif()
endforeach()
add_library(qilin_compressed STATIC recomp/src/compressed_disc.cpp)
target_include_directories(qilin_compressed PUBLIC recomp/src)
target_include_directories(qilin_compressed SYSTEM PRIVATE ${libchdr_SOURCE_DIR}/deps/lzma-25.01/include
                           ${libchdr_SOURCE_DIR}/deps/miniz-3.1.1 ${libchdr_SOURCE_DIR}/deps/zstd-1.5.7)
target_link_libraries(qilin_compressed PRIVATE ${QILIN_DECOMPRESSORS} qilin_warnings)
set_target_properties(qilin_compressed PROPERTIES POSITION_INDEPENDENT_CODE ON)
# zstd's licence text, which libchdr's copy of its code doesn't carry: for the
# downloads' LICENSES folder (libchdr's LICENSE.txt, the LZMA SDK's LICENSE and
# miniz's notice at the top of miniz.c are in ${libchdr_SOURCE_DIR}).
set(QILIN_ZSTD_LICENSE "${CMAKE_BINARY_DIR}/_deps/zstd-LICENSE.txt")
qilin_fetch_file(https://raw.githubusercontent.com/facebook/zstd/v1.5.7/LICENSE "${QILIN_ZSTD_LICENSE}"
                 7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8)

# ---- Recompiler core ----
add_library(qilin_core STATIC
    recomp/src/dol_json.cpp
    recomp/src/decoder.cpp
    recomp/src/cfg.cpp
    recomp/src/lift.cpp
    recomp/src/idle.cpp
    recomp/src/identify.cpp
    recomp/src/extract.cpp
    recomp/src/sdk_match.cpp
)
target_include_directories(qilin_core PUBLIC recomp/src)
target_link_libraries(qilin_core PUBLIC qilin_dol qilin_compressed PRIVATE qilin_warnings)
qilin_tool(qilin_core)
# identify accepts a build other than the supported ones once it has a library plan of its own
# (data/<ID>_<revision>/plan.tsv): the plans' folders, as this qilin is built.
file(GLOB qilin_plan_files RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/data" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/*/plan.tsv")
list(TRANSFORM qilin_plan_files REPLACE "/plan\\.tsv$" "")
list(SORT qilin_plan_files)
list(JOIN qilin_plan_files "," qilin_plans)
# Source builds use the same plan selection as the player kit.
set(qilin_plan_dir "${CMAKE_CURRENT_SOURCE_DIR}/data")
set(qilin_plan_dependencies)
foreach(plan_id IN LISTS qilin_plan_files)
    list(APPEND qilin_plan_dependencies "${qilin_plan_dir}/${plan_id}/plan.tsv")
endforeach()
set_property(SOURCE recomp/src/identify.cpp APPEND PROPERTY COMPILE_DEFINITIONS "QILIN_PLANS=\"${qilin_plans}\"")

add_executable(qilin recomp/src/main.cpp)
target_link_libraries(qilin PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin)
target_compile_definitions(qilin PRIVATE QILIN_VERSION="${PROJECT_VERSION}")

# ---- Runtime (what players run: no std::format) ----
add_library(qilin_rt STATIC runtime/src/memory.cpp runtime/src/system.cpp runtime/src/report.cpp runtime/src/file.cpp
            runtime/src/fine_condition.cpp
            runtime/src/file_worker.cpp
            runtime/src/fiber.cpp)
target_include_directories(qilin_rt PUBLIC runtime/include)
target_link_libraries(qilin_rt PUBLIC qilin_paths PRIVATE qilin_warnings)
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # The fibers' switch for MSVC, which has no inline assembly (Clang and MinGW: fiber.cpp's own).
    enable_language(ASM_MASM)
    target_sources(qilin_rt PRIVATE runtime/src/fiber_win64.asm)
endif()

enable_testing()

# The downloads' launcher (tools/player-kit/launcher, the same files in every
# QilinRecomp project, copied from Toy Commander's: ADOPTING.md there): its
# core and tests here, its program in the host section below (where SDL3 and
# Dear ImGui are known). Its build test runs the real build with stand-in
# children, and qilin's identify.
option(QILIN_REQUIRE_LAUNCHER_TESTS "Require the launcher's build test (CI): a native build, not a cross-compile" OFF)
if(QILIN_REQUIRE_LAUNCHER_TESTS AND CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "the launcher's build test needs a native build")
endif()
set(QILIN_LAUNCHER_QILIN qilin)
include(tools/player-kit/launcher/launcher.cmake)

# ---- The host platform: window, input and audio (SDL3), Vulkan ----
# Fetched at configure time, pinned, built statically: SDL3, the Vulkan headers
# and volk (which loads Vulkan at run time, so no SDK is needed to build or run).
option(QILIN_HOST "Build the host platform layer (window, Vulkan, input, audio)" ON)
if(QILIN_HOST)
    include(FetchContent)
    set(FETCHCONTENT_QUIET ON)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)  # synthetic input: not needed
    if(QILIN_IOS)
        # Not used on iPadOS: OpenGL ES (no OpenGL anywhere), the camera, and
        # HIDAPI, whose Bluetooth controllers would need a Bluetooth
        # permission; controllers come through Apple's GameController.
        set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
        set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
        set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    elseif(ANDROID)
        # Not used on Android: OpenGL ES (the game draws with Vulkan) and the camera.
        set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
        set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL GIT_TAG release-3.4.20 GIT_SHALLOW ON)
    FetchContent_Declare(VulkanHeaders GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers
                         GIT_TAG vulkan-sdk-1.4.363.0 GIT_SHALLOW ON)
    # volk is one C file: fetched without its own CMake project (SOURCE_SUBDIR points nowhere).
    FetchContent_Declare(volk GIT_REPOSITORY https://github.com/zeux/volk GIT_TAG vulkan-sdk-1.4.363.0 GIT_SHALLOW ON
                         SOURCE_SUBDIR no-cmake)
    FetchContent_MakeAvailable(SDL3 VulkanHeaders volk)
    include(cmake/wii-remote.cmake)
    target_include_directories(SDL3-static PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/host/include")
    # SDL's Wayland protocol headers, made from its own XML, before the
    # system's (as Toy Commander's): SDL adds them as a system folder, and
    # zig's compiler (the Linux download's) searches the system's
    # /usr/include first, whose older wayland-client-protocol.h (Ubuntu
    # 22.04's) lacks what SDL uses (WL_KEYBOARD_KEY_STATE_REPEATED). SDL
    # includes them in quotes, and -iquote folders come before every -I and
    # -isystem one. (An option, not an include folder: CMake would merge
    # that into SDL's system one.)
    if(TARGET SDL3-static AND EXISTS "${sdl3_BINARY_DIR}/wayland-generated-protocols" AND NOT MSVC)
        target_compile_options(SDL3-static BEFORE PRIVATE "-iquote${sdl3_BINARY_DIR}/wayland-generated-protocols")
    endif()
    add_library(qilin_volk STATIC ${volk_SOURCE_DIR}/volk.c)
    target_include_directories(qilin_volk PUBLIC ${volk_SOURCE_DIR})
    target_link_libraries(qilin_volk PUBLIC Vulkan::Headers ${CMAKE_DL_LIBS})
    target_compile_definitions(qilin_volk PUBLIC VK_NO_PROTOTYPES)
    if(QILIN_IOS)
        # MoltenVK is linked in statically (iOS has no dlopen for it), and
        # its library defines every Vulkan function under its own name: volk's
        # pointers of the same names go into namespace volk (VOLK_NAMESPACE,
        # which compiles volk.c as C++), and volk is given MoltenVK's
        # vkGetInstanceProcAddr (host/src/moltenvk.cpp). The window's
        # surface is a Metal layer's (VK_EXT_metal_surface).
        set_source_files_properties(${volk_SOURCE_DIR}/volk.c PROPERTIES LANGUAGE CXX)
        target_compile_definitions(qilin_volk PUBLIC VOLK_NAMESPACE VK_USE_PLATFORM_METAL_EXT)
    endif()

    # Dear ImGui (MIT) for the settings menu, as the other Qilin recomps draw
    # theirs: the same commit (v1.93.0), its core and its SDL3 and Vulkan
    # backends, fetched and pinned. Its Vulkan backend loads its functions
    # through volk (no prototypes).
    qilin_declare_archive(imgui https://github.com/ocornut/imgui/archive/c1aaac65e896a45f81f47a4d68f9959e0f86c859.tar.gz
        b3d8f99838bb3ff05e14185562345f85e00c032da4d8fc277608d7898d847114)
    FetchContent_MakeAvailable(imgui)
    add_library(qilin_imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
    target_include_directories(qilin_imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_compile_definitions(qilin_imgui PUBLIC IMGUI_IMPL_VULKAN_NO_PROTOTYPES VK_NO_PROTOTYPES IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
    target_link_libraries(qilin_imgui PUBLIC SDL3::SDL3-static Vulkan::Headers)
    if(MSVC)
        target_compile_options(qilin_imgui PRIVATE /W0)  # third-party code: its warnings aren't ours
    else()
        target_compile_options(qilin_imgui PRIVATE -w)
    endif()

    # SMAA's tables and AMD FSR 1's constants (both MIT), pinned in host/shaders/post/third_party.txt
    # (fetched, never committed: as Billy Hatcher's and Mario Kart's).
    set(QILIN_POST_SOURCES ${CMAKE_BINARY_DIR}/_deps/qilin_post)
    file(STRINGS host/shaders/post/third_party.txt post_pins REGEX "^[0-9a-f]")
    foreach(pin IN LISTS post_pins)
        separate_arguments(pin)
        list(GET pin 0 pin_hash)
        list(GET pin 1 pin_path)
        list(GET pin 2 pin_url)
        qilin_fetch_file(${pin_url} "${QILIN_POST_SOURCES}/${pin_path}" ${pin_hash})
    endforeach()
    add_library(qilin_host STATIC host/src/vulkan.cpp host/src/display.cpp host/src/post.cpp host/src/fsr_constants.cpp
                host/src/audio.cpp host/src/thread_priority_desktop.cpp host/src/paths.cpp host/src/image.cpp host/src/png_read.cpp host/src/png_write.cpp host/src/capture.cpp host/src/cache_file.cpp host/src/quit_request.cpp
                host/src/screen_dark.cpp
                host/src/fsr3/fsr3_upscale.cpp host/src/fsr3/fsr3_fg.cpp host/src/fsr3/fsr3_inputs.cpp)
    # (host/src/fsr3: AMD FSR 3's upscaler, frame generation and inputs, which the renderer runs.)
    target_include_directories(qilin_host PUBLIC host/include host/src/fsr3 PRIVATE runtime/include ${QILIN_POST_SOURCES})  # (qilin/path.hpp)
    target_link_libraries(qilin_host PUBLIC qilin_volk PRIVATE SDL3::SDL3-static qilin_warnings)
    if(QILIN_IOS)
        target_sources(qilin_host PRIVATE host/src/ios.cpp host/src/moltenvk.cpp)
    endif()
    # The PNG reader and writer, against SDL's.
    add_executable(qilin_image_test host/tests/image_test.cpp)
    target_link_libraries(qilin_image_test PRIVATE qilin_host SDL3::SDL3-static qilin_warnings)
    qilin_tool(qilin_image_test)
    add_test(NAME qilin_image_test COMMAND qilin_image_test)
    set_tests_properties(qilin_image_test PROPERTIES TIMEOUT 60)
    # Vulkan structures are written {sType} with the rest zeroed: that's the idiom, not a mistake.
    # (On the sources, so it comes after -Wextra on the command line.)
    if(NOT MSVC)
        set_source_files_properties(host/src/vulkan.cpp host/src/display.cpp host/src/post.cpp host/src/audio.cpp host/src/paths.cpp
                                    host/src/ios.cpp host/tests/vktest.cpp host/src/fsr3/fsr3_upscale.cpp host/src/fsr3/fsr3_fg.cpp
                                    host/src/fsr3/fsr3_inputs.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    endif()
    # AMD's own header, built for the CPU: its warnings aren't ours.
    set_source_files_properties(host/src/fsr_constants.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>")

    # The Vulkan layer's own test: a device, an offscreen frame, read back. Skips
    # (exit 77) where there's no Vulkan 1.3 device, as on CI runners.
    add_executable(qilin_vktest host/tests/vktest.cpp)
    target_link_libraries(qilin_vktest PRIVATE qilin_host SDL3::SDL3-static qilin_warnings)
    add_test(NAME qilin_vktest COMMAND qilin_vktest)
    set_tests_properties(qilin_vktest PROPERTIES SKIP_RETURN_CODE 77)

    # The rules that need no device, window or controller.
    add_executable(qilin_host_rules_test host/tests/host_rules_test.cpp)
    target_link_libraries(qilin_host_rules_test PRIVATE qilin_host qilin_warnings)
    add_test(NAME qilin_host_rules_test COMMAND qilin_host_rules_test)
    # Signing out of Windows, as the program is told of it.
    add_executable(qilin_quit_request_test host/tests/quit_request_test.cpp)
    target_link_libraries(qilin_quit_request_test PRIVATE qilin_host qilin_warnings)
    add_test(NAME qilin_quit_request_test COMMAND qilin_quit_request_test)
    set_tests_properties(qilin_quit_request_test PROPERTIES TIMEOUT 60)
    # The menu's Back+Start shortcut: neither reaches the game on the way to the menu.
    add_executable(qilin_menu_shortcut_test host/tests/menu_shortcut_test.cpp)
    target_include_directories(qilin_menu_shortcut_test PRIVATE host/include)
    target_link_libraries(qilin_menu_shortcut_test PRIVATE qilin_warnings)
    add_test(NAME qilin_menu_shortcut_test COMMAND qilin_menu_shortcut_test)

    # The data folder from PARTY_SAVE_DIR named in Japanese and with accents:
    # created where it says, and a file written and read back there.
    add_executable(qilin_paths_test host/tests/paths_test.cpp)
    target_link_libraries(qilin_paths_test PRIVATE qilin_host qilin_rt qilin_warnings)
    add_test(NAME qilin_paths_test COMMAND qilin_paths_test)
    # QILIN_SAVE_DIR, as the player kit's launcher passes the data folder (the game's own variable unset).
    add_test(NAME qilin_paths_launcher_test COMMAND qilin_paths_test launcher)
    # One so deep that a save's copy in it is past Windows' 260 characters.
    add_test(NAME qilin_paths_long_test COMMAND qilin_paths_test long)
    # v0.17.0's folder moved to the new place, or played from while the move fails.
    add_test(NAME qilin_paths_move_test COMMAND qilin_paths_test move)

    # One copy of the game to a data folder (paths.hpp's lock).
    add_executable(qilin_folder_lock_test host/tests/folder_lock_test.cpp)
    target_link_libraries(qilin_folder_lock_test PRIVATE qilin_host qilin_warnings)
    add_test(NAME qilin_folder_lock_test COMMAND qilin_folder_lock_test)

    # A controller reaches the game (SDL's virtual gamepad). Needs a window:
    # skips where there's no display, as on CI runners.
    add_executable(qilin_padtest host/tests/padtest.cpp)
    target_link_libraries(qilin_padtest PRIVATE qilin_host SDL3::SDL3-static qilin_warnings)
    add_test(NAME qilin_padtest COMMAND qilin_padtest)
    set_tests_properties(qilin_padtest PROPERTIES SKIP_RETURN_CODE 77)
    # The game's renderer end to end, without the game: GX register writes through
    # the recorder and renderer, the frame read back (skipped without Vulkan 1.3).
    add_executable(party_render_test party/tests/render_test.cpp party/src/recorder.cpp party/src/hud.cpp party/src/texture.cpp party/src/pack_names.cpp
                   party/src/renderer.cpp party/src/interp.cpp party/src/priority.cpp host/src/thread_priority.cpp)
    target_include_directories(party_render_test PRIVATE party/src)
    target_link_libraries(party_render_test PRIVATE qilin_host qilin_rt qilin_warnings)
    qilin_tool(party_render_test)
    if(NOT MSVC)  # Vulkan structures written {sType}, as in the host layer
        set_source_files_properties(party/tests/render_test.cpp party/src/renderer.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    endif()
    add_test(NAME party_render_test COMMAND party_render_test)
    add_test(NAME party_render_test_fsr3 COMMAND party_render_test --fsr3-test)
    set_tests_properties(party_render_test_fsr3 PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_test(NAME party_render_test_lost_device COMMAND party_render_test --lost-device)
    set_tests_properties(party_render_test_lost_device PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
    add_test(NAME party_render_test_scaled_copy COMMAND party_render_test --scaled-copy-test)
    set_tests_properties(party_render_test_scaled_copy PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
    # (25 minutes each: under ASan with lavapipe, CI's sanitizer job, they take many times a plain run.)
    set_tests_properties(party_render_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
    # The same checks on each pixel shader path: the ubershader alone, and
    # every draw specialised to its shape (compiled as it's needed).
    add_test(NAME party_render_test_ubershader COMMAND party_render_test)
    set_tests_properties(party_render_test_ubershader PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500 ENVIRONMENT "PARTY_UBERSHADER=1")
    add_test(NAME party_render_test_specialized COMMAND party_render_test)
    set_tests_properties(party_render_test_specialized PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500 ENVIRONMENT "PARTY_SPECIALIZE_SYNC=1")
    # And with every vertex in the full layout (the compact one is the default).
    add_test(NAME party_render_test_full_vertices COMMAND party_render_test)
    set_tests_properties(party_render_test_full_vertices PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500 ENVIRONMENT "PARTY_FULL_VERTICES=1")
    # And with every renderer multisampled 4x (the menu's setting), as players may have it.
    add_test(NAME party_render_test_msaa COMMAND party_render_test)
    set_tests_properties(party_render_test_msaa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500 ENVIRONMENT "PARTY_MSAA=4")
    # What reads the depth and the constant alpha, as on a GPU without dual-source blending (many phones).
    add_test(NAME party_no_dual_source_test COMMAND party_render_test --no-dual-source-test)
    set_tests_properties(party_no_dual_source_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 ENVIRONMENT "PARTY_MSAA=4")
    # Their renderer keeps compiled pipelines in the data folder: a folder of each test's own, not the player's.
    foreach(t party_render_test party_render_test_fsr3 party_render_test_lost_device party_render_test_scaled_copy
              party_render_test_ubershader party_render_test_specialized party_render_test_full_vertices
              party_render_test_msaa party_no_dual_source_test)
        set_property(TEST ${t} APPEND PROPERTY ENVIRONMENT "PARTY_SAVE_DIR=${CMAKE_CURRENT_BINARY_DIR}/test-data/${t}")
    endforeach()
    add_test(NAME party_pack_test COMMAND party_render_test --pack-test)  # (texture packs: names, PNG files, dumps, replacements; no GPU)
    set_tests_properties(party_pack_test PROPERTIES TIMEOUT 60)

    # More environment for the tests that open a Vulkan device (VAR=value;...): CI's LeakSanitizer
    # run preloads the driver, so the loader's dlclose at vkDestroyInstance doesn't unmap it before
    # the leak check, which then can't name (or suppress) what the driver keeps.
    set(QILIN_GRAPHICS_TEST_ENV "" CACHE STRING "Extra environment for the tests that draw (VAR=value;...)")
    if(QILIN_GRAPHICS_TEST_ENV)
        set_property(TEST qilin_vktest qilin_padtest party_render_test party_render_test_ubershader
                     party_render_test_specialized party_render_test_full_vertices party_render_test_msaa party_no_dual_source_test party_render_test_scaled_copy party_render_test_lost_device party_render_test_fsr3 APPEND PROPERTY ENVIRONMENT ${QILIN_GRAPHICS_TEST_ENV})
    endif()

    # The downloads' launcher, `Play <game>` (Windows: .exe; macOS: the
    # app's program), which reads kit/game.txt (tools/player-kit/launcher).
    find_package(Threads REQUIRED)
    if(NOT ANDROID)  # (Android's is the app's own, tools/player-kit/android)
        qilin_launcher_program(IMGUI_DIR ${imgui_SOURCE_DIR} LIBRARIES qilin_imgui qilin_volk SDL3::SDL3-static Threads::Threads)
    endif()
    if(WIN32)
        # The launcher's icon for the game too, which the player's PC links
        # (the player kit's icon.o; QILIN_WINDOWS_RESOURCES is launcher.cmake's).
        if(QILIN_WINDOWS_RESOURCES)
            # (party/res/game.rc: the icon and the games' manifest, UTF-8 and long paths)
            add_library(qilin_game_icon OBJECT party/res/game.rc)
        elseif(QILIN_PLAYER_KIT)
            message(FATAL_ERROR "the player kit needs QILIN_WINDOWS_RESOURCES=ON (the game's icon and manifest)")
        endif()
    endif()
    # A GLSL compiler for tools/build_shaders.py (the SPIR-V is committed: only
    # someone changing a shader needs one). Off by default; with it on, the
    # qilin_shader_compiler target builds Khronos's glslang from source and
    # tools/build_shaders.py finds it in the build folder (--compiler names it
    # when the build folder is elsewhere).
    option(QILIN_SHADER_COMPILER "Build glslang, to regenerate the committed SPIR-V" OFF)
    if(QILIN_SHADER_COMPILER)
        set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
        set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
        set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
        set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
        set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
        set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(glslang GIT_REPOSITORY https://github.com/KhronosGroup/glslang GIT_TAG 15.1.0 GIT_SHALLOW ON
                             EXCLUDE_FROM_ALL)
        FetchContent_MakeAvailable(glslang)
        add_custom_target(qilin_shader_compiler DEPENDS glslang-standalone)
    endif()
endif()

# The macOS download's CMake side (the universal kit): tools/player-kit/macos.cmake.
# The iOS kit (iPadOS and iOS, a device or the Simulator) is the Mac
# download's too, but built for iOS: tools/player-kit/ios.cmake. Android's
# kit is its own download: tools/player-kit/android.cmake.
if(ANDROID)
    include(tools/player-kit/android.cmake)
elseif(QILIN_IOS)
    include(tools/player-kit/ios.cmake)
elseif(APPLE)
    include(tools/player-kit/macos.cmake)
endif()

# ---- Tests (no game files needed) ----
add_executable(qilin_tests recomp/tests/tests.cpp)
target_link_libraries(qilin_tests PRIVATE qilin_core qilin_bzip2 qilin_rt qilin_warnings)
qilin_tool(qilin_tests)
add_test(NAME qilin_tests COMMAND qilin_tests)
# Damaged and made-up disc images, from a fixed seed (runtime/tests/fuzz.hpp); the time limit is for a
# reader that never ends.
add_executable(qilin_disc_fuzz_test recomp/tests/disc_fuzz_test.cpp)
target_include_directories(qilin_disc_fuzz_test PRIVATE runtime/tests recomp/src)
target_link_libraries(qilin_disc_fuzz_test PRIVATE qilin_core qilin_bzip2 qilin_warnings)
qilin_tool(qilin_disc_fuzz_test)
add_test(NAME qilin_disc_fuzz_test COMMAND qilin_disc_fuzz_test)
set_tests_properties(qilin_disc_fuzz_test PROPERTIES TIMEOUT 300)
# The SDK matcher (recomp/src/sdk_match.hpp): its shapes against the table the runtime has
# (party/src/sdk_symbols.inc), and matching on a made-up program. No game files.
add_executable(qilin_sdk_match_test recomp/tests/sdk_match_test.cpp)
target_include_directories(qilin_sdk_match_test PRIVATE party/src)
target_link_libraries(qilin_sdk_match_test PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin_sdk_match_test)
add_test(NAME qilin_sdk_match_test COMMAND qilin_sdk_match_test)
# Paired singles as vectors (cpu.hpp, ps::V) against the scalar single-mode helpers: the
# implementation this build uses, the plain pairs every other host gets, and on x86 the NEON
# one's logic over x86 stand-ins for its intrinsics.
add_executable(qilin_ps_test recomp/tests/ps_test.cpp)
target_link_libraries(qilin_ps_test PRIVATE qilin_rt qilin_warnings)
qilin_tool(qilin_ps_test)
add_test(NAME qilin_ps_test COMMAND qilin_ps_test)
add_executable(qilin_ps_test_pairs recomp/tests/ps_test.cpp)
target_compile_definitions(qilin_ps_test_pairs PRIVATE QILIN_PS_SCALAR)
target_link_libraries(qilin_ps_test_pairs PRIVATE qilin_rt qilin_warnings)
qilin_tool(qilin_ps_test_pairs)
add_test(NAME qilin_ps_test_pairs COMMAND qilin_ps_test_pairs)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    add_executable(qilin_ps_test_neon_shim recomp/tests/ps_test.cpp)
    target_compile_definitions(qilin_ps_test_neon_shim PRIVATE QILIN_PS_NEON_SHIM)
    target_link_libraries(qilin_ps_test_neon_shim PRIVATE qilin_rt qilin_warnings)
    qilin_tool(qilin_ps_test_neon_shim)
    add_test(NAME qilin_ps_test_neon_shim COMMAND qilin_ps_test_neon_shim)
endif()
# The real qilin on Unicode folder names (Japanese and accents: no ANSI code page holds both).
add_test(NAME qilin_command_line_test COMMAND qilin_tests --qilin $<TARGET_FILE:qilin>)
# The crash handler's report, from a host thread that says what it is: a bad access, and a stack
# overflow (which needs the handler's own stack). Judged by the report; not under the sanitizers,
# which take these faults themselves.
if(NOT QILIN_SANITIZE)
    add_executable(qilin_crash_report_test runtime/tests/crash_report_test.cpp)
    target_link_libraries(qilin_crash_report_test PRIVATE qilin_rt qilin_warnings)
    add_test(NAME qilin_crash_report_test_fault COMMAND qilin_crash_report_test fault)
    set_tests_properties(qilin_crash_report_test_fault PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: (an access violation|a segmentation fault|a bus error)[^\n]*\n  .not on a guest thread: on the test's thread[^\n]*\n  build: the test's build 1.2.3 \\((Windows|Linux|macOS) (x86-64|ARM64)\\)")
    add_test(NAME qilin_crash_report_test_overflow COMMAND qilin_crash_report_test overflow)
    set_tests_properties(qilin_crash_report_test_overflow PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: (a stack overflow|a segmentation fault|a bus error)[^\n]*\n  .not on a guest thread: on the test's thread")
    # The same on a fiber's stack, as guest threads run: an overflow there is named as one.
    add_test(NAME qilin_crash_report_test_fiber_fault COMMAND qilin_crash_report_test fiber-fault)
    set_tests_properties(qilin_crash_report_test_fiber_fault PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: (an access violation|a segmentation fault|a bus error)[^\n]*\n  .not on a guest thread: on the test's thread")
    add_test(NAME qilin_crash_report_test_fiber_overflow COMMAND qilin_crash_report_test fiber-overflow)
    set_tests_properties(qilin_crash_report_test_fiber_overflow PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: a stack overflow \\(a fiber's stack[^\n]*\n  .not on a guest thread: on the test's thread")
    # A library's std::abort and an exception nothing caught are reported too; two threads crashing at
    # once give one report.
    add_test(NAME qilin_crash_report_test_abort COMMAND qilin_crash_report_test abort)
    add_test(NAME qilin_crash_report_test_exception COMMAND qilin_crash_report_test exception)
    add_test(NAME qilin_crash_report_test_two COMMAND qilin_crash_report_test two)
    set_tests_properties(qilin_crash_report_test_abort PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: an abort[^\n]*\n")
    set_tests_properties(qilin_crash_report_test_exception PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: an exception nothing caught[^\n]*the test's exception")
    set_tests_properties(qilin_crash_report_test_two PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "crashed: " FAIL_REGULAR_EXPRESSION "crashed: .*crashed: ")
    # The log file stops at 64 MiB, but for a crash report after it.
    add_test(NAME qilin_crash_report_test_log COMMAND qilin_crash_report_test log)
    set_tests_properties(qilin_crash_report_test_log PROPERTIES TIMEOUT 120)
endif()
# The file worker (runtime/src/file_worker.cpp): settings and captures written off the presenting and
# game threads, in order, waited for at exit.
add_executable(qilin_file_worker_test runtime/tests/file_worker_test.cpp)
target_link_libraries(qilin_file_worker_test PRIVATE qilin_rt qilin_warnings)
add_test(NAME qilin_file_worker_test COMMAND qilin_file_worker_test)
# A condition variable whose timed waits sleep on Windows too (fine_condition.hpp).
add_executable(qilin_fine_condition_test runtime/tests/fine_condition_test.cpp)
target_link_libraries(qilin_fine_condition_test PRIVATE qilin_rt qilin_warnings)
add_test(NAME qilin_fine_condition_test COMMAND qilin_fine_condition_test)
set_tests_properties(qilin_fine_condition_test PROPERTIES TIMEOUT 60)
# A capture's files, the PNG and tar writers (capture.cpp), read back by an independent reading of
# each format (from Ridge Racer 7's and Mario Kart: Double Dash!!'s).
add_executable(qilin_capture_test host/tests/capture_test.cpp host/src/capture.cpp host/src/png_write.cpp)
target_include_directories(qilin_capture_test PRIVATE host/include)
target_link_libraries(qilin_capture_test PRIVATE qilin_warnings)
qilin_tool(qilin_capture_test)
add_test(NAME qilin_capture_test COMMAND qilin_capture_test)
add_executable(qilin_frame_times_test host/tests/frame_times_test.cpp)
target_include_directories(qilin_frame_times_test PRIVATE host/include)
target_link_libraries(qilin_frame_times_test PRIVATE qilin_warnings)
qilin_tool(qilin_frame_times_test)
add_test(NAME qilin_frame_times_test COMMAND qilin_frame_times_test)
add_executable(qilin_audio_transition_test host/tests/audio_transition_test.cpp)
target_include_directories(qilin_audio_transition_test PRIVATE host/include)
target_link_libraries(qilin_audio_transition_test PRIVATE qilin_warnings)
qilin_tool(qilin_audio_transition_test)
add_test(NAME qilin_audio_transition_test COMMAND qilin_audio_transition_test)
add_executable(qilin_audio_band_limit_test host/tests/audio_band_limit_test.cpp)
target_include_directories(qilin_audio_band_limit_test PRIVATE host/include)
target_link_libraries(qilin_audio_band_limit_test PRIVATE qilin_warnings)
qilin_tool(qilin_audio_band_limit_test)
add_test(NAME qilin_audio_band_limit_test COMMAND qilin_audio_band_limit_test)
# The pipeline cache's files: a unique temporary, synced, then put in place (from Punch-Out!!).
add_executable(qilin_cache_file_test host/tests/cache_file_test.cpp host/src/cache_file.cpp)
target_include_directories(qilin_cache_file_test PRIVATE host/include)
target_link_libraries(qilin_cache_file_test PRIVATE qilin_warnings)
qilin_tool(qilin_cache_file_test)
add_test(NAME qilin_cache_file_test COMMAND qilin_cache_file_test)

# The system font made for OSInitFont (rom_font.hpp): its header, widths and sheet.
add_executable(party_rom_font_test party/tests/rom_font_test.cpp party/src/rom_font.cpp)
target_include_directories(party_rom_font_test PRIVATE party/src)
target_link_libraries(party_rom_font_test PRIVATE qilin_warnings)
qilin_tool(party_rom_font_test)
add_test(NAME party_rom_font_test COMMAND party_rom_font_test)

# The thread model (the game's scheduler and interrupt layer) with guest
# functions written in C++: no game files needed.
# Fibers: switching, and a fiber saved and put back to resume the same point again (any thread).
add_executable(qilin_fiber_test runtime/tests/fiber_test.cpp)
target_link_libraries(qilin_fiber_test PRIVATE qilin_rt qilin_warnings)
qilin_tool(qilin_fiber_test)
add_test(NAME qilin_fiber_test COMMAND qilin_fiber_test)

add_executable(party_threads_test party/tests/threads_test.cpp party/src/threads.cpp party/src/os.cpp party/src/restart.cpp party/src/priority.cpp host/src/thread_priority.cpp
               party/src/rom_font.cpp)
target_include_directories(party_threads_test PRIVATE party/src host/include)  # (priority.cpp: phone_cores.hpp)
target_link_libraries(party_threads_test PRIVATE party_test_game qilin_rt qilin_warnings)
qilin_tool(party_threads_test)
add_test(NAME party_threads_test COMMAND party_threads_test)
# The thread model's tests: 0.3 s on an idle computer, 107 s measured (2026-12-17, Wii Sports) while a
# parallel build (-j 32 on 16 cores) loaded every core: each guest thread switch waits for a host thread
# to be woken. 300 s leaves room for a slower runner.
set_tests_properties(party_threads_test PROPERTIES TIMEOUT 300)
add_test(NAME party_threads_test_shutdown COMMAND party_threads_test)
set_tests_properties(party_threads_test_shutdown PROPERTIES TIMEOUT 300 ENVIRONMENT THREADS_TEST_LEAVE=shutdown
                     PASS_REGULAR_EXPRESSION "the game chose to power off: closing")
add_test(NAME party_threads_test_cancel_main COMMAND party_threads_test)
set_tests_properties(party_threads_test_cancel_main PROPERTIES TIMEOUT 300 ENVIRONMENT THREADS_TEST_LEAVE=cancel-main
                     PASS_REGULAR_EXPRESSION "the game chose to power off: closing")
add_test(NAME party_threads_test_restart COMMAND party_threads_test)
set_tests_properties(party_threads_test_restart PROPERTIES TIMEOUT 300 ENVIRONMENT THREADS_TEST_LEAVE=restart
                     PASS_REGULAR_EXPRESSION "all passed after OSRestart started the program again" FAIL_REGULAR_EXPRESSION "FAIL")

# The guest's clock: pauses and host stops (sleep, a debugger) left out of the time base.
add_executable(party_guest_clock_test party/tests/guest_clock_test.cpp)
target_include_directories(party_guest_clock_test PRIVATE party/src)
target_link_libraries(party_guest_clock_test PRIVATE qilin_warnings)
qilin_tool(party_guest_clock_test)
add_test(NAME party_guest_clock_test COMMAND party_guest_clock_test)
set_tests_properties(party_guest_clock_test PROPERTIES TIMEOUT 60)

# The settings file's reader and writer.
add_executable(party_settings_test party/tests/settings_test.cpp party/src/settings.cpp)
target_include_directories(party_settings_test PRIVATE party/src host/include)
target_link_libraries(party_settings_test PRIVATE party_test_game qilin_rt qilin_warnings)
qilin_tool(party_settings_test)
add_test(NAME party_settings_test COMMAND party_settings_test)
# The settings menu in its languages: every text has its phrase (menu_text.hpp), and every page fits a
# computer's window and, drawn as a phone or tablet has it, theirs. No window and no graphics card.
if(TARGET qilin_host AND NOT QILIN_IOS AND NOT ANDROID)
    add_executable(party_menu_text_test party/tests/menu_text_test.cpp)
    target_include_directories(party_menu_text_test PRIVATE party/src)
    target_link_libraries(party_menu_text_test PRIVATE qilin_imgui qilin_warnings)
    qilin_tool(party_menu_text_test)
    add_test(NAME party_menu_text_test COMMAND party_menu_text_test ${CMAKE_SOURCE_DIR}/party/src ${CMAKE_SOURCE_DIR}/host ${CMAKE_SOURCE_DIR}/runtime)
    foreach(test party_menu_layout_test party_menu_layout_phone_test)
        add_executable(${test} party/tests/menu_layout_test.cpp party/src/settings.cpp party/src/save_history.cpp party/src/mii_db.cpp)
        target_include_directories(${test} PRIVATE party/src)
        target_link_libraries(${test} PRIVATE qilin_host qilin_imgui qilin_dol qilin_rt SDL3::SDL3-static qilin_warnings)
        qilin_tool(${test})
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    target_compile_definitions(party_menu_layout_phone_test PRIVATE QILIN_MENU_HANDHELD=1)
    if(NOT MSVC)  # menu.cpp's Vulkan structures, {sType} with the rest zeroed
        set_source_files_properties(party/tests/menu_layout_test.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    endif()
endif()
# The app sent to the background: a save under way let finish, then the game parked.
add_executable(party_background_test party/tests/background_test.cpp)
target_include_directories(party_background_test PRIVATE party/src)
target_link_libraries(party_background_test PRIVATE qilin_warnings)
qilin_tool(party_background_test)
add_test(NAME party_background_test COMMAND party_background_test)

# The other names of a texture pack's files (pack_names.hpp).
add_executable(party_pack_names_test party/tests/pack_names_test.cpp party/src/pack_names.cpp)
target_include_directories(party_pack_names_test PRIVATE party/src host/include runtime/include)
target_link_libraries(party_pack_names_test PRIVATE qilin_warnings)
qilin_tool(party_pack_names_test)
add_test(NAME party_pack_names_test COMMAND party_pack_names_test)

# The wider picture without the game (hud.cpp, enhance.cpp): frames recorded through the real
# recorder from GX register writes, unwidened and widened, their cameras and flat parts compared.
# (The recorder's texture packs read and write PNG files through the host layer.)
if(TARGET qilin_host)
    add_executable(party_enhance_test party/tests/enhance_test.cpp party/src/recorder.cpp party/src/hud.cpp
                   party/src/enhance.cpp party/src/texture.cpp party/src/pack_names.cpp party/src/priority.cpp host/src/thread_priority.cpp)
    target_include_directories(party_enhance_test PRIVATE party/src host/include)
    target_link_libraries(party_enhance_test PRIVATE qilin_host qilin_rt qilin_warnings)
    qilin_tool(party_enhance_test)
    add_test(NAME party_enhance_test COMMAND party_enhance_test)
endif()
# Pictures between frames without a window, GPU or game (interp.cpp): pairing and blending on
# frames made by hand, with the wider picture's placing (Mario Kart's mkdd_interp_test).
add_executable(party_interp_test party/tests/interp_test.cpp party/src/interp.cpp party/src/hud.cpp)
target_include_directories(party_interp_test PRIVATE party/src host/include runtime/include)
target_link_libraries(party_interp_test PRIVATE qilin_warnings)
qilin_tool(party_interp_test)
add_test(NAME party_interp_test COMMAND party_interp_test)

# The lifter's differential test: random encodings of every instruction in the
# slice, lifted at build time, run against an independent reference interpreter.
add_executable(qilin_difftest_gen recomp/tests/difftest/gen.cpp)
target_link_libraries(qilin_difftest_gen PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin_difftest_gen)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/difftest_cases.cpp
    COMMAND qilin_difftest_gen ${CMAKE_CURRENT_BINARY_DIR}/difftest_cases.cpp 96
    DEPENDS qilin_difftest_gen
    COMMENT "Generating the lifter's differential test cases")
add_executable(qilin_difftest
    recomp/tests/difftest/run.cpp
    recomp/tests/difftest/ref.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/difftest_cases.cpp)
target_include_directories(qilin_difftest PRIVATE recomp/tests/difftest)
target_link_libraries(qilin_difftest PRIVATE qilin_core qilin_rt qilin_warnings)
qilin_tool(qilin_difftest)
# Generated code: the lifter's output isn't held to our warning set (unused labels, locals).
if(MSVC)
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/difftest_cases.cpp PROPERTIES COMPILE_OPTIONS "/w;/bigobj")
else()
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/difftest_cases.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()
add_test(NAME qilin_difftest COMMAND qilin_difftest)
# Small programs (calls, loops, branches, single mode across instructions) against the same
# reference: what the lifter does across instructions, which the test above can't see.
add_executable(qilin_seqtest_gen recomp/tests/difftest/seqgen.cpp)
target_include_directories(qilin_seqtest_gen PRIVATE recomp/tests/difftest runtime/include)
target_link_libraries(qilin_seqtest_gen PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin_seqtest_gen)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/seqtest_cases.cpp
    COMMAND qilin_seqtest_gen ${CMAKE_CURRENT_BINARY_DIR}/seqtest_cases.cpp
    DEPENDS qilin_seqtest_gen
    COMMENT "Generating the lifter's sequence test cases")
add_executable(qilin_seqtest
    recomp/tests/difftest/seqrun.cpp
    recomp/tests/difftest/ref.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/seqtest_cases.cpp)
target_include_directories(qilin_seqtest PRIVATE recomp/tests/difftest)
target_link_libraries(qilin_seqtest PRIVATE qilin_core qilin_rt qilin_warnings)
qilin_tool(qilin_seqtest)
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/seqtest_cases.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w;/bigobj,-w>")
# Keep line numbers for generated cases without full GCC sanitizer debug data.
if(QILIN_SANITIZE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_property(SOURCE ${CMAKE_CURRENT_BINARY_DIR}/seqtest_cases.cpp APPEND PROPERTY COMPILE_OPTIONS -g1)
endif()
add_test(NAME qilin_seqtest COMMAND qilin_seqtest)

# The runtime's floating-point helpers against exact rational arithmetic
# (recomp/tests/fp/fp_check.py): rounding, the NI flush, round25, the single
# multiply-add's one rounding, conversions, quantisation, and fres/frsqrte
# (with exact results from Andrew Church's tests). Built with this compiler and run on this
# CPU, so each CI platform checks its own FPU's part in the results.
add_executable(qilin_fp_eval recomp/tests/fp/fp_eval.cpp)
target_link_libraries(qilin_fp_eval PRIVATE qilin_rt qilin_warnings)
qilin_tool(qilin_fp_eval)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    # The headers a kit gives the player's compiler: every one the lifted code reads, and no other.
    # The Android app's texts: every one has a phrase in each language (tools/player-kit/android, Say.java).
    add_test(NAME qilin_android_text_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/android_text_test.py)
    add_test(NAME qilin_kit_headers_test COMMAND Python3::Interpreter -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/player-kit/check-kit-includes.py)
    add_test(NAME qilin_fp_check COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/recomp/tests/fp/fp_check.py
             $<TARGET_FILE:qilin_fp_eval> --cases 40000)
endif()

# ---- The shared runtime: everything a game's program has but its lifted code ----
# Compiled once, as the static library party_runtime: the RP runtime (party/src) and
# every game's description (party/games/<id>.cpp, game.hpp). Each game's program
# links it with its own lifted code and party_game_<exe>, the one small file
# that says which game it is (party/games/select.cpp, -DRP_GAME=<name>).
set(party_runtime_sources party/src/save_history.cpp party/src/mii_db.cpp party/src/main.cpp party/src/boot.cpp party/src/os.cpp party/src/nwc24.cpp party/src/dvd.cpp party/src/vi.cpp
    party/src/threads.cpp party/src/sc.cpp party/src/gpu.cpp party/src/video.cpp party/src/wpad.cpp party/src/nand.cpp party/src/hw.cpp party/src/dsp.cpp
    party/src/ax.cpp party/src/recorder.cpp party/src/hud.cpp party/src/enhance.cpp party/src/interp.cpp party/src/mtxtag.cpp party/src/phone.cpp party/src/texture.cpp party/src/pack_names.cpp
    party/src/renderer.cpp party/src/settings.cpp party/src/restart.cpp party/src/profile.cpp party/src/menu.cpp party/src/mii_editor.cpp party/src/priority.cpp host/src/thread_priority.cpp
    party/src/motion.cpp party/src/controls.cpp party/src/rom_font.cpp party/src/exec.cpp party/src/modules.cpp party/src/sdk_party.cpp
    party/src/coroutines.cpp)
if(ANDROID)
    list(APPEND party_runtime_sources party/src/android_touch.cpp)  # the app's touch controls and their JNI natives
endif()
# The games' descriptions (game.hpp): data only, in the runtime and in the tests.
set(party_game_descriptions party/games/SUPE01.cpp party/games/all.cpp)
# The games: program name, the name of its description in party::games, its
# disc ID, its title, how many files its lifted code is split into (by its
# size: Resort's main.dol is about twice the others'), and the cache variable
# naming the player's main.dol.
set(party_games wiiparty)
set(party_game_wiiparty_args wii_party SUPE01 "Wii Party" 64 QILIN_PARTY_DOL)
set(QILIN_PARTY_DOL "" CACHE FILEPATH "Wii Party (USA, SUPE01) main.dol: builds the wiiparty program")
set(QILIN_PARTY_MODULES "all" CACHE STRING "Wii Party's modules to build into the program (files/rel/<name>.rel.lz): all, or a list of names")

# The tests' game: the descriptions, with Wii Play's chosen (settings file names and the like).
add_library(party_test_game STATIC ${party_game_descriptions} party/games/select.cpp)
target_include_directories(party_test_game PUBLIC party/src)
target_compile_definitions(party_test_game PRIVATE PARTY_GAME=wii_party)
target_link_libraries(party_test_game PUBLIC qilin_rt PRIVATE qilin_warnings)
qilin_tool(party_test_game)

if(QILIN_HOST)
    add_library(party_runtime STATIC ${party_runtime_sources} ${party_game_descriptions})
    target_include_directories(party_runtime PUBLIC party/src)
    target_link_libraries(party_runtime PUBLIC qilin_rt qilin_dol qilin_host qilin_imgui SDL3::SDL3-static PRIVATE qilin_warnings)
    target_compile_definitions(party_runtime PRIVATE PARTY_VERSION="${PROJECT_VERSION}")
    if(WIN32)
        target_link_libraries(party_runtime PUBLIC winmm)  # timeBeginPeriod (main.cpp)
    endif()
    if(MSVC)
        target_link_options(party_runtime INTERFACE /STACK:16777216)  # lifted calls nest as deeply as the guest's
    endif()
    if(NOT MSVC)  # Vulkan structures written {sType}, as in the host layer
        set_source_files_properties(party/src/renderer.cpp party/src/menu.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    endif()
    # The GPU's front end (gpu.cpp) on its own thread, fed GX's commands and registers: no game, no window.
    # (The selector is compiled in: party_runtime calls game(), and GNU ld reads static libraries in order.)
    if(NOT QILIN_IOS)
        add_executable(party_gpu_test party/tests/gpu_test.cpp party/games/select.cpp)
        target_include_directories(party_gpu_test PRIVATE party/src runtime/include)
        target_compile_definitions(party_gpu_test PRIVATE PARTY_GAME=wii_party)
        target_link_libraries(party_gpu_test PRIVATE party_runtime qilin_warnings)
        add_test(NAME party_gpu_test COMMAND party_gpu_test)
        add_test(NAME party_gpu_test_call_past_memory COMMAND party_gpu_test --call-past-memory)
        add_test(NAME party_gpu_test_no_position COMMAND party_gpu_test --no-position)
        set_tests_properties(party_gpu_test_no_position PROPERTIES TIMEOUT 60)
        set_tests_properties(party_gpu_test_call_past_memory PROPERTIES TIMEOUT 60
            PASS_REGULAR_EXPRESSION "ok   the call was skipped")
        add_executable(party_wpad_test party/tests/wpad_test.cpp party/games/select.cpp)
        target_compile_definitions(party_wpad_test PRIVATE PARTY_GAME=wii_party)
        target_link_libraries(party_wpad_test PRIVATE party_runtime qilin_warnings)
        add_test(NAME party_wpad_test COMMAND party_wpad_test)
        set_tests_properties(party_wpad_test PROPERTIES TIMEOUT 60)
        # 0.1 s idle; it waits up to 30 s for the renderer thread (a bound on a hang, for a computer busy with builds).
        set_tests_properties(party_gpu_test PROPERTIES TIMEOUT 120 ENVIRONMENT "PARTY_GPU_THREAD=1;PARTY_REPLAY=0")
        # The texture cache's page watch, and each writer of guest memory against it (77: protection can't be used here).
        add_test(NAME party_watch_test COMMAND party_gpu_test --watch-test)
        set_tests_properties(party_watch_test PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
    endif()
endif()

# Windows: the games' manifest (UTF-8 for every narrow path and string, long paths, so a data
# folder deeper than 260 characters works): MSVC's linker takes the .manifest, MinGW links the
# resource (where there is a resource compiler: QILIN_WINDOWS_RESOURCES, launcher.cmake's).
function(party_manifest target)
    if(MSVC)
        target_sources(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/party/res/party.manifest)
    elseif(WIN32 AND QILIN_WINDOWS_RESOURCES)
        target_sources(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/party/res/game.rc)
    endif()
endfunction()
# The recompiler too: the launcher has it unpack a disc into a staging folder deep in the data
# folder, and without the manifest a path past 260 characters (or one outside the code page)
# failed half-way with "can't create ...".
party_manifest(qilin)
if(WIN32 AND (MSVC OR QILIN_WINDOWS_RESOURCES))  # the manifest at work: paths in any script, and long ones
    add_executable(party_utf8_paths_test party/tests/utf8_paths_test.cpp)
    target_link_libraries(party_utf8_paths_test PRIVATE qilin_rt qilin_warnings)
    party_manifest(party_utf8_paths_test)
    add_test(NAME party_utf8_paths_test COMMAND party_utf8_paths_test)
    # A data folder past 260 characters: skipped where the system doesn't allow long paths.
    add_test(NAME party_long_paths_test COMMAND party_utf8_paths_test long)
    set_tests_properties(party_long_paths_test PROPERTIES SKIP_RETURN_CODE 77)
endif()

# One game: its selector (party_game_<exe>, always), and, given its main.dol and
# its library plan (data/<id>/plan.tsv), its program <exe>: qilin lift turns
# the main.dol into C++ at build time, into the build tree (generated/<exe>),
# never the source tree. Without a main.dol, <exe>_link_check links the
# runtime with the selector and empty tables (tools/player-kit/link_check.cpp),
# so every compiler checks that each game's program is complete.
#
# A game with more than one program (Wii Sports Resort's MotionPlus movie,
# files/sys/mpls_movie/player.dol: game.hpp's Program, `built` false) gets
# each further program lifted here into a namespace of its own and linked into
# the same executable, once the runtime can hand over to it.
function(party_game exe description id title lift_files dol_variable)
    add_library(party_game_${exe} STATIC party/games/select.cpp)
    target_include_directories(party_game_${exe} PRIVATE party/src runtime/include)
    target_compile_definitions(party_game_${exe} PRIVATE PARTY_GAME=${description})
    target_link_libraries(party_game_${exe} PRIVATE qilin_warnings)
    if(NOT QILIN_HOST)
        if(${dol_variable})
            message(FATAL_ERROR "${title} needs the host platform layer: configure with QILIN_HOST=ON")
        endif()
        return()
    endif()
    set(dol "${${dol_variable}}")
    if(NOT dol)
        if(NOT QILIN_IOS AND NOT ANDROID)
            # The selector is compiled into the program, not linked from party_game_<exe>:
            # party_runtime calls game(), and GNU ld reads static libraries in order.
            add_executable(${exe}_link_check tools/player-kit/link_check.cpp party/games/select.cpp)
            party_manifest(${exe}_link_check)
            target_include_directories(${exe}_link_check PRIVATE party/src runtime/include)
            target_compile_definitions(${exe}_link_check PRIVATE PARTY_GAME=${description})
            target_link_libraries(${exe}_link_check PRIVATE party_runtime)
        endif()
        return()
    endif()
    if(QILIN_IOS)
        message(FATAL_ERROR "iOS builds make the iOS kit only: the game is linked by its Xcode project (tools/player-kit/ios)")
    endif()
    get_filename_component(sys_dir "${dol}" DIRECTORY)
    file(GLOB disc_headers CONFIGURE_DEPENDS "${sys_dir}/boot.bin" "${sys_dir}/../disc/header.bin")
    set(gen ${CMAKE_CURRENT_BINARY_DIR}/generated/${exe})
    set(gen_sources ${gen}/table.cpp ${gen}/replaced.cpp ${gen}/build_record.cpp)
    math(EXPR last "${lift_files} - 1")
    foreach(i RANGE ${last})
        string(LENGTH "${i}" len)
        if(len EQUAL 1)
            set(i "00${i}")
        elseif(len EQUAL 2)
            set(i "0${i}")
        endif()
        list(APPEND gen_sources ${gen}/lifted_${i}.cpp)
    endforeach()
    add_custom_command(
        OUTPUT ${gen}/functions.hpp ${gen_sources}
        COMMAND qilin lift ${dol} -o ${gen} --plans "${qilin_plan_dir}" --files ${lift_files} --game ${id}
        DEPENDS qilin ${dol} ${disc_headers} ${qilin_plan_dependencies}
        COMMENT "Lifting ${title}'s main.dol to C++"
        VERBATIM)
    # The relocatable modules (files/rel/<name>.rel.lz beside the disc's sys/main.dol): each lifted
    # on its own at its place in the module space (recomp/src/rel.hpp), the ones QILIN_PARTY_MODULES
    # names ("all": every one). A module the game links that isn't built stops the game, naming it.
    set(asset_dir "${sys_dir}/../files")
    if(NOT EXISTS "${asset_dir}" AND IS_DIRECTORY "${sys_dir}/../root")
        set(asset_dir "${sys_dir}/../root")
    endif()
    get_filename_component(rel_dir "${asset_dir}/rel" ABSOLUTE)
    file(GLOB rel_files "${rel_dir}/*.rel.lz")
    set(module_decls "")
    set(module_list "")
    set(module_hashes "")
    foreach(rel IN LISTS rel_files)
        get_filename_component(module "${rel}" NAME)
        string(REGEX REPLACE "\\.rel\\.lz$" "" module "${module}")
        if(NOT QILIN_PARTY_MODULES STREQUAL "all" AND NOT module IN_LIST QILIN_PARTY_MODULES)
            continue()
        endif()
        # Some files are copies of another (Wii Party's mg408 is mg215, and eight more): one module
        # ID, one place, so one is built (the runtime finds a module's code by its ID).
        file(SHA256 "${rel}" rel_hash)
        if(rel_hash IN_LIST module_hashes)
            continue()
        endif()
        list(APPEND module_hashes ${rel_hash})
        file(SIZE "${rel}" rel_size)
        set(module_files 8)
        if(rel_size LESS 65536)
            set(module_files 1)
        endif()
        set(mgen ${gen}/rel/${module})
        # (Names unique across modules: with one name in several folders, CMake gives each file an
        # object name of its own, and MSBuild then compiles them one at a time, not with /MP.)
        set(module_sources ${mgen}/${module}_table.cpp)
        math(EXPR mlast "${module_files} - 1")
        foreach(i RANGE ${mlast})
            list(APPEND module_sources ${mgen}/${module}_lifted_00${i}.cpp)
        endforeach()
        add_custom_command(
            OUTPUT ${mgen}/module.hpp ${module_sources}
            COMMAND qilin lift-rel ${dol} --rel ${rel_dir} --module ${module} -o ${mgen} --plans "${qilin_plan_dir}" --files ${module_files}
            DEPENDS qilin ${dol} ${disc_headers} ${qilin_plan_dependencies} ${rel} ${gen}/functions.hpp
            COMMENT "Lifting ${title}'s module ${module} to C++"
            VERBATIM)
        list(APPEND gen_sources ${module_sources})
        string(APPEND module_decls "extern const ::qilin::rt::ModuleEntry kModule_${module};\n")
        string(APPEND module_list "    &kModule_${module},\n")
    endforeach()
    file(CONFIGURE OUTPUT ${gen}/modules.cpp CONTENT
         "// Generated by CMake: the modules built into the program.\n#include \"qilin/rt/system.hpp\"\n\nnamespace qilin::gen {\n${module_decls}extern const ::qilin::rt::ModuleEntry* const kModules[] = {\n${module_list}    nullptr,\n};\n}  // namespace qilin::gen\n")
    list(APPEND gen_sources ${gen}/modules.cpp)
    add_executable(${exe} ${gen_sources} party/games/select.cpp)
    party_manifest(${exe})
    target_include_directories(${exe} PRIVATE ${gen} party/src runtime/include)
    target_compile_definitions(${exe} PRIVATE PARTY_GAME=${description})
    target_link_libraries(${exe} PRIVATE party_runtime)
    # The lifter's output isn't held to our warning set (unused labels and locals).
    if(MSVC)
        set_source_files_properties(${gen_sources} PROPERTIES COMPILE_OPTIONS "/w;/bigobj")
        # MSBuild compiles one project's files one at a time without this: the lifted files take long
        # (cmake --build --parallel runs projects side by side, not one project's files).
        # Bounded: a lifted file's compiler takes up to about 1 GB, and unbounded /MP with several
        # builds at once ran a 32 GB PC out of memory (Mario Kart's and Simpsons' measurement).
        if(CMAKE_GENERATOR MATCHES "Visual Studio")
            target_compile_options(${exe} PRIVATE /MP${QILIN_MSVC_MP})
        endif()
    elseif(QILIN_SANITIZE AND NOT QILIN_SANITIZE_LIFTED)
        set_source_files_properties(${gen_sources} PROPERTIES COMPILE_OPTIONS "-w;-fno-sanitize=all;-g0")
    else()
        set_source_files_properties(${gen_sources} PROPERTIES COMPILE_OPTIONS "-w")
    endif()
    message(STATUS "${title}: ${exe} is built from ${dol}")
endfunction()
# As many at once as the memory holds at 1 GB each beside about 3 GB for Windows and Visual Studio, and
# as the processor has threads, up to 6 (which was the number everywhere, too many for 8 GB).
cmake_host_system_information(RESULT qilin_memory_mb QUERY TOTAL_PHYSICAL_MEMORY)
cmake_host_system_information(RESULT qilin_threads QUERY NUMBER_OF_LOGICAL_CORES)
math(EXPR qilin_mp "(${qilin_memory_mb} - 3000) / 1000")
if(qilin_mp GREATER qilin_threads)
    set(qilin_mp ${qilin_threads})
endif()
if(qilin_mp GREATER 6)
    set(qilin_mp 6)
elseif(qilin_mp LESS 1)
    set(qilin_mp 1)
endif()
set(QILIN_MSVC_MP ${qilin_mp} CACHE STRING "Files of a game MSVC compiles at once (/MP<n>)")
foreach(exe IN LISTS party_games)
    party_game(${exe} ${party_game_${exe}_args})
    # With the player's main.dol: the SDK found by its shape there is the table's, exactly (qilin sdk).
    list(GET party_game_${exe}_args 1 id)
    list(GET party_game_${exe}_args 4 dol_variable)
    if(${dol_variable})
        add_test(NAME qilin_sdk_match_${exe} COMMAND qilin sdk ${${dol_variable}} --game ${id})
    endif()
endforeach()

# ---- The player kit: everything the games' programs need but the code lifted from main.dol ----
# For the downloads (tools/player-kit, kit.cmake), one for the three games:
# the shared runtime and every library it links (the host layer, SDL3, Dear
# ImGui, volk) in one archive, wii_kit (kit/lib/libwii_kit.a), each game's
# selector as its own (kit/lib/lib<exe>.a), with qilin, the games' library
# plans and build-flags.txt: how the launcher compiles and links the code it
# lifts from the player's own main.dol.
option(QILIN_PLAYER_KIT "Build the player kit (tools/player-kit): the games' runtime as one archive, for the downloads" OFF)
# What the lifted code is compiled with, in build-flags.txt: as the game
# programs' (CMake's Release flags, and -ffp-contract=off from above).
set(QILIN_LIFTED_OPTIONS -ffp-contract=off)
if(QILIN_PLAYER_KIT)
    if(NOT QILIN_HOST OR NOT TARGET SDL3-static)
        message(FATAL_ERROR "the player kit needs the host layer with SDL3 built statically (QILIN_HOST=ON)")
    endif()
    include(tools/player-kit/kit.cmake)
    set(kit_ids)
    set(kit_selectors)
    foreach(exe IN LISTS party_games)
        list(GET party_game_${exe}_args 1 id)
        list(APPEND kit_ids ${id})
        list(APPEND kit_selectors party_game_${exe})
    endforeach()
    qilin_player_kit(NAME wii GAMES ${party_games} IDS ${kit_ids} GAME_LIBRARIES ${kit_selectors}
                     LIBRARIES party_runtime qilin_rt qilin_dol qilin_host qilin_imgui qilin_volk SDL3-static)
endif()

add_executable(party_save_history_test party/tests/save_history_test.cpp party/src/save_history.cpp)
target_include_directories(party_save_history_test PRIVATE party/src)
target_link_libraries(party_save_history_test PRIVATE qilin_rt qilin_warnings)
qilin_tool(party_save_history_test)
add_test(NAME party_save_history_test COMMAND party_save_history_test)

# The GPU command stream's scan (the display lists copied as called): in pieces as a byte at a time.
add_executable(party_command_scan_test party/tests/command_scan_test.cpp)
target_include_directories(party_command_scan_test PRIVATE party/src)
target_link_libraries(party_command_scan_test PRIVATE qilin_warnings)
qilin_tool(party_command_scan_test)
add_test(NAME party_command_scan_test COMMAND party_command_scan_test)
set_tests_properties(party_command_scan_test PROPERTIES TIMEOUT 60)

add_executable(party_nand_test party/tests/nand_test.cpp party/src/nand.cpp party/src/mii_db.cpp party/src/save_history.cpp)
target_include_directories(party_nand_test PRIVATE party/src host/include)
target_link_libraries(party_nand_test PRIVATE party_test_game qilin_rt qilin_warnings)
qilin_tool(party_nand_test)
add_test(NAME party_nand_test COMMAND party_nand_test)
add_test(NAME party_nand_test_deep COMMAND party_nand_test deep)  # its data folder very deep in others
add_test(NAME party_nand_thread_test COMMAND party_nand_test)  # the same with the closes on the save thread, as in the game
set_tests_properties(party_nand_thread_test PROPERTIES ENVIRONMENT "NAND_TEST_THREAD=1" TIMEOUT 60)

# Which description a lifted build gets (party/games/all.cpp, game.hpp's choose_game), and the regions.
add_executable(party_game_choice_test party/tests/game_choice_test.cpp)
target_include_directories(party_game_choice_test PRIVATE party/src)
target_link_libraries(party_game_choice_test PRIVATE party_test_game qilin_rt qilin_warnings)
qilin_tool(party_game_choice_test)
add_test(NAME party_game_choice_test COMMAND party_game_choice_test)

# The Mii database: its build and CRC, the starter Miis against RFL's checks, edits, sharing between the games.
add_executable(party_mii_test party/tests/mii_test.cpp party/src/mii_db.cpp party/src/save_history.cpp)
target_include_directories(party_mii_test PRIVATE party/src host/include)
target_link_libraries(party_mii_test PRIVATE qilin_rt qilin_warnings)
qilin_tool(party_mii_test)
add_test(NAME party_mii_test COMMAND party_mii_test)

# The DSP's and AI's registers and the audio DMA's clock, without a microcode or a sound device.
add_executable(party_audio_dma_test party/tests/audio_dma_test.cpp party/src/dsp.cpp)
target_include_directories(party_audio_dma_test PRIVATE party/src)
target_link_libraries(party_audio_dma_test PRIVATE qilin_rt qilin_warnings)
qilin_tool(party_audio_dma_test)
add_test(NAME party_audio_dma_test COMMAND party_audio_dma_test)

# The DSP's mailboxes, its ROM's loader and its control register (dsp.cpp), driven as the console's OS does.
add_executable(party_dsp_control_test party/tests/dsp_control_test.cpp party/src/dsp.cpp)
target_include_directories(party_dsp_control_test PRIVATE party/src)
target_compile_definitions(party_dsp_control_test PRIVATE DSP_TEST_GAME=party)
target_link_libraries(party_dsp_control_test PRIVATE qilin_rt qilin_warnings)
qilin_tool(party_dsp_control_test)
add_test(NAME party_dsp_control_test COMMAND party_dsp_control_test)
# What must stop with a message that names it.
foreach(refused "name=12345678" "parameter=80F3D002" "place=00000123" "data=00000456" "program=62 bytes at 00100000")
    string(REGEX MATCH "^[a-z]+" what "${refused}")
    string(REGEX REPLACE "^[a-z]+=" "" message "${refused}")
    add_test(NAME party_dsp_control_test_${what} COMMAND party_dsp_control_test ${what})
    set_tests_properties(party_dsp_control_test_${what} PROPERTIES PASS_REGULAR_EXPRESSION "${message}" FAIL_REGULAR_EXPRESSION "did not stop" TIMEOUT 60)
endforeach()

# The sound mixer (ax.cpp) on made-up sounds, with results worked out by hand. (The test has its own log(), fatal()
# and user_folder(): only the headers of qilin_rt and qilin_host.)
add_executable(party_ax_test party/tests/ax_test.cpp party/src/ax.cpp)
target_include_directories(party_ax_test PRIVATE party/src runtime/include host/include)
target_link_libraries(party_ax_test PRIVATE qilin_warnings)
qilin_tool(party_ax_test)
add_test(NAME party_ax_test COMMAND party_ax_test)

# The Wii Remote's emulated sensors against KPAD's and KMPLS's math (motion.hpp).
add_executable(party_motion_test party/tests/motion_test.cpp party/src/motion.cpp)
target_include_directories(party_motion_test PRIVATE party/src host/include)
target_link_libraries(party_motion_test PRIVATE qilin_warnings)
qilin_tool(party_motion_test)
add_test(NAME party_motion_test COMMAND party_motion_test)

# Android's touch controls: the overlay's buttons and stick as the player's controls, and the
# Settings button, without Android (party/src/android_touch.cpp, touch.hpp).
add_executable(party_touch_test party/tests/touch_test.cpp party/src/android_touch.cpp)
target_include_directories(party_touch_test PRIVATE party/src host/include runtime/include)
target_link_libraries(party_touch_test PRIVATE qilin_warnings)
qilin_tool(party_touch_test)
add_test(NAME party_touch_test COMMAND party_touch_test)

# The strokes it draws through the games' own recognisers (Tennis, Boxing, Bowling, Charge!).
add_executable(party_gesture_test party/tests/gesture_test.cpp party/src/motion.cpp)
target_include_directories(party_gesture_test PRIVATE party/src)
target_link_libraries(party_gesture_test PRIVATE qilin_warnings)
qilin_tool(party_gesture_test)
add_test(NAME party_gesture_test COMMAND party_gesture_test)

add_executable(qilin_analog_test host/tests/analog_test.cpp)
add_executable(qilin_wii_ir_test host/tests/wii_ir_test.cpp)
target_include_directories(qilin_wii_ir_test PRIVATE host/include)
target_link_libraries(qilin_wii_ir_test PRIVATE qilin_warnings)
add_test(NAME qilin_wii_ir_test COMMAND qilin_wii_ir_test)
target_include_directories(qilin_analog_test PRIVATE host/include)
target_link_libraries(qilin_analog_test PRIVATE qilin_warnings)
qilin_tool(qilin_analog_test)
add_test(NAME qilin_analog_test COMMAND qilin_analog_test)
# Which pad bit each face button is, by its printed letters (pad.hpp's face_buttons).
add_executable(qilin_face_buttons_test host/tests/face_buttons_test.cpp)
target_include_directories(qilin_face_buttons_test PRIVATE host/include)
target_link_libraries(qilin_face_buttons_test PRIVATE qilin_warnings)
qilin_tool(qilin_face_buttons_test)
add_test(NAME qilin_face_buttons_test COMMAND qilin_face_buttons_test)
if(QILIN_HOST)
    add_executable(qilin_audio_callback_test host/tests/audio_callback_test.cpp)
    target_link_libraries(qilin_audio_callback_test PRIVATE qilin_host SDL3::SDL3-static qilin_warnings)
    qilin_tool(qilin_audio_callback_test)
    add_test(NAME qilin_audio_callback_test COMMAND qilin_audio_callback_test)
    set_tests_properties(qilin_audio_callback_test PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy;SDL_AUDIO_DEVICE_SAMPLE_FRAMES=128" TIMEOUT 90)
    # The sound on a device of 16 kHz: audio.cpp built once more, told so by the test (never heard).
    add_executable(qilin_low_rate_device_test host/tests/low_rate_device_test.cpp host/src/audio.cpp)
    target_compile_definitions(qilin_low_rate_device_test PRIVATE SDL_GetAudioDeviceFormat=low_rate_device_format)
    target_include_directories(qilin_low_rate_device_test PRIVATE runtime/include)
    target_link_libraries(qilin_low_rate_device_test PRIVATE qilin_host SDL3::SDL3-static qilin_warnings)
    qilin_tool(qilin_low_rate_device_test)
    add_test(NAME qilin_low_rate_device_test COMMAND qilin_low_rate_device_test)
    set_tests_properties(qilin_low_rate_device_test PROPERTIES TIMEOUT 60)
endif()

if(Python3_FOUND)
    add_test(NAME party_timing_check_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/timing_check_test.py)
    # The shader generator's file modes and messages (no compiler needed).
    add_test(NAME party_shader_build_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/shader_build_test.py)
    # The Android setup's scripts (downloads, the SDK Manager's prompts, recovery), without downloading anything.
    add_test(NAME party_android_builder_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/android_builder_test.py)
    # The Android app's launcher and game processes: Tap the game's own, touch passed along, the game's ending waited for, Back.
    add_test(NAME party_android_app_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/android_app_test.py)
    # cmake/fetch_file.cmake against a server of the test's own: refused twice, then right; wrong; gone.
    add_test(NAME party_fetch_file_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/fetch_file_test.py --cmake ${CMAKE_COMMAND})
    # PARTY_PROFILE's report naming lifted functions without a PDB (a synthetic image).
    add_test(NAME party_profile_report_test COMMAND Python3::Interpreter
             ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/profile_report_test.py)
    # The Android overlay's own pointer handling and layout, on a desktop Java where there is one.
    find_package(Java QUIET COMPONENTS Runtime Development)
    if(Java_FOUND)
        add_test(NAME party_android_touch_layout_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/android_touch_test.py
                 --java ${Java_JAVA_EXECUTABLE} --javac ${Java_JAVAC_EXECUTABLE})
    endif()
endif()
if(Python3_FOUND AND UNIX)
    add_test(NAME party_launcher_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/launcher_test.py)
endif()
find_program(QILIN_POWERSHELL NAMES pwsh powershell)
if(QILIN_POWERSHELL)
    add_test(NAME party_powershell_syntax_test COMMAND ${QILIN_POWERSHELL} -NoProfile -ExecutionPolicy Bypass
             -File ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/powershell_syntax_test.ps1)
endif()
# party.sh, the Linux and macOS players' build from source, read by sh (no CI job runs it otherwise):
# every line parses, and --help answers.
find_program(QILIN_SH NAMES sh)
if(QILIN_SH)
    add_test(NAME party_shell_syntax_test COMMAND ${QILIN_SH} -c "sh -n \"$1\" && sh \"$1\" --help >/dev/null" sh
             ${CMAKE_CURRENT_SOURCE_DIR}/party.sh)
endif()

# Bounded DOL loading, including an allocation-limited oversized-file regression.
# Not under the sanitizers: the test replaces the global operator new, which their runtimes
# define too (Clang's, linked whole, clash with it at the link).
if(NOT QILIN_SANITIZE)
    add_executable(qilin_dol_load_test recomp/tests/dol_load_test.cpp)
    target_link_libraries(qilin_dol_load_test PRIVATE qilin_dol qilin_warnings)
    if(COMMAND qilin_tool)
        qilin_tool(qilin_dol_load_test)
    endif()
    add_test(NAME qilin_dol_load_test COMMAND qilin_dol_load_test "${CMAKE_CURRENT_BINARY_DIR}/dol-load-check-$<CONFIG>")
endif()

# The modules' decompression, headers, layout and linker (recomp/src/rel.*), which the lifter and
# the runtime's OSLink share, on synthetic modules.
add_executable(qilin_rel_test recomp/tests/rel_test.cpp)
target_link_libraries(qilin_rel_test PRIVATE qilin_dol qilin_warnings)
if(COMMAND qilin_tool)
    qilin_tool(qilin_rel_test)
endif()
add_test(NAME qilin_rel_test COMMAND qilin_rel_test)

# Malformed extracted-disc tables must stop before unsafe paths or directory walks.
add_executable(qilin_dvd_fst_test party/tests/dvd_fst_test.cpp)
target_include_directories(qilin_dvd_fst_test PRIVATE party/src runtime/include host/include)
target_link_libraries(qilin_dvd_fst_test PRIVATE qilin_warnings)
qilin_tool(qilin_dvd_fst_test)
add_test(NAME qilin_dvd_fst_test COMMAND qilin_dvd_fst_test "${CMAKE_CURRENT_BINARY_DIR}/dvd-fst-check-$<CONFIG>")

# The threads a picture waits for, ahead of the rest (thread_priority.hpp).
find_package(Threads REQUIRED)
add_executable(qilin_thread_priority_test host/tests/thread_priority_test.cpp host/src/thread_priority.cpp)
target_include_directories(qilin_thread_priority_test PRIVATE host/include)
target_link_libraries(qilin_thread_priority_test PRIVATE qilin_warnings Threads::Threads ${CMAKE_DL_LIBS})
add_test(NAME qilin_thread_priority_test COMMAND qilin_thread_priority_test)
add_test(NAME qilin_thread_priority_off_test COMMAND qilin_thread_priority_test off)
set_tests_properties(qilin_thread_priority_off_test PROPERTIES ENVIRONMENT "QILIN_PRIORITY=normal")
