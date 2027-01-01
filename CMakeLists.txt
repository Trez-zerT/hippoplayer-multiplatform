# HippoPlayer
# Copyright (C) 2026 HippoPlayer contributors
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License along
# with this program; if not, write to the Free Software Foundation, Inc.,
# 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
#
# Portions adapted from HippoPlayer by Kari-Pekka Koljonen remain under
# the MIT notice in assets/LICENSE.md.
cmake_minimum_required(VERSION 3.21)
project(HippoPlayer VERSION 1.2.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(HIPPO_VERSION ${PROJECT_VERSION})
set(HIPPO_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(HIPPO_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(HIPPO_VERSION_PATCH ${PROJECT_VERSION_PATCH})
if("${HIPPO_VERSION_PATCH}" STREQUAL "")
    # project(... VERSION 1.0) leaves the patch component empty; Windows
    # FILEVERSION still needs a numeric fourth field.
    set(HIPPO_VERSION_PATCH 0)
endif()

if(APPLE)
    # The release DMGs are built with a macOS 14.0 deployment target (both
    # packaging/macos/build-deps.sh and the Info.plist use 14.0).
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version" FORCE)
    endif()
endif()
if(WIN32)
    enable_language(RC)
endif()
if(APPLE)
    enable_language(OBJCXX)
endif()

# Older Qt Multimedia FFmpeg backends can stop demuxing M4A files on the cover-art packet.
find_package(Qt6 6.10 REQUIRED COMPONENTS Widgets Multimedia Network Concurrent OpenGL)
find_package(LibArchive REQUIRED)
find_package(ZLIB REQUIRED)

# Furnace's headless chiptune engine plays DefleMask DMF and FamiTracker FTM.
# The source is a git submodule; this small patch exposes its engine as a
# static library for embedding.
set(FURNACE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/furnace)
if(NOT EXISTS ${FURNACE_DIR}/CMakeLists.txt)
    message(FATAL_ERROR "Furnace submodule missing. Run: git submodule update --init --depth 1 third_party/furnace && git -C third_party/furnace submodule update --init --depth 1 extern/fmt extern/adpcm")
endif()
file(READ ${FURNACE_DIR}/CMakeLists.txt FURNACE_CMAKE_TEXT)
if(NOT FURNACE_CMAKE_TEXT MATCHES "BUILD_ENGINE_LIB")
    find_package(Git REQUIRED)
    execute_process(COMMAND ${GIT_EXECUTABLE} -C ${FURNACE_DIR} apply
                            ${CMAKE_CURRENT_SOURCE_DIR}/third_party/patches/furnace-engine-lib.patch
                    RESULT_VARIABLE FURNACE_PATCH_RESULT)
    if(NOT FURNACE_PATCH_RESULT EQUAL 0)
        message(FATAL_ERROR "Could not apply the Furnace embedding patch")
    endif()
endif()
foreach(option_name BUILD_GUI USE_SDL2 USE_RTMIDI WITH_PORTAUDIO USE_SNDFILE WITH_JACK
                     USE_BACKWARD WITH_LOCALE WITH_JSON WITH_OGG WITH_MPEG WITH_ASIO
                     WITH_DEMOS WITH_INSTRUMENTS WITH_WAVETABLES WARNINGS_ARE_ERRORS)
    set(${option_name} OFF CACHE BOOL "" FORCE)
endforeach()
set(BUILD_ENGINE_LIB ON CACHE BOOL "" FORCE)
# Keep Furnace's vendored zlib. The system-zlib option requires pkg-config to
# find zlib.pc, which is not available by default on every Windows/macOS build.
set(SYSTEM_ZLIB OFF CACHE BOOL "" FORCE)
# The submodule runs project(furnace); HIPPO_VERSION above stays authoritative
# for our bundle and release metadata.
add_subdirectory(third_party/furnace EXCLUDE_FROM_ALL)
find_path(MPT_INCLUDE libopenmpt/libopenmpt.hpp REQUIRED)
find_library(MPT openmpt REQUIRED)
find_path(GME_INCLUDE gme/gme.h REQUIRED)
find_library(GME gme REQUIRED)

set(HIPPO_SOURCES main.cpp audio.cpp metadata.cpp modland.cpp furnace_backend.cpp streaminfo.cpp scrobbler.cpp ytdlp.cpp updater.cpp)
add_executable(hippo WIN32 MACOSX_BUNDLE ${HIPPO_SOURCES})
target_include_directories(hippo PRIVATE ${MPT_INCLUDE} ${GME_INCLUDE}
    ${FURNACE_DIR}/src ${FURNACE_DIR}/src/engine ${FURNACE_DIR}/src/audio)
target_link_libraries(hippo PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::Network Qt6::Concurrent
    LibArchive::LibArchive ZLIB::ZLIB furnace_engine ${MPT} ${GME})
target_compile_definitions(hippo PRIVATE HIPPO_VERSION="${HIPPO_VERSION}")

find_path(SID_INCLUDE sidplayfp/builders/residfp.h)
find_library(SID sidplayfp)
if(SID AND SID_INCLUDE)
    target_include_directories(hippo PRIVATE ${SID_INCLUDE})
    target_link_libraries(hippo PRIVATE ${SID})
    target_compile_definitions(hippo PRIVATE WITH_SID)
endif()

find_path(PROJECTM4_INCLUDE projectM-4/core.h REQUIRED)
find_library(PROJECTM4 projectM-4 REQUIRED)
target_include_directories(hippo PRIVATE ${PROJECTM4_INCLUDE})
target_link_libraries(hippo PRIVATE Qt6::OpenGL ${PROJECTM4} ${CMAKE_DL_LIBS})
if(WIN32)
    target_sources(hippo PRIVATE projectm_glew.cpp)
    target_link_libraries(hippo PRIVATE shell32)
    set(GLEW_USE_STATIC_LIBS OFF)
    find_package(GLEW REQUIRED)
    target_include_directories(hippo PRIVATE ${GLEW_INCLUDE_DIRS})
    if(TARGET GLEW::GLEW)
        target_link_libraries(hippo PRIVATE GLEW::GLEW)
    elseif(TARGET GLEW::glew)
        target_link_libraries(hippo PRIVATE GLEW::glew)
    else()
        target_link_libraries(hippo PRIVATE ${GLEW_LIBRARIES})
    endif()
endif()
target_compile_definitions(hippo PRIVATE WITH_PROJECTM)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Keep only reachable functions and data from the embedded tracker engine.
    foreach(target hippo furnace_engine)
        target_compile_options(${target} PRIVATE
            "$<$<CONFIG:Release>:-ffunction-sections;-fdata-sections>")
    endforeach()
    target_link_options(hippo PRIVATE "$<$<CONFIG:Release>:-Wl,--gc-sections>")
endif()
set(HIPPO_LIBKSS_SOURCE "" CACHE PATH "Optional recursive libkss checkout for MSX playback")
if(HIPPO_LIBKSS_SOURCE)
    add_subdirectory("${HIPPO_LIBKSS_SOURCE}" libkss EXCLUDE_FROM_ALL)
    # kmz80 uses pre-C23 unspecified-argument callback declarations.
    set_target_properties(kss kmz80 PROPERTIES C_STANDARD 17)
    # Furnace embeds a different emu2413 revision. Keep both ABIs isolated.
    foreach(fn calc calcStereo copyPatch delete dumpToPatch forceRefresh getDefaultPatch
               load_state new patchToDump RateConv_delete RateConv_getData RateConv_new
               RateConv_putData RateConv_reset reset resetPatch save_state setChipType
               setMask setPan setPanFine setPatch setQuality setRate toggleMask writeIO writeReg)
        target_compile_definitions(emu2413 PUBLIC OPLL_${fn}=KSS_OPLL_${fn})
    endforeach()
    target_include_directories(hippo PRIVATE "${HIPPO_LIBKSS_SOURCE}/src" "${HIPPO_LIBKSS_SOURCE}/modules")
    target_link_libraries(hippo PRIVATE kss)
    target_compile_definitions(hippo PRIVATE WITH_LIBKSS)
    set(HIPPO_FST_DRIVER "" CACHE FILEPATH "Local FAC Soundtracker 2.0 V1.0 FST2.BIN (not bundled)")
    if(HIPPO_FST_DRIVER)
        file(SHA256 "${HIPPO_FST_DRIVER}" fst_digest)
        if(NOT fst_digest STREQUAL "383fb7732a245ff15a6187f41084c525229954a7af8f49c3a0c90c2d334767c8")
            message(FATAL_ERROR "Unsupported FST2.BIN revision")
        endif()
        target_compile_definitions(hippo PRIVATE HIPPO_FST_DRIVER="${HIPPO_FST_DRIVER}")
    endif()
endif()
set(HIPPO_ADLMIDI_SOURCE "" CACHE PATH "Optional libADLMIDI checkout for DMX MUS")
if(HIPPO_ADLMIDI_SOURCE)
    set(libADLMIDI_STATIC ON)
    set(libADLMIDI_SHARED OFF)
    add_subdirectory("${HIPPO_ADLMIDI_SOURCE}" adlmidi EXCLUDE_FROM_ALL)
    target_link_libraries(hippo PRIVATE ADLMIDI_static)
    target_compile_definitions(hippo PRIVATE WITH_ADLMIDI)
endif()
option(HIPPO_PROJECTM_SMOKE "Include the packaged projectM graphics check" OFF)
if(HIPPO_PROJECTM_SMOKE)
    target_compile_definitions(hippo PRIVATE HIPPO_PROJECTM_SMOKE)
endif()

set(HIPPO_PROJECTM_PRESETS "${CMAKE_CURRENT_BINARY_DIR}/projectm-data" CACHE PATH
    "Directory containing the bundled projectM presets/ tree")
if(NOT EXISTS "${HIPPO_PROJECTM_PRESETS}/presets")
    message(FATAL_ERROR "projectM presets not found at ${HIPPO_PROJECTM_PRESETS}/presets. Run packaging/projectm/fetch-presets.sh first (or set HIPPO_PROJECTM_PRESETS).")
endif()

set(HIPPO_RUNTIME_FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/Topaz_a1200_v1.0.raw
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/hippo.png
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/hippo-blue.png)
set(HIPPO_LICENSE_FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/COPYING
    ${CMAKE_CURRENT_SOURCE_DIR}/NOTICE.md
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/LICENSE.md
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/Topaz-README.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/GPL-2.0.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/Font-exception-2.0.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/projectM-LICENSE.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/projectM-COPYING.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/furnace/LICENSE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/furnace/LICENSE.GPLv2
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/furnace/LICENSE.GPLv3)

if(APPLE)
    set_target_properties(hippo PROPERTIES
        OUTPUT_NAME "HippoPlayer"
        MACOSX_BUNDLE_BUNDLE_NAME "HippoPlayer"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.hippoplayer.hippoplayer"
        MACOSX_BUNDLE_BUNDLE_VERSION "${HIPPO_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${HIPPO_VERSION}"
        MACOSX_BUNDLE_INFO_STRING "Desktop recreation of the Amiga HippoPlayer"
        MACOSX_BUNDLE_COPYRIGHT "GPL-2.0-or-later"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in")
    # Qt expects assets next to the executable on Linux/Windows. Inside a macOS
    # bundle they live in Contents/Resources instead.
    add_custom_command(TARGET hippo POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_BUNDLE_CONTENT_DIR:hippo>/Resources/licenses"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${HIPPO_RUNTIME_FILES}
                ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/HippoPlayer.icns
                "$<TARGET_BUNDLE_CONTENT_DIR:hippo>/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${HIPPO_LICENSE_FILES}
                "$<TARGET_BUNDLE_CONTENT_DIR:hippo>/Resources/licenses"
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_BUNDLE_CONTENT_DIR:hippo>/Resources/visualizers/projectm/presets"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${HIPPO_PROJECTM_PRESETS}/presets"
                "$<TARGET_BUNDLE_CONTENT_DIR:hippo>/Resources/visualizers/projectm/presets")
    target_sources(hippo PRIVATE macos_window.mm)
    find_library(APPKIT_FRAMEWORK AppKit REQUIRED)
    target_link_libraries(hippo PRIVATE ${APPKIT_FRAMEWORK})
    target_compile_definitions(hippo PRIVATE HIPPO_BUNDLE_RESOURCES)
else()
    if(WIN32)
        set(HIPPO_OUTPUT_NAME "HippoPlayer")
        set(HIPPO_RUNTIME_DESTINATION ".")
        set(HIPPO_LICENSE_DESTINATION "licenses")
        set(HIPPO_PRESET_DESTINATION "visualizers/projectm")
        # Keep the icon beside the generated resource file so windres sees a
        # simple relative path instead of a drive-letter absolute path.
        configure_file(packaging/windows/hippo.ico
                       ${CMAKE_CURRENT_BINARY_DIR}/hippo.ico COPYONLY)
        set(HIPPO_RC_ICON "hippo.ico")
        configure_file(packaging/windows/hippo.rc.in
                       ${CMAKE_CURRENT_BINARY_DIR}/hippo.rc @ONLY)
        target_sources(hippo PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/hippo.rc)
    else()
        include(GNUInstallDirs)
        set(HIPPO_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
        set(HIPPO_LICENSE_DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/hippo)
        set(HIPPO_PRESET_DESTINATION ${CMAKE_INSTALL_DATADIR}/hippoplayer/visualizers/projectm)
    endif()
    if(WIN32)
        set_target_properties(hippo PROPERTIES OUTPUT_NAME "${HIPPO_OUTPUT_NAME}")
    endif()
    add_custom_command(TARGET hippo POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${HIPPO_RUNTIME_FILES} "$<TARGET_FILE_DIR:hippo>")
    add_custom_command(TARGET hippo POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:hippo>/visualizers/projectm/presets"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${HIPPO_PROJECTM_PRESETS}/presets"
                "$<TARGET_FILE_DIR:hippo>/visualizers/projectm/presets")
    install(TARGETS hippo RUNTIME DESTINATION ${HIPPO_RUNTIME_DESTINATION})
    install(FILES ${HIPPO_RUNTIME_FILES} DESTINATION ${HIPPO_RUNTIME_DESTINATION})
    install(FILES ${HIPPO_LICENSE_FILES} DESTINATION ${HIPPO_LICENSE_DESTINATION})
    install(DIRECTORY "${HIPPO_PROJECTM_PRESETS}/presets/"
            DESTINATION "${HIPPO_PRESET_DESTINATION}/presets")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_sources(hippo PRIVATE media.h)
    target_link_libraries(hippo PRIVATE Qt6::DBus)
    target_compile_definitions(hippo PRIVATE WITH_MPRIS)
    set_property(TARGET hippo PROPERTY AUTOMOC ON)
    configure_file(hippoplayer.desktop.in hippoplayer.desktop @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/hippoplayer.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/assets/hippoplayer.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
            RENAME hippoplayer.png)
endif()
