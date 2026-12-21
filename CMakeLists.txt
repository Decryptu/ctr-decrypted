cmake_minimum_required(VERSION 3.20)
# macOS 11 is the first release on Apple Silicon, so every arm64 Mac runs the
# game. Set before project(), which reads it. OpenSSL is built for the same
# minimum (tools/ci/build-openssl-macos.sh).
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project(CTR-Native C)
include(CheckCCompilerFlag)

set(CTR_NATIVE_VERSION "0.1.0-beta.7.1")

# asio/ssl.hpp pulls in the deprecated rfc2818_verification, which reads OpenSSL
# structs that OpenSSL 4 made opaque (it fails to compile there). We verify
# hosts with host_name_verification (X509_check_host), so its include guard is
# predefined and the vendored asio stays untouched.
set(AP_ASIO_SKIP_RFC2818 ASIO_SSL_RFC2818_VERIFICATION_HPP)

# Archipelago integration: OFF = clean vanilla build; ON = AP mod build.
# Build clean:  cmake -S . -B build
# Build mod:    cmake -S . -B build-ap -DCTR_AP=ON   (outputs ctr_native_ap.exe)
option(CTR_AP "Build with Archipelago integration" OFF)
option(CTR_AP_RELIC_CALIBRATION "Record local Relic reports for private playtests" OFF)
option(CTR_AP_FRAME_CAPTURE "Capture recent AP frame timings on exit without Steam launch arguments" OFF)
option(CTR_AP_CHARACTER_LOOKS "Enable the experimental character look hooks" OFF)
option(CTR_AP_LAP_UPLOAD "Enable the experimental AI lap upload action" OFF)
# CI release packaging (tools/ci/build-clients.sh) sets this ON so the window
# title is the plain version. Local builds leave it OFF and keep the dev
# marker "| Internal" in the title. Title only; no other behaviour changes.
option(CTR_RELEASE_BUILD "Release flavour: window title without the Internal dev marker" OFF)
option(CTR_AP_AUTHORING "Expose Archipelago authoring tools (developer builds only)" OFF)

# Custom-track loader (Baby T Park event spike, rung 1): OFF = retail behaviour;
# ON = hash-verify a configured .lev/.vrm pair and serve it in place of an
# arcade track's BIGFILE subfile group, and make the configured Gem Cup
# destination a single race on it. Every source change is inside
# #ifdef CTR_CUSTOM_TRACKS, so with this OFF the build is identical to main.
#   cmake -S . -B build-ct -DCTR_AP=ON -DCTR_CUSTOM_TRACKS=ON
option(CTR_CUSTOM_TRACKS "Load a hash-verified custom track from disk" OFF)

# Authoring features. Each one also builds without Archipelago (CTR_AP=OFF);
# docs/CUSTOM_TRACKS.md explains the custom track system they belong to.
#   CTR_CUSTOM_PACKAGES  package library, Track Manager, Arcade and Time Trial
#                        custom pages, offline package loader, Saphi catalogue
#                        and install, custom music. Needs CTR_CUSTOM_TRACKS.
#   CTR_BOX_AUTHORING    Box Author Mode, the in-game box placement editor.
#   CTR_AI_LAP_RECORDER  the AI lap recorder. Always compiled into CTR_AP
#                        builds, so this option only matters with CTR_AP=OFF.
# With CTR_AP=ON, packages follow CTR_CUSTOM_TRACKS (the player client's Mods
# menu and the box authoring download both have them) and Box Author Mode
# follows CTR_AP_AUTHORING.
#
# The authoring client is the one-switch, no-Archipelago build of all of them:
#   cmake -S . -B build-authoring -DCTR_AUTHORING_CLIENT=ON
# (outputs ctr_native_authoring, never connects to anything but Project Saphi).
option(CTR_CUSTOM_PACKAGES "Custom-track package library, Track Manager and Saphi install" OFF)
option(CTR_BOX_AUTHORING "Box Author Mode (in-game box placement editor)" OFF)
option(CTR_AI_LAP_RECORDER "AI lap recorder without Archipelago" OFF)
option(CTR_AUTHORING_CLIENT "Authoring client without Archipelago: all authoring features" OFF)

if(CTR_AUTHORING_CLIENT)
    if(CTR_AP)
        message(FATAL_ERROR "CTR_AUTHORING_CLIENT is the build without Archipelago. "
            "The Archipelago box authoring download is -DCTR_AP=ON -DCTR_AP_AUTHORING=ON.")
    endif()
    set(CTR_CUSTOM_TRACKS ON)
    set(CTR_CUSTOM_PACKAGES ON)
    set(CTR_BOX_AUTHORING ON)
    set(CTR_AI_LAP_RECORDER ON)
endif()
if(CTR_AP)
    if((CTR_CUSTOM_PACKAGES AND NOT CTR_CUSTOM_TRACKS) OR (CTR_BOX_AUTHORING AND NOT CTR_AP_AUTHORING))
        message(FATAL_ERROR "With CTR_AP=ON, CTR_CUSTOM_PACKAGES comes from CTR_CUSTOM_TRACKS and "
            "CTR_BOX_AUTHORING from CTR_AP_AUTHORING. Do not set them directly.")
    endif()
    set(CTR_CUSTOM_PACKAGES ${CTR_CUSTOM_TRACKS})
    set(CTR_BOX_AUTHORING ${CTR_AP_AUTHORING})
    set(CTR_AI_LAP_RECORDER OFF) # always present in an AP build; no define needed
elseif(CTR_AP_AUTHORING)
    message(FATAL_ERROR "CTR_AP_AUTHORING needs CTR_AP=ON. For the build without "
        "Archipelago use -DCTR_AUTHORING_CLIENT=ON.")
endif()
if(CTR_CUSTOM_PACKAGES AND NOT CTR_CUSTOM_TRACKS)
    message(FATAL_ERROR "CTR_CUSTOM_PACKAGES needs CTR_CUSTOM_TRACKS=ON")
endif()

# 64-bit engine (x86_64, arm64): the compiler's native pointer size is used.
# Off: the build is forced to 32-bit x86, whatever the host. Windows releases
# are 32-bit and Linux releases 64-bit, so that is each host's default; the
# 32-bit Linux build (-DCTR_64BIT=OFF) stays the reference for bit-exact runs.
if(NOT WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(CTR_64BIT_DEFAULT ON)
else()
    set(CTR_64BIT_DEFAULT OFF)
endif()
option(CTR_64BIT "Build the 64-bit engine with the compiler's native target" ${CTR_64BIT_DEFAULT})

if(CTR_64BIT)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "CTR_64BIT needs a 64-bit compiler (MSYS2 UCRT64 or CLANGARM64, or a 64-bit Linux gcc/clang)")
    endif()
elseif(NOT CMAKE_C_COMPILER_TARGET MATCHES "i.86" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "i.86")
    set(CMAKE_C_FLAGS "-m32 ${CMAKE_C_FLAGS}")
    # C++ asset and network code has to match the 32-bit engine.
    set(CMAKE_CXX_FLAGS "-m32 ${CMAKE_CXX_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "-m32 ${CMAKE_EXE_LINKER_FLAGS}")
endif()

set(CTR_NATIVE_MSVC_FRONTEND OFF)
if(CMAKE_C_COMPILER_ID STREQUAL "MSVC" OR CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    set(CTR_NATIVE_MSVC_FRONTEND ON)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
# Plain char is signed, as on the PS1 and x86 (and with MSVC); arm64 Linux
# compilers make it unsigned unless told (docs/64BIT.md).
if(NOT CTR_NATIVE_MSVC_FRONTEND)
    add_compile_options(-fsigned-char)
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE NEVER)

execute_process(
    COMMAND git rev-parse --short=12 HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE CTR_NATIVE_GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT CTR_NATIVE_GIT_HASH)
    set(CTR_NATIVE_GIT_HASH "unknown")
endif()

execute_process(
    COMMAND git diff --quiet --exit-code
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    RESULT_VARIABLE CTR_NATIVE_GIT_DIRTY
    ERROR_QUIET
)
if(CTR_NATIVE_GIT_DIRTY EQUAL 0)
    set(CTR_NATIVE_BUILD_ID "${CTR_NATIVE_GIT_HASH}")
else()
    set(CTR_NATIVE_BUILD_ID "${CTR_NATIVE_GIT_HASH}-dirty")
endif()

function(ctr_native_add_label_warning_if_supported target warning flag_check)
    set(saved_required_flags "${CMAKE_REQUIRED_FLAGS}")
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
        set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -Werror=unknown-warning-option")
    endif()

    check_c_compiler_flag("${warning}" "${flag_check}")
    set(CMAKE_REQUIRED_FLAGS "${saved_required_flags}")

    if(${flag_check})
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C>:${warning}>")
    endif()
endfunction()

# SDL3
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
# Native first-run disc picker (issue #334, slice 2) uses SDL_ShowOpenFileDialog.
set(SDL_DIALOG ON CACHE BOOL "" FORCE)
set(SDL_TRAY OFF CACHE BOOL "" FORCE)
set(SDL_POWER OFF CACHE BOOL "" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
set(SDL_OFFSCREEN OFF CACHE BOOL "" FORCE)
set(SDL_SNDIO OFF CACHE BOOL "" FORCE)
set(SDL_SNDIO_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_X11_XSCRNSAVER OFF CACHE BOOL "" FORCE)
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)

# libusb for SDL's raw-USB controller drivers (Switch 2 Pro Controller and other Switch 2 pads).
# SDL probes libusb with a test compile at configure time, so the static library has to exist
# before SDL is configured: build the vendored copy now with the same compiler.
option(CTR_LIBUSB "Link SDL against the vendored libusb (Windows)" ON)
if(WIN32 AND CTR_LIBUSB)
    set(CTR_LIBUSB_BUILD_DIR ${CMAKE_BINARY_DIR}/libusb)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -S ${CMAKE_SOURCE_DIR}/externals/libusb -B ${CTR_LIBUSB_BUILD_DIR}
                -G ${CMAKE_GENERATOR}
                -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
                -DCMAKE_C_FLAGS=${CMAKE_C_FLAGS}
                -DCMAKE_BUILD_TYPE=Release
        RESULT_VARIABLE ctr_libusb_configure)
    if(ctr_libusb_configure EQUAL 0)
        execute_process(COMMAND ${CMAKE_COMMAND} --build ${CTR_LIBUSB_BUILD_DIR}
            RESULT_VARIABLE ctr_libusb_build)
    endif()
    if(NOT ctr_libusb_configure EQUAL 0 OR NOT ctr_libusb_build EQUAL 0)
        message(FATAL_ERROR "Building the vendored libusb failed (pass -DCTR_LIBUSB=OFF to build without it)")
    endif()
    set(LibUSB_INCLUDE_PATH ${CMAKE_SOURCE_DIR}/externals/libusb/libusb CACHE PATH "" FORCE)
    set(LibUSB_LIBRARY ${CTR_LIBUSB_BUILD_DIR}/libusb-1.0.a CACHE FILEPATH "" FORCE)
    set(SDL_HIDAPI_LIBUSB ON CACHE BOOL "" FORCE)
    set(SDL_HIDAPI_LIBUSB_SHARED OFF CACHE BOOL "" FORCE)
endif()

add_subdirectory(externals/SDL)

# CTR Native
enable_language(CXX)
add_executable(ctr_native main.c platform/native_build_id.c platform/native_crash_log.c
    platform/native_dualshock_overlay.c platform/native_fakecrash.cpp)
target_compile_features(ctr_native PRIVATE cxx_std_17)
set_target_properties(ctr_native PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
if(CTR_AP AND CTR_CUSTOM_TRACKS AND CTR_AP_RELIC_CALIBRATION)
    target_compile_definitions(ctr_native PRIVATE CTR_AP_RELIC_CALIBRATION)
endif()
if(CTR_AP AND CTR_AP_FRAME_CAPTURE)
    target_compile_definitions(ctr_native PRIVATE CTR_AP_FRAME_CAPTURE)
endif()
target_include_directories(ctr_native PRIVATE ${CMAKE_SOURCE_DIR}/include)
# Icon: platform/icon, rebuilt from icon.png by tools/decrypted/make_icon.py.
if(WIN32)
    enable_language(RC)
    target_sources(ctr_native PRIVATE platform/icon/ctr.rc)
endif()
target_compile_definitions(ctr_native PRIVATE
    CTR_NATIVE
    CTR_INTERNAL
    CTR_NATIVE_VERSION=\"${CTR_NATIVE_VERSION}\"
)
# Strict C17 makes glibc hide its POSIX and BSD declarations (fdopen, fileno,
# fsync, O_CLOEXEC...), which the Linux platform code uses. _DEFAULT_SOURCE
# restores the set a non-strict build gets.
if(NOT WIN32)
    target_compile_definitions(ctr_native PRIVATE _DEFAULT_SOURCE)
endif()
# Only native_build_id.c sees the commit, so a new commit does not change
# main.c's unity build (which defeated the compiler cache and recompiled the
# whole game on every reconfigure).
set_property(SOURCE platform/native_build_id.c APPEND PROPERTY COMPILE_DEFINITIONS
    CTR_NATIVE_BUILD_ID=\"${CTR_NATIVE_BUILD_ID}\")

# Custom-track loader. platform/native_custom_tracks.c is part of the main.c
# unity build and its whole body is #ifdef CTR_CUSTOM_TRACKS, so the option only
# has to add compile definitions; with it OFF the file expands to nothing.
#
# The expanded MEMPACK arena comes with it, and is not separable. A retail
# arcade track's resident payload fits the 1.27 MiB retail allocator; the
# custom track this spike loads is 2,470,836 bytes, so the retail-pressure
# window cannot hold it at all and the load would fail in MEMPACK_AllocMem.
# CTR_NATIVE_MEMPACK_RETAIL_PRESSURE=0 selects the 8 MiB arena in
# platform/native_memory.c. Audited for this spike: the allocator, the sector
# arithmetic in LOAD_ReadFile_ex and the pointer-map fixup in LOAD_RunPtrMap are
# all 32-bit-clean with orders of magnitude of headroom. Two known deviations
# come with it: DrawLevelOvr1P_TryConvertNativeMempackPointerToPsxWord assumes a
# 2 MiB window, so a >2 MiB LEV falls back to host bytes for the quad otIndex
# (mid-detail z-sort artifacts, visual only); and
# NativeCheckpoint_RegisterPointerSlot's 65,536-entry list is reset only in
# MEMPACK_Init, so a much larger LEV loads slowly and past the cap drops slots
# that savestates and replays need.
if(CTR_CUSTOM_TRACKS)
    target_compile_definitions(ctr_native PRIVATE
        CTR_CUSTOM_TRACKS
        CTR_NATIVE_MEMPACK_RETAIL_PRESSURE=0
    )
endif()

# Custom-track packages (library, Track Manager, Arcade custom pages, the
# offline package loader and Saphi install). CTR_CUSTOM_PACKAGES is the one
# switch every guarded call site checks. The AP clients build these sources
# inside the CTR_AP block below; the authoring client without
# Archipelago builds them here, together with the Saphi downloader.
set(CTR_CUSTOM_PACKAGE_SOURCES
    platform/native_custom_package.cpp
    platform/native_custom_package_files.cpp
    platform/native_custom_package_job.cpp
    platform/native_custom_builtin.cpp
    platform/native_custom_package_owned.c
    platform/native_custom_content_verify.c
    platform/native_custom_offline.c
    platform/native_custom_music.c
    platform/native_custom_track_library.c
    platform/native_custom_unicode.c
    platform/native_mods_off.c
    platform/native_racer_library.cpp
    platform/native_saphi_catalogue.cpp
    platform/native_track_picture.c
    platform/native_track_minimap.c
    platform/native_xdelta_import.cpp
    platform/native_xdelta_decode.c
    vendor/utf8proc/utf8proc.c)

if(NOT CTR_AP)
    if(CTR_CUSTOM_PACKAGES)
        set(AP_VENDOR ${CMAKE_SOURCE_DIR}/ap/vendor)
        include(${CMAKE_SOURCE_DIR}/cmake/CustomPackageDeps.cmake)
        # The Saphi downloader needs TLS (OpenSSL on Linux, WinHTTP on Windows),
        # SHA-1/SHA-256 (OpenSSL EVP) and zlib on both, and standalone asio on
        # Linux. Static archives, as in the AP build.
        set(OPENSSL_USE_STATIC_LIBS TRUE)
        if(NOT APPLE)
            set(ZLIB_USE_STATIC_LIBS TRUE)
        endif()
        find_package(OpenSSL REQUIRED)
    if(WIN32 AND TARGET OpenSSL::Crypto)
        # OpenSSL 4's static libcrypto draws its random numbers from BCryptGenRandom:
        # on the crypto target, bcrypt always links after it
        set_property(TARGET OpenSSL::Crypto APPEND PROPERTY INTERFACE_LINK_LIBRARIES bcrypt)
    endif()
        find_package(ZLIB REQUIRED)
        find_package(Threads REQUIRED)
        add_library(custom_package STATIC ${CTR_CUSTOM_PACKAGE_SOURCES}
            ap/ap_custom_track_download.cpp ap/ap_track_registry.cpp ap/ap_track_consent.cpp)
        set_target_properties(custom_package PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
        target_include_directories(custom_package PRIVATE ${CMAKE_SOURCE_DIR}/include
            ${CMAKE_SOURCE_DIR}/ap ${AP_VENDOR}/json/include ${AP_VENDOR}/asio/include
            ${CMAKE_SOURCE_DIR}/vendor/utf8proc)
        target_compile_definitions(custom_package PRIVATE
            CTR_NATIVE CTR_CUSTOM_TRACKS CTR_CUSTOM_PACKAGES CTR_TRACK_IDENTITY_LIVE UTF8PROC_STATIC ASIO_STANDALONE
            ${AP_ASIO_SKIP_RFC2818} CTR_NATIVE_VERSION=\"${CTR_NATIVE_VERSION}\")
        if(WIN32)
            target_compile_definitions(custom_package PRIVATE _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
        endif()
        target_compile_options(custom_package PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions;-frtti>)
        target_link_libraries(custom_package PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
        target_compile_definitions(ctr_native PRIVATE CTR_CUSTOM_PACKAGES CTR_XDELTA_IMPORT)
        target_link_libraries(ctr_native custom_package)
        if(WIN32)
            target_link_libraries(ctr_native winhttp ws2_32 crypt32)
        endif()
        target_link_options(ctr_native PRIVATE -static-libstdc++)
    endif()
    if(CTR_BOX_AUTHORING)
        target_compile_definitions(ctr_native PRIVATE CTR_BOX_AUTHORING)
    endif()
    if(CTR_AI_LAP_RECORDER)
        target_compile_definitions(ctr_native PRIVATE CTR_AI_LAP_RECORDER)
    endif()
    if(CTR_AUTHORING_CLIENT)
        # Own exe name, so it can never replace a player's client by accident.
        target_compile_definitions(ctr_native PRIVATE CTR_AUTHORING_CLIENT)
        set_target_properties(ctr_native PROPERTIES OUTPUT_NAME "ctr_native_authoring")
    endif()
endif()

# Archipelago mod build: enable the AP code path and emit a distinct binary
# so the clean and mod exes never clobber each other.
if(CTR_AP)
    target_compile_definitions(ctr_native PRIVATE CTR_AP)
    if(CTR_AP_CHARACTER_LOOKS)
        target_compile_definitions(ctr_native PRIVATE CTR_AP_CHARACTER_LOOKS=1)
    endif()
    if(CTR_AP_AUTHORING)
        target_compile_definitions(ctr_native PRIVATE CTR_AP_AUTHORING CTR_BOX_AUTHORING)
        # The separate box authoring download gets its own exe name, so it can
        # never replace a player's ctr_native_ap(.exe) by accident.
        set_target_properties(ctr_native PROPERTIES OUTPUT_NAME "ctr_native_ap_authoring")
    else()
        set_target_properties(ctr_native PROPERTIES OUTPUT_NAME "ctr_native_ap")
    endif()

    # The shipped Windows player has Explorer VERSIONINFO from the same header
    # used by the client. RC is enabled only for this Windows executable.
    if(WIN32 AND NOT CTR_AP_AUTHORING)
        enable_language(RC)
        set(_ap_version_header "${CMAKE_SOURCE_DIR}/ap/ap_version.h")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ap_version_header}")
        file(READ "${_ap_version_header}" _ap_version_header_text)
        string(REGEX MATCH "#define CTR_AP_VERSION \"([^\"]+)\"" _ap_version_match "${_ap_version_header_text}")
        if(NOT _ap_version_match)
            message(FATAL_ERROR "Could not read CTR_AP_VERSION from ap/ap_version.h")
        endif()
        set(CTR_AP_FILE_VERSION_STRING "${CMAKE_MATCH_1}")
        string(REGEX MATCH "#define CTR_AP_COMPAT_VERSION \"([^\"]+)\"" _ap_compat_match "${_ap_version_header_text}")
        if(NOT _ap_compat_match)
            message(FATAL_ERROR "Could not read CTR_AP_COMPAT_VERSION from ap/ap_version.h")
        endif()
        set(_ap_compat_version "${CMAKE_MATCH_1}")
        string(REGEX MATCH "^v?([0-9]+)\\.([0-9]+)\\.([0-9]+)$" _ap_numeric_match "${_ap_compat_version}")
        if(NOT _ap_numeric_match)
            message(FATAL_ERROR "CTR_AP_COMPAT_VERSION must be vMAJOR.MINOR.PATCH for Windows VERSIONINFO")
        endif()
        set(CTR_AP_FILE_VERSION_NUMERIC "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
        configure_file("${CMAKE_SOURCE_DIR}/cmake/ctr_native_ap_version.rc.in"
            "${CMAKE_CURRENT_BINARY_DIR}/ctr_native_ap_version.rc" @ONLY)
        target_sources(ctr_native PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ctr_native_ap_version.rc")
    endif()

    # Archipelago networking (apclientpp). Compiled as an isolated C++17 static
    # library so the unity C build stays C; the only scope where exceptions /
    # RTTI / -mbig-obj live. wss:// (TLS) + permessage-deflate compression are
    # enabled: the transport is chosen from the URI scheme at runtime, so plain
    # ws:// (e.g. ws://127.0.0.1) keeps working with no behaviour change.
    set(AP_VENDOR ${CMAKE_SOURCE_DIR}/ap/vendor)

    # Reproducible-build gate (issue #78): refuse to configure a vendor tree that
    # does not match ap/vendor/versions.lock, and generate ap_vendor_versions.h.
    # Runs before ap_net is defined so a mismatched dep fails fast, not mid-compile.
    include(${CMAKE_SOURCE_DIR}/cmake/APVendorCheck.cmake)

    # TLS + compression backends. Static archives are preferred to match the
    # -static-libstdc++ / -static-libgcc posture of the shipped exe. macOS
    # ships zlib as a system library (no static archive in its SDK) and links
    # it like the rest of the system; OpenSSL it does not ship.
    set(OPENSSL_USE_STATIC_LIBS TRUE)
    if(NOT APPLE)
        set(ZLIB_USE_STATIC_LIBS TRUE)
    endif()
    find_package(OpenSSL REQUIRED)
    if(WIN32 AND TARGET OpenSSL::Crypto)
        # OpenSSL 4's static libcrypto draws its random numbers from BCryptGenRandom:
        # on the crypto target, bcrypt always links after it
        set_property(TARGET OpenSSL::Crypto APPEND PROPERTY INTERFACE_LINK_LIBRARIES bcrypt)
    endif()
    find_package(ZLIB REQUIRED)

    add_library(ap_net STATIC ap/ap_net.cpp ap/ap_seedcfg.cpp ap/ap_crash_terminate.cpp
        ap/ap_file_writer.cpp ap/ap_discord_ipc.cpp)
    # Signed in-game updater (issue #301). The box authoring download does not
    # update itself, and its archive is not in the signed manifest.
    if(NOT CTR_AP_AUTHORING)
        target_sources(ap_net PRIVATE ap/ap_update_core.cpp ap/ap_update_net.cpp)
    endif()
    # #89 solo mode: bundled runtime jobs and the private solo server. It uses
    # SDL3's process API, so the library sees SDL's headers.
    target_sources(ap_net PRIVATE ap/ap_solo.cpp ap/ap_save_room.cpp)
    target_link_libraries(ap_net PRIVATE SDL3::SDL3)
    if(CTR_AP_LAP_UPLOAD)
        target_sources(ap_net PRIVATE ap/ap_lap_upload.cpp ap/ap_lap_upload_http.cpp ap/ap_contribute.cpp
                                      ap/ap_logic_evidence.cpp)
        target_compile_definitions(ctr_native PRIVATE CTR_AP_LAP_UPLOAD)
    endif()
    if(CTR_CUSTOM_TRACKS)
        target_sources(ap_net PRIVATE ap/ap_custom_track_download.cpp ap/ap_track_registry.cpp ap/ap_track_consent.cpp)
        target_compile_definitions(ap_net PRIVATE CTR_CUSTOM_TRACKS)
    endif()
    set_target_properties(ap_net PROPERTIES
        LINKER_LANGUAGE CXX CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_include_directories(ap_net PRIVATE
        ${AP_VENDOR}/apclientpp
        ${AP_VENDOR}/wswrap/include
        ${AP_VENDOR}/websocketpp
        ${AP_VENDOR}/asio/include
        ${AP_VENDOR}/json/include
        ${CMAKE_SOURCE_DIR}/ap)
    find_package(Threads REQUIRED)
    target_link_libraries(ap_net PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
    target_compile_definitions(ap_net PRIVATE
        CTR_NATIVE
        CTR_AP
        AP_NO_SCHEMA
        ASIO_STANDALONE ${AP_ASIO_SKIP_RFC2818} _WEBSOCKETPP_CPP11_THREAD_=1 _WEBSOCKETPP_CPP11_STL_=1)
    # wss:// TLS + permessage-deflate stay enabled on every target (release
    # requirement); the Windows networking headers only apply to the mingw target.
    if(WIN32)
        target_compile_definitions(ap_net PRIVATE _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
    endif()
    # The box authoring download refuses to dial a room (ap_net_init).
    if(CTR_AP_AUTHORING)
        target_compile_definitions(ap_net PRIVATE CTR_AP_AUTHORING)
    endif()

    # Custom-track packages in an AP build (CTR_CUSTOM_PACKAGES follows
    # CTR_CUSTOM_TRACKS, see the options above): the player client's Mods menu
    # and the box authoring download.
    if(CTR_CUSTOM_PACKAGES)
        include(${CMAKE_SOURCE_DIR}/cmake/CustomPackageDeps.cmake)
        add_library(custom_package STATIC ${CTR_CUSTOM_PACKAGE_SOURCES})
        set_target_properties(custom_package PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
        target_include_directories(custom_package PRIVATE ${CMAKE_SOURCE_DIR}/include
            ${AP_VENDOR}/json/include ${CMAKE_SOURCE_DIR}/vendor/utf8proc)
        target_compile_definitions(custom_package PRIVATE
            CTR_NATIVE CTR_CUSTOM_TRACKS CTR_CUSTOM_PACKAGES CTR_TRACK_IDENTITY_LIVE UTF8PROC_STATIC
            $<$<BOOL:${CTR_AP_AUTHORING}>:CTR_AP_AUTHORING>)
        target_compile_options(custom_package PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions;-frtti>)
        target_link_libraries(custom_package PUBLIC Threads::Threads)
        # The xdelta importer (decision 35, 2026-10-28) rides in the package
        # library, so the player and authoring clients build it the same way.
        target_compile_definitions(ctr_native PRIVATE CTR_CUSTOM_PACKAGES CTR_XDELTA_IMPORT)
        target_compile_definitions(ap_net PRIVATE CTR_CUSTOM_PACKAGES)
        target_include_directories(ap_net PRIVATE ${CMAKE_SOURCE_DIR}/include)
        target_link_libraries(ap_net PUBLIC custom_package)
        target_link_libraries(ctr_native custom_package)
    endif()
    if(CTR_CUSTOM_TRACKS)
        target_compile_definitions(ctr_native PRIVATE CTR_XDELTA_IMPORT)
    endif()
    target_compile_options(ap_net PRIVATE -O1 -fexceptions -frtti)
    # -Wa,-mbig-obj is a COFF-only assembler flag (mingw); ELF has no such limit.
    if(WIN32)
        target_compile_options(ap_net PRIVATE -Wa,-mbig-obj)
    endif()

    # A C target linking a C++ archive: CMake promotes the link to C++ (g++),
    # pulling in libstdc++. Keep it static to match the -static exe.
    # Winsock (ws2_32) + crypt32 (the Windows system-CA lookup wswrap does on
    # wss:// connections) are Windows-only; standalone-asio needs pthread on Linux
    # (Linux CA validation comes from the static OpenSSL linked into ap_net --
    # note that static OpenSSL also bakes in the BUILD host's OPENSSLDIR, which
    # is why ap_net.cpp resolves the CA store itself before connecting, #170).
    target_link_libraries(ctr_native ap_net)
    if(WIN32)
        target_link_libraries(ctr_native ws2_32 crypt32)
        # WinHTTP: the custom-track downloader and the signed updater (#301).
        if(CTR_CUSTOM_TRACKS OR CTR_AP_LAP_UPLOAD OR NOT CTR_AP_AUTHORING)
            target_link_libraries(ctr_native winhttp)
        endif()
    else()
        target_link_libraries(ctr_native Threads::Threads)
    endif()
    target_link_options(ctr_native PRIVATE -static-libstdc++)
endif()
# Package builds already use OpenSSL for downloads. Keep the accelerator
# inside the package library so the unity translation unit stays independent
# of OpenSSL headers and bare custom-track builds retain the portable digest.
if(TARGET custom_package)
    target_compile_definitions(custom_package PRIVATE CTR_PACKAGE_OPENSSL_SHA256)
    target_compile_definitions(ctr_native PRIVATE CTR_PACKAGE_OPENSSL_SHA256)
    target_link_libraries(custom_package PRIVATE OpenSSL::Crypto)
endif()
# OpenSSL 4's static random provider calls BCryptGenRandom. Keep the system
# import library after Crypto for both AP and standalone authoring builds.
if(WIN32 AND TARGET OpenSSL::Crypto)
    set_property(TARGET OpenSSL::Crypto APPEND PROPERTY INTERFACE_LINK_LIBRARIES bcrypt)
endif()
if(CTR_NATIVE_MSVC_FRONTEND)
    target_compile_options(ctr_native PRIVATE
        /W4 #TODO(aalhendi): fix warnings
        /bigobj
        /arch:SSE2
        /wd4152
        /wd4244
        /wd4245
        /wd4310
        /wd5287
    )
else()
    # Every build rounds floats the same way: 32-bit x86
    # does its float math in SSE registers like x86_64 (the x87 FPU keeps
    # wider intermediates), and no compiler fuses a multiply and an add.
    target_compile_options(ctr_native PRIVATE -ffp-contract=off)
    if(NOT CTR_64BIT)
        target_compile_options(ctr_native PRIVATE -msse2 -mfpmath=sse)
    else()
        # A pointer kept in a 32-bit integer loses its top half, and a 64-bit
        # value passed to a 32-bit format shifts every later argument
        # (docs/64BIT.md). Only argument mismatches are errors: the format
        # checks that do not depend on pointer size (buffer length guesses,
        # retail's non-literal formats) stay warnings.
        target_compile_options(ctr_native PRIVATE $<$<COMPILE_LANGUAGE:C>:-Werror=pointer-to-int-cast -Werror=int-to-pointer-cast -Werror=format -Wno-error=format-truncation -Wno-error=format-overflow -Wno-error=format-security>)
    endif()
    target_compile_options(ctr_native PRIVATE
        -Wenum-conversion
        -Wenum-compare
        -Wswitch-enum
        -Wformat
        -Wparentheses
        -O2
        # Symbols in every build: crash reports are resolved with addr2line against the shipped exe.
        -g
    )

    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(ctr_native PRIVATE -Wall -Wextra -Wstrict-aliasing=2)
        ctr_native_add_label_warning_if_supported(ctr_native -Wfree-labels CTR_HAS_WFREE_LABELS)
    elseif(CMAKE_C_COMPILER_ID MATCHES "Clang")
        ctr_native_add_label_warning_if_supported(ctr_native -Wc23-extensions CTR_HAS_WC23_EXTENSIONS)
    endif()
endif()
target_link_libraries(ctr_native SDL3::SDL3)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_options(ctr_native PRIVATE -static-libgcc)
endif()
if(MINGW)
    target_link_options(ctr_native PRIVATE -static)
endif()
# Load the game at the same address every launch. Savestates and replays hold
# raw host pointers into the game's static memory (the MEMPACK arena, sdata,
# the primitive arenas, audio and GPU state, callbacks) and restore them by
# copying (platform/native_checkpoint.c), so they need every launch of a
# build to put that memory at the same addresses, as replays also require. MinGW turned ASLR on by default; modern GCC on Linux builds PIE.
# CTR_FIXED_BASE=OFF keeps the toolchain's position-independent default: a
# state then loads only in the launch that made it. macOS on arm64 has no
# other choice, and a 64-bit Linux PIE run places every static above 4 GB as
# macOS does (docs/64BIT.md, Checking).
option(CTR_FIXED_BASE "Load the game at the same address every launch" ON)
if(CTR_FIXED_BASE)
    if(MINGW)
        target_link_options(ctr_native PRIVATE -Wl,--disable-dynamicbase)
    elseif(UNIX AND NOT APPLE)
        target_link_options(ctr_native PRIVATE -no-pie)
    endif()
endif()

# macOS: the executable of the app bundle, which installs the game folder the
# bundle carries and starts the game there (docs/MACOS.md). Each variant is its
# own app with its own game folder, so a box authoring or authoring client app
# never installs over a player's game; tools/ci/package-client.py names the
# bundles the same way and checks the launcher carries the name.
if(APPLE)
    if(CTR_AP AND CTR_AP_AUTHORING)
        set(CTR_MACOS_APP_NAME "CTR Decrypted Box Authoring")
    elseif(CTR_AP)
        set(CTR_MACOS_APP_NAME "CTR Decrypted")
    elseif(CTR_AUTHORING_CLIENT)
        set(CTR_MACOS_APP_NAME "CTR Decrypted Authoring Client")
    else()
        set(CTR_MACOS_APP_NAME "CTR Decrypted Vanilla")
    endif()
    add_executable(ctr_macos_launcher platform/macos/ctr_launcher.c platform/native_mac_install.c platform/native_build_id.c)
    target_include_directories(ctr_macos_launcher PRIVATE include)
    target_compile_definitions(ctr_macos_launcher PRIVATE CTR_LAUNCHER_GAME="$<TARGET_FILE_NAME:ctr_native>"
        CTR_LAUNCHER_FOLDER="${CTR_MACOS_APP_NAME}")
    target_link_libraries(ctr_macos_launcher PRIVATE "-framework CoreFoundation")
endif()

# Release hygiene: split debug info into a sidecar so the binary that goes
# through the gate is byte-identical to what players download. Linux: a .debug
# file named by the executable's debuglink. macOS: a .dSYM bundle, tied to the
# executable by its UUID; stripping rewrites the executable, so it is signed
# again (ad hoc, as the linker signed it: arm64 macOS runs no unsigned code).
option(CTR_SPLIT_DEBUG "Strip the binary, keeping symbols in a sidecar" ON)
if(APPLE AND CTR_SPLIT_DEBUG)
    add_custom_command(TARGET ctr_native POST_BUILD
        COMMAND dsymutil "$<TARGET_FILE:ctr_native>" -o "$<TARGET_FILE:ctr_native>.dSYM"
        COMMAND strip -S "$<TARGET_FILE:ctr_native>"
        COMMAND codesign --force --sign - "$<TARGET_FILE:ctr_native>"
        COMMENT "Split debug info -> $<TARGET_FILE_NAME:ctr_native>.dSYM")
endif()
if(UNIX AND NOT APPLE)
    set(CTR_STRIP_FLAG "--strip-all" CACHE STRING
        "objcopy strip flavour: --strip-all or --strip-debug (see issue #92 acceptance test)")
    if(CTR_SPLIT_DEBUG)
        add_custom_command(TARGET ctr_native POST_BUILD
            COMMAND ${CMAKE_OBJCOPY} --only-keep-debug "$<TARGET_FILE:ctr_native>" "$<TARGET_FILE:ctr_native>.debug"
            COMMAND ${CMAKE_OBJCOPY} ${CTR_STRIP_FLAG} "$<TARGET_FILE:ctr_native>"
            COMMAND ${CMAKE_OBJCOPY} --add-gnu-debuglink="$<TARGET_FILE:ctr_native>.debug" "$<TARGET_FILE:ctr_native>"
            COMMENT "Split debug info -> $<TARGET_FILE_NAME:ctr_native>.debug")
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(ctr_ai_racers_test tools/test-ai-racers.c)
    target_include_directories(ctr_ai_racers_test PRIVATE include)
    add_test(NAME ctr_ai_racers COMMAND ctr_ai_racers_test)
    add_test(NAME ctr_native_version COMMAND $<TARGET_FILE:ctr_native> --version)
    set_tests_properties(ctr_native_version PROPERTIES PASS_REGULAR_EXPRESSION "^CTR Native ")

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(
        NAME ctr_match_unit
        COMMAND ${Python3_EXECUTABLE} -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tools/matching
            -p test_*.py
    )

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(ctr_particle_renderer_smoke
            tests/particle_renderer_smoke.c
            platform/native_gpu_links.c
            platform/native_psx_space.c
            platform/native_pgxp.c
            platform/native_pgxp_view.c
            tests/pgxp_test_config.c
        )
        set_target_properties(ctr_particle_renderer_smoke PROPERTIES
            C_STANDARD 17
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        target_include_directories(ctr_particle_renderer_smoke PRIVATE ${CMAKE_SOURCE_DIR}/include)
        target_compile_definitions(ctr_particle_renderer_smoke PRIVATE CTR_NATIVE)
        target_compile_options(ctr_particle_renderer_smoke PRIVATE
            -O2 -Wall -Wextra -ffunction-sections -fdata-sections
        )
        target_link_options(ctr_particle_renderer_smoke PRIVATE -Wl,--gc-sections)
        # The renderer hands its precise positions to the PGXP module.
        target_link_libraries(ctr_particle_renderer_smoke PRIVATE m)
        add_test(NAME ctr_particle_renderer_smoke COMMAND $<TARGET_FILE:ctr_particle_renderer_smoke>)

        add_executable(ctr_gte_gpl_shift_regression
            tests/gte_gpl_shift_regression.c
            platform/native_gte_core.c
            platform/native_pgxp.c
            platform/native_pgxp_view.c
            tests/pgxp_test_config.c
        )
        set_target_properties(ctr_gte_gpl_shift_regression PROPERTIES
            C_STANDARD 17
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        target_include_directories(ctr_gte_gpl_shift_regression PRIVATE ${CMAKE_SOURCE_DIR}/include)
        target_compile_definitions(ctr_gte_gpl_shift_regression PRIVATE CTR_NATIVE)
        target_compile_options(ctr_gte_gpl_shift_regression PRIVATE
            -O2 -Wall -Wextra -fsanitize=undefined -fno-sanitize-recover=all
        )
        target_link_options(ctr_gte_gpl_shift_regression PRIVATE -fsanitize=undefined -fno-sanitize-recover=all)
        # The GTE core calls the PGXP module, whose precise path uses libm.
        target_link_libraries(ctr_gte_gpl_shift_regression PRIVATE m)
        add_test(NAME ctr_gte_gpl_shift_regression COMMAND $<TARGET_FILE:ctr_gte_gpl_shift_regression>)
    endif()
endif()
