#!/usr/bin/env python3
"""Configure-only tests of the CMake source-target builder with SDK stubs.

No hardware SDK/toolchain or firmware compilation is simulated. The tests
exercise target ownership, pin definitions, source selection and scope.
"""
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION = re.search(r'^set\(LAUNCHER_VERSION ([0-9.]+)\)$', (ROOT / 'CMakeLists.txt').read_text(), re.M)[1]
SOURCES = '''boot2/resident_reset_stub.S boot2/resident_high_vectors.S boot2/resident_high_vectors.c
 src/main.cpp src/fallback_video.cpp src/resident_activity_led.c src/resident_services.cpp src/resident_api.cpp src/resident_psram_probe.c
 src/ui/ui_video.c src/ui/ui_input.c src/tools/file_editor.c src/tools/file_viewer.c
 drivers/fatfs/ff.c drivers/fatfs/f_util.c drivers/fatfs/ffsystem.c drivers/fatfs/ffunicode.c
 drivers/sdcard/sdcard.c drivers/sdcard/pio_spi.c drivers/sdcard/spi.pio
 drivers/nespad/nespad.cpp drivers/i2cjoy/i2c_joy.c drivers/graphics/graphics.c
 drivers/ps2kbd/ps2.cpp drivers/ps2kbd/ps2kbd_mrmltr.cpp
 drivers/ps2kbd/ps2kbd_mrmltr.pio drivers/ps2kbd/ps2kbd_mrmltr2.pio
 drivers/ps2/ps2.c drivers/usbhost/hid_app.cpp drivers/usb/usb.c
 drivers/hdmi/hdmi.c drivers/vga-nextgen/vga.c drivers/tv/tv.c
 drivers/vga-hdmi/vga-hdmi.c drivers/vga-hdmi/vga_part.c drivers/vga-hdmi/part_hdmi.c
 drivers/tv-software/tv-software.c drivers/st7789/st7789.c drivers/st7789/st7789.pio'''.split()
SDK = '''
function(pico_sdk_init)
    if(TARGET pico_stdlib)
        message(FATAL_ERROR "SDK initialized twice")
    endif()
    foreach(lib pico_runtime pico_stdlib hardware_pio hardware_i2c hardware_clocks hardware_spi
                hardware_dma pico_multicore hardware_flash tinyusb_board tinyusb_host tinyusb_device)
        add_library(${lib} INTERFACE)
    endforeach()
endfunction()
function(pico_clone_default_boot_stage2 target)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${target}.S" "")
    add_executable(${target} "${CMAKE_CURRENT_BINARY_DIR}/${target}.S")
endfunction()
function(pico_set_boot_stage2 target boot)
    get_target_property(def ${boot} COMPILE_DEFINITIONS)
    if(NOT "CUSTOM_XIP_BASE=0x10FC0100" IN_LIST def)
        message(FATAL_ERROR "Wrong RP2040 boot2 destination")
    endif()
    set_property(TARGET ${target} PROPERTY TEST_BOOT2 "${boot}")
endfunction()
function(pico_set_linker_script target script)
    if(NOT EXISTS "${script}")
        message(FATAL_ERROR "Missing linker script")
    endif()
    set_property(TARGET ${target} PROPERTY TEST_LINKER_SCRIPT "${script}")
endfunction()
function(pico_generate_pio_header target)
    cmake_parse_arguments(P "" "OUTPUT_DIR" "" ${ARGN})
    foreach(pio IN LISTS P_UNPARSED_ARGUMENTS)
        if(NOT EXISTS "${pio}")
            message(FATAL_ERROR "Missing PIO source ${pio}")
        endif()
        get_filename_component(name "${pio}" NAME)
        if(NOT P_OUTPUT_DIR MATCHES "/ch_launcher/${target}/pio$")
            message(FATAL_ERROR "PIO output not isolated")
        endif()
        add_custom_target(${target}_${name}_test)
        add_dependencies(${target} ${target}_${name}_test)
    endforeach()
endfunction()
function(pico_set_program_name target name)
endfunction()
function(pico_set_program_version target version)
endfunction()
function(pico_enable_stdio_uart target enabled)
endfunction()
function(pico_enable_stdio_usb target enabled)
endfunction()
function(pico_add_extra_outputs target)
    set_property(TARGET ${target} PROPERTY TEST_EXTRA_OUTPUTS TRUE)
    get_target_property(name ${target} OUTPUT_NAME)
    if(NOT name STREQUAL EXPECTED_NAME)
        message(FATAL_ERROR "Wrong standalone name: ${name}, expected ${EXPECTED_NAME}")
    endif()
    get_target_property(out ${target} RUNTIME_OUTPUT_DIRECTORY)
    if(NOT out STREQUAL "${CMAKE_SOURCE_DIR}/bin/${CMAKE_BUILD_TYPE}")
        message(FATAL_ERROR "Wrong standalone output path: ${out}")
    endif()
endfunction()
'''
PARENT = '''cmake_minimum_required(VERSION 3.22)
project(parent C CXX ASM)
include(launcher/pico_sdk_import.cmake)
set(PICO_PLATFORM rp2350-arm-s)
set(PICO_BOARD murmulator2)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/parent-bin")
set(HID OFF)
set(HDMI OFF)
pico_sdk_init()
foreach(lib fatfs sdcard graphics nespad ps2 ps2kbd hdmi st7789 tv tv-software vga-nextgen)
    add_library(${lib} INTERFACE)
endforeach()
add_subdirectory(launcher EXCLUDE_FROM_ALL)
if(TARGET launcher OR NOT PICO_BOARD STREQUAL "murmulator2" OR HID OR HDMI)
    message(FATAL_ERROR "Registration affected parent")
endif()
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY STREQUAL "${CMAKE_BINARY_DIR}/parent-bin")
    message(FATAL_ERROR "Registration changed parent output directory")
endif()
if(BAD_PLATFORM)
    set(PICO_PLATFORM rp2040)
    ch_launcher_add_resident(bad PROFILE m2p2 VIDEO VGA HID OFF)
endif()
if(BAD_PROFILE)
    ch_launcher_add_resident(bad PROFILE PCp2 VIDEO VGA HID OFF)
endif()
if(BAD_HID)
    ch_launcher_add_resident(bad PROFILE m2p2 VIDEO VGA HID wrong)
endif()
foreach(profile m1p2 m2p2 z0p2 PCp2 PC3p2)
    foreach(hid ON OFF)
        set(common "c_${profile}_${hid}")
        ch_launcher_add_common(${common} PROFILE ${profile} HID ${hid})
        get_target_property(src ${common} INTERFACE_SOURCES)
        get_target_property(def ${common} INTERFACE_COMPILE_DEFINITIONS)
        get_target_property(libs ${common} INTERFACE_LINK_LIBRARIES)
        get_target_property(kind ${common} TYPE)
        if(NOT kind STREQUAL "INTERFACE_LIBRARY" OR NOT "CH_LAUNCHER_COMMON=1" IN_LIST def)
            message(FATAL_ERROR "Wrong Common library type/definition")
        endif()
        foreach(required /src/main.cpp /src/resident_services.cpp /src/ui/ui_video.c
                         /src/tools/file_editor.c /src/tools/file_viewer.c /fatfs/ff.c /sdcard/sdcard.c /nespad/nespad.cpp)
            if(NOT src MATCHES "${required}")
                message(FATAL_ERROR "Common is missing ${required}")
            endif()
        endforeach()
        if(src MATCHES "/fallback_video.cpp|/resident_api.cpp|/resident_psram_probe.c|/drivers/(graphics|hdmi|st7789|tv|tv-software|vga-nextgen)/")
            message(FATAL_ERROR "Resident-only code leaked into Common: ${src}")
        endif()
        if(def MATCHES "HDMI_BASE_PIN|VGA_BASE_PIN|TV_BASE_PIN|TFT_.*PIN|PICO_FLASH_SIZE_BYTES|FLASH_SIZE=|CH_PSRAM_CS_")
            message(FATAL_ERROR "Common overrides application video/flash settings: ${def}")
        endif()
        if(hid)
            if(NOT "HID=1" IN_LIST def OR NOT "tinyusb_host" IN_LIST libs OR "tinyusb_device" IN_LIST libs)
                message(FATAL_ERROR "Common HID mismatch")
            endif()
        else()
            if("HID=1" IN_LIST def OR NOT "tinyusb_device" IN_LIST libs OR "tinyusb_host" IN_LIST libs)
                message(FATAL_ERROR "Common PS/2 mismatch")
            endif()
        endif()
        file(WRITE "${CMAKE_BINARY_DIR}/${common}_app.c" "int main(void){return 0;}")
        add_executable(${common}_app "${CMAKE_BINARY_DIR}/${common}_app.c")
        target_link_libraries(${common}_app PRIVATE ${common})
    endforeach()
endforeach()
if(BAD_COMMON)
    ch_launcher_add_common(invalid PROFILE m2p2 HID unknown)
endif()
file(WRITE "${CMAKE_BINARY_DIR}/install_test.c" "int main(void){return 0;}")
add_executable(install_test "${CMAKE_BINARY_DIR}/install_test.c")
if(BAD_EMBED)
    ch_launcher_add_resident(install_resident PROFILE m2p2 VIDEO HDMI HID ON)
else()
    ch_launcher_add_resident(install_resident PROFILE m2p2 VIDEO HDMI HID ON INSTALLABLE)
    get_target_property(def install_resident COMPILE_DEFINITIONS)
    foreach(flag CH_INSTALLABLE_RESIDENT CH_EXPERIMENTAL_HIGH_VECTORS CH_EXPERIMENTAL_PRE_CRT CH_EXPERIMENTAL_PRE_CRT_MENU)
        if(NOT "${flag}=1" IN_LIST def)
            message(FATAL_ERROR "Missing installable chain: ${flag}")
        endif()
    endforeach()
endif()
ch_launcher_embed_resident(install_test install_resident)
foreach(profile m1p2 m2p2 z0p2 PCp2 PC3p2)
    foreach(video HDMI VGA VGA-HDMI TV TV-SOFT TFT-ST7789 TFT-ILI9341)
        if((profile MATCHES "^PC3?p2$" AND NOT video STREQUAL "HDMI") OR
           (profile STREQUAL "z0p2" AND video STREQUAL "VGA-HDMI"))
            continue()
        endif()
        foreach(hid ON OFF)
            set(target "r_${profile}_${video}_${hid}")
            ch_launcher_add_resident(${target} PROFILE ${profile} VIDEO ${video} HID ${hid})
            get_target_property(src ${target} SOURCES)
            get_target_property(def ${target} COMPILE_DEFINITIONS)
            get_target_property(libs ${target} LINK_LIBRARIES)
            get_target_property(linker ${target} TEST_LINKER_SCRIPT)
            if(NOT linker MATCHES "/ch_launcher/${target}/memmap.ld$")
                message(FATAL_ERROR "Shared linker script")
            endif()
            foreach(lib fatfs sdcard graphics nespad ps2 ps2kbd hdmi st7789 tv tv-software vga-nextgen)
                if(lib IN_LIST libs)
                    message(FATAL_ERROR "Generic driver target leaked: ${lib}")
                endif()
            endforeach()
            if(NOT "DEP_EXT=\\\"${profile}\\\"" IN_LIST def OR NOT "PICO_FLASH_SIZE_BYTES=16777216" IN_LIST def)
                message(FATAL_ERROR "Wrong profile ${def}")
            endif()
            if(profile STREQUAL "m1p2")
                set(cs_a 19)
            else()
                set(cs_a 8)
            endif()
            if(NOT "CH_PSRAM_CS_A=${cs_a}" IN_LIST def OR NOT "CH_PSRAM_CS_B=47" IN_LIST def
               OR NOT src MATCHES "/resident_psram_probe.c")
                message(FATAL_ERROR "Wrong Resident PSRAM profile: ${profile}")
            endif()
            if(hid)
                if(NOT "HID=1" IN_LIST def OR NOT "tinyusb_host" IN_LIST libs OR "tinyusb_device" IN_LIST libs)
                    message(FATAL_ERROR "Incorrect HID configuration")
                endif()
                if(NOT src MATCHES "/usbhost/hid_app.cpp" OR src MATCHES "/usb/usb.c")
                    message(FATAL_ERROR "Incorrect HID sources")
                endif()
            else()
                if("HID=1" IN_LIST def OR "tinyusb_host" IN_LIST libs OR NOT "tinyusb_device" IN_LIST libs)
                    message(FATAL_ERROR "Incorrect PS/2 configuration")
                endif()
            endif()
            if(video STREQUAL "TV-SOFT")
                set(vdef SOFTTV)
                set(vsrc tv-software/tv-software.c)
            elseif(video MATCHES "^TFT-")
                set(vdef TFT)
                set(vsrc st7789/st7789.c)
            elseif(video STREQUAL "VGA")
                set(vdef VGA)
                set(vsrc vga-nextgen/vga.c)
            elseif(video STREQUAL "VGA-HDMI")
                set(vdef VGA)
                set(vsrc vga-hdmi/part_hdmi.c)
                if(NOT "HDMI" IN_LIST def OR NOT src MATCHES "/vga-hdmi/vga_part.c")
                    message(FATAL_ERROR "VGA-HDMI needs both drivers")
                endif()
            elseif(video STREQUAL "HDMI")
                set(vdef HDMI)
                set(vsrc hdmi/hdmi.c)
            else()
                set(vdef TV)
                set(vsrc tv/tv.c)
            endif()
            if(NOT vdef IN_LIST def OR NOT src MATCHES "/${vsrc}")
                message(FATAL_ERROR "Wrong video selection ${video}")
            endif()
            # Murmulators: the video connector starts at the same pin for all outputs
            if((profile STREQUAL "m1p2" AND NOT "TV_BASE_PIN=6" IN_LIST def) OR
               (profile STREQUAL "m2p2" AND NOT "TV_BASE_PIN=12" IN_LIST def))
                message(FATAL_ERROR "Wrong TV pins: ${profile}")
            endif()
        endforeach()
    endforeach()
endforeach()
'''


def configure(source, build, *args, error=None):
    result = subprocess.run(['cmake', '-S', str(source), '-B', str(build), *args],
                            capture_output=True, text=True)
    output = result.stdout + result.stderr
    if error is None:
        assert result.returncode == 0, output
    else:
        assert result.returncode != 0 and error in output, output


def main():
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        launcher = base / 'parent' / 'launcher'
        launcher.mkdir(parents=True)
        shutil.copy(ROOT / 'CMakeLists.txt', launcher)
        shutil.copytree(ROOT / 'cmake', launcher / 'cmake')
        shutil.copytree(ROOT / 'tools', launcher / 'tools')
        shutil.copytree(ROOT / 'boot2', launcher / 'boot2')
        (launcher / 'memmap.ld.in').write_text('/* linker stub */\n')
        (launcher / 'pico_sdk_import.cmake').write_text(SDK + '\nif(NOT PICO_PLATFORM)\nset(PICO_PLATFORM rp2350-arm-s)\nendif()\n')
        for source in SOURCES:
            path = launcher / source
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        (launcher.parent / 'CMakeLists.txt').write_text(PARENT)
        configure(launcher.parent, base / 'parent-build')
        configure(launcher.parent, base / 'bad-platform', '-DBAD_PLATFORM=ON', error='requires a P1 profile')
        configure(launcher.parent, base / 'bad-profile', '-DBAD_PROFILE=ON', error='PCp2 requires HDMI')
        configure(launcher.parent, base / 'bad-hid', '-DBAD_HID=ON', error='Specify HID explicitly')
        configure(launcher.parent, base / 'bad-common', '-DBAD_COMMON=ON', error='Specify HID explicitly')
        configure(launcher.parent, base / 'bad-embed', '-DBAD_EMBED=ON', error='Use INSTALLABLE')
        for i, (name, args) in enumerate([
            ('m2p2-uf2-launcher-HDMI-HID', ['-DPICO_PLATFORM=rp2350-arm-s', '-DM2=ON', '-DHID=ON']),
            ('m1p2-uf2-launcher-VGA', ['-DPICO_PLATFORM=rp2350-arm-s', '-DM2=OFF', '-DHDMI=OFF', '-DHID=OFF']),
            ('z0p2-uf2-launcher-TFT-ILI9341-HID', ['-DPICO_PLATFORM=rp2350-arm-s', '-DZERO2=ON', '-DHID=ON', '-DTFT=ON', '-DILI9341=ON']),
            ('PCp2-uf2-launcher-HDMI-HID', ['-DPICO_PLATFORM=rp2350-arm-s', '-DPICO_PC=ON', '-DHID=ON']),
            ('m2p2-uf2-launcher-TV-SOFT-HID', ['-DPICO_PLATFORM=rp2350-arm-s', '-DM2=ON', '-DHID=ON', '-DHDMI=OFF', '-DSOFTTV=ON']),
            ('m2p2-uf2-launcher-TV-HID', ['-DPICO_PLATFORM=rp2350-arm-s', '-DM2=ON', '-DHID=ON', '-DHDMI=OFF', '-DTV=ON']),
            ('m1p2-uf2-launcher-VGA-HDMI', ['-DPICO_PLATFORM=rp2350-arm-s', '-DM2=OFF', '-DVGA_HDMI=ON']),
            ('m2p2-uf2-launcher-HDMI', []),  # Actual standalone defaults in current CMake.
            ('m2p1-uf2-launcher-HDMI', ['-DPICO_PLATFORM=rp2040']),
            ('m1p1-uf2-launcher-VGA', ['-DPICO_PLATFORM=rp2040', '-DM2=OFF', '-DHDMI=OFF', '-DHID=OFF']),
            ('PCp1-uf2-launcher-HDMI-HID', ['-DPICO_PLATFORM=rp2040', '-DPICO_PC=ON', '-DHID=ON']),
        ]):
            configure(launcher, base / f'standalone-{i}', '-DCMAKE_BUILD_TYPE=Release',
                      f'-DEXPECTED_NAME={name}-v{VERSION}', *args)
    print('CMake configure-only tests passed (46 resident combinations, ten Common consumers, eleven standalone configurations, five rejection cases and INSTALLABLE chain).')


if __name__ == '__main__':
    main()
