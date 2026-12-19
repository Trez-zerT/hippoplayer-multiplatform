# HippoPlayer for Linux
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
project(HippoPlayer VERSION 0.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Multimedia Network Concurrent)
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
set(SYSTEM_ZLIB ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/furnace EXCLUDE_FROM_ALL)
find_path(MPT_INCLUDE libopenmpt/libopenmpt.hpp REQUIRED)
find_library(MPT openmpt REQUIRED)
find_path(GME_INCLUDE gme/gme.h REQUIRED)
find_library(GME gme REQUIRED)
add_executable(hippo WIN32 MACOSX_BUNDLE main.cpp audio.cpp modland.cpp furnace_backend.cpp streaminfo.cpp)
target_include_directories(hippo PRIVATE ${MPT_INCLUDE} ${GME_INCLUDE}
    ${FURNACE_DIR}/src ${FURNACE_DIR}/src/engine ${FURNACE_DIR}/src/audio)
target_link_libraries(hippo PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::Network Qt6::Concurrent
    LibArchive::LibArchive ZLIB::ZLIB furnace_engine ${MPT} ${GME})
find_path(SID_INCLUDE sidplayfp/builders/residfp.h)
find_library(SID sidplayfp)
if(SID AND SID_INCLUDE)
    target_include_directories(hippo PRIVATE ${SID_INCLUDE})
    target_link_libraries(hippo PRIVATE ${SID})
    target_compile_definitions(hippo PRIVATE WITH_SID)
endif()
add_custom_command(TARGET hippo POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/Topaz_a1200_v1.0.raw
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/hippo.png
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/hippo-blue.png $<TARGET_FILE_DIR:hippo>)
install(TARGETS hippo RUNTIME DESTINATION bin BUNDLE DESTINATION .)
install(FILES assets/hippo.png assets/hippo-blue.png assets/Topaz_a1200_v1.0.raw DESTINATION bin)
install(FILES COPYING NOTICE.md assets/LICENSE.md assets/Topaz-README.txt assets/GPL-2.0.txt
        assets/Font-exception-2.0.txt third_party/furnace/LICENSE third_party/furnace/LICENSE.GPLv2
        third_party/furnace/LICENSE.GPLv3 DESTINATION share/licenses/hippo)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_sources(hippo PRIVATE media.h)
    target_link_libraries(hippo PRIVATE Qt6::DBus)
    target_compile_definitions(hippo PRIVATE WITH_MPRIS)
    set_property(TARGET hippo PROPERTY AUTOMOC ON)
    configure_file(hippoplayer.desktop.in hippoplayer.desktop @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/hippoplayer.desktop DESTINATION share/applications)
endif()
