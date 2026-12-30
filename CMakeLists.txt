cmake_minimum_required(VERSION 3.22)

# In a parent project, register functions only. Never initialize the SDK,
# change board settings, create an executable or set output directories here.
if (NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    include(cmake/LauncherTargets.cmake)
    return()
endif()

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 13_3_Rel1)
set(picotoolVersion 2.2.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_PLATFORM "rp2350" CACHE STRING "Board type")

if (PICO_PLATFORM STREQUAL "rp2040")
    set(PICO_BOARD pico CACHE STRING "Board type")
else()
    set(PICO_BOARD pico2 CACHE STRING "Board type")
endif()

option(ZERO2 "Waveshare RP2350 Pi Zero" OFF)
option(PICO_PC "Olimex RP2040-PICO-PC with Raspberry Pi Pico 2" OFF)

if (PICO_PC AND ZERO2)
    message(FATAL_ERROR "PICO_PC and ZERO2 select different boards")
endif()

if (ZERO2)
    if (PICO_PLATFORM STREQUAL "rp2040" OR PICO_BOARD STREQUAL "pico")
        message(FATAL_ERROR "ZERO2 requires RP2350")
    endif()
    set(PICO_BOARD_HEADER_DIRS ${CMAKE_SOURCE_DIR}/src/boards)
    set(PICO_BOARD waveshare_rp2350_pizero)
    set(PICO_PLATFORM rp2350-arm-s)
endif()

include(pico_sdk_import.cmake)

project(launcher C CXX ASM)
pico_sdk_init()

option(M2 "Murmulator 2.0" ON)
option(VGA "Enable VGA" OFF)
option(TFT "Enable TFT display" OFF)
option(ILI9341 "Enable TFT ILI9341 display" OFF)
option(HDMI "Enable HDMI display" ON)
option(VGA_HDMI "Enable VGA and HDMI, found at power-on" OFF)
option(TV "Enable TV composite output" OFF)
option(SOFTTV "Enable TV soft composite output" OFF)
option(HID "Enable USB HID host (USB drive mode is unavailable)" OFF)

if (PICO_PC AND (NOT HDMI OR VGA OR VGA_HDMI OR TFT OR TV OR SOFTTV))
    message(FATAL_ERROR "PICO_PC uses the onboard HDMI/DVI output; enable HDMI and disable other video outputs")
endif()

if (PICO_PLATFORM STREQUAL "rp2040")
    set(default_flash 2048)
    set(cpu_suffix p1)
else()
    set(default_flash 4096)
    set(cpu_suffix p2)
endif()
set(FLASH_SIZE "${default_flash}" CACHE STRING "Target Flash Size (KiB)")
if (NOT FLASH_SIZE)
    set(FLASH_SIZE "${default_flash}")
endif()

# The only place of the version: cmake/LauncherTargets.cmake reads this line.
set(LAUNCHER_VERSION 4)

# Resolve the legacy standalone options once. The source target builder
# takes explicit arguments; it does not read or write those options.
if (PICO_PC)
    set(profile PC${cpu_suffix})
elseif (ZERO2)
    set(profile z0p2)
elseif (M2)
    set(profile m2${cpu_suffix})
else()
    set(profile m1${cpu_suffix})
endif()

# Preserve existing selection precedence, including default HDMI and VGA fallback.
if (TFT)
    if (ILI9341)
        set(video TFT-ILI9341)
    else()
        set(video TFT-ST7789)
    endif()
elseif (VGA_HDMI)
    set(video VGA-HDMI)
elseif (HDMI)
    set(video HDMI)
elseif (TV)
    set(video TV)
elseif (SOFTTV)
    set(video TV-SOFT)
else()
    set(video VGA)
endif()

include(cmake/LauncherTargets.cmake)
ch_launcher_add_resident(${PROJECT_NAME}
    PROFILE ${profile} VIDEO ${video} HID "${HID}" FLASH_KIB ${FLASH_SIZE})

set(BUILD_NAME "${profile}-uf2-${PROJECT_NAME}-${video}")
if (HID)
    string(APPEND BUILD_NAME "-HID")
endif()
string(APPEND BUILD_NAME "-v${LAUNCHER_VERSION}")
set(OUTPUT_DIR "${CMAKE_SOURCE_DIR}/bin/${CMAKE_BUILD_TYPE}")
set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME "${BUILD_NAME}"
    ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
pico_add_extra_outputs(${PROJECT_NAME})
