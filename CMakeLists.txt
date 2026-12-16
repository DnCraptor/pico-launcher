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
set(PICO_BOARD pico2 CACHE STRING "Board type")

option(ZERO2 "Waveshare RP2350 Pi Zero" OFF)
option(PICO_PC "Olimex RP2040-PICO-PC with Raspberry Pi Pico 2" OFF)

if (PICO_PC AND ZERO2)
    message(FATAL_ERROR "PICO_PC and ZERO2 select different boards")
endif()

if (PICO_PC)
    set(PICO_BOARD pico2)
    set(PICO_PLATFORM rp2350-arm-s)
endif()

if (ZERO2)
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
option(TV "Enable TV composite output" OFF)
option(SOFTTV "Enable TV soft composite output" OFF)
option(HID "Enable USB HID host (USB drive mode is unavailable)" ON)
option(CH_EXPERIMENTAL_HIGH_VECTORS "Use independent resident IRQ vectors" ON)
option(CH_EXPERIMENTAL_RESET_STUB "Test resident assembly reset trampoline" ON)
option(CH_EXPERIMENTAL_PRE_CRT "Early normal application handoff" ON)
option(CH_EXPERIMENTAL_PRE_CRT_MENU "Early ENTER_MENU handoff" ON)

if (PICO_PC AND (NOT HDMI OR VGA OR TFT OR TV OR SOFTTV))
    message(FATAL_ERROR "PICO_PC uses the onboard HDMI/DVI output; enable HDMI and disable other video outputs")
endif()

option(FLASH_SIZE "Target Flash Size" 4096)

if(NOT FLASH_SIZE)
set(FLASH_SIZE 4096)
endif ()

if(NOT LAUNCHER_VERSION)
set(LAUNCHER_VERSION 4)
endif ()

# Resolve the legacy standalone options once. The source target builder
# takes explicit arguments; it does not read or write those options.
if (PICO_PC)
    set(profile PCp2)
elseif (ZERO2)
    set(profile z0p2)
elseif (M2)
    set(profile m2p2)
else()
    set(profile m1p2)
endif()

# Preserve existing selection precedence, including default HDMI and VGA fallback.
if (TFT)
    if (ILI9341)
        set(video TFT-ILI9341)
    else()
        set(video TFT-ST7789)
    endif()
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
set(resident_options)
if (CH_EXPERIMENTAL_HIGH_VECTORS)
    list(APPEND resident_options HIGH_VECTORS)
endif()
if (CH_EXPERIMENTAL_RESET_STUB)
    list(APPEND resident_options RESET_STUB)
endif()
if (CH_EXPERIMENTAL_PRE_CRT)
    list(APPEND resident_options PRE_CRT)
endif()
if (CH_EXPERIMENTAL_PRE_CRT_MENU)
    list(APPEND resident_options PRE_CRT_MENU)
endif()
ch_launcher_add_resident(${PROJECT_NAME}
    PROFILE ${profile} VIDEO ${video} HID "${HID}" FLASH_KIB ${FLASH_SIZE}
    ${resident_options})

set(BUILD_NAME "${profile}-uf2-${PROJECT_NAME}-${video}")
if (HID)
    string(APPEND BUILD_NAME "-HID")
endif()
if (CH_EXPERIMENTAL_HIGH_VECTORS)
    string(APPEND BUILD_NAME "-HIGHVEC")
endif()
if (CH_EXPERIMENTAL_RESET_STUB)
    string(APPEND BUILD_NAME "-RESETSTUB")
endif()
if (CH_EXPERIMENTAL_PRE_CRT)
    string(APPEND BUILD_NAME "-PRECRT")
endif()
if (CH_EXPERIMENTAL_PRE_CRT_MENU)
    string(APPEND BUILD_NAME "-PREMENU")
endif()
set(OUTPUT_DIR "${CMAKE_SOURCE_DIR}/bin/${CMAKE_BUILD_TYPE}")
set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME "${BUILD_NAME}"
    ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
pico_add_extra_outputs(${PROJECT_NAME})
