#!/usr/bin/env python3
"""Configure-only check of Common on both ARM platforms (no SDK compilation)."""
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Use isolated stub targets, not a fake definition of the launcher functions.
PROJECT = r'''
cmake_minimum_required(VERSION 3.22)
project(common_platforms C CXX ASM)
foreach(lib pico_runtime pico_stdlib hardware_pio hardware_i2c hardware_clocks hardware_spi
            pico_multicore hardware_flash tinyusb_board tinyusb_host tinyusb_device)
    add_library(${lib} INTERFACE)
endforeach()
function(pico_generate_pio_header target)
    cmake_parse_arguments(P "" "OUTPUT_DIR" "" ${ARGN})
    foreach(pio IN LISTS P_UNPARSED_ARGUMENTS)
        if(NOT EXISTS "${pio}")
            message(FATAL_ERROR "Missing PIO source ${pio}")
        endif()
    endforeach()
    if(NOT P_OUTPUT_DIR MATCHES "/ch_launcher/${target}/pio$")
        message(FATAL_ERROR "PIO output not isolated")
    endif()
endfunction()
include(launcher/cmake/LauncherTargets.cmake)
ch_launcher_add_common(common PROFILE ${PROFILE} HID ${HID})
get_target_property(def common INTERFACE_COMPILE_DEFINITIONS)
get_target_property(src common INTERFACE_SOURCES)
get_target_property(libs common INTERFACE_LINK_LIBRARIES)
get_target_property(kind common TYPE)
if(NOT kind STREQUAL "INTERFACE_LIBRARY" OR NOT "CH_LAUNCHER_COMMON=1" IN_LIST def)
    message(FATAL_ERROR "Wrong Common library type/definition")
endif()
if(NOT "DEP_EXT=\"${PROFILE}\"" IN_LIST def)
    message(FATAL_ERROR "Wrong file association: ${def}")
endif()
foreach(pin IN LISTS EXPECT_PINS)
    if(NOT "${pin}" IN_LIST def)
        message(FATAL_ERROR "Missing pin ${pin}: ${def}")
    endif()
endforeach()
if(def MATCHES "HDMI_BASE_PIN|VGA_BASE_PIN|TV_BASE_PIN|TFT_.*PIN|PICO_FLASH_SIZE_BYTES|FLASH_SIZE=|CH_EXPERIMENTAL|CH_INSTALLABLE")
    message(FATAL_ERROR "Common overrides application video/flash/boot settings: ${def}")
endif()
if(src MATCHES "/fallback_video.cpp|/resident_api.cpp|/boot2/|/drivers/(graphics|hdmi|st7789|tv|tv-software|vga-nextgen)/")
    message(FATAL_ERROR "Resident-only source leaked into Common")
endif()
foreach(required /src/main.cpp /src/resident_services.cpp /src/ui/ui_video.c
                 /src/tools/file_editor.c /src/tools/file_viewer.c /fatfs/ff.c
                 /sdcard/sdcard.c /nespad/nespad.cpp /i2cjoy/i2c_joy.c)
    if(NOT src MATCHES "${required}")
        message(FATAL_ERROR "Common is missing ${required}")
    endif()
endforeach()
if(HID)
    if(NOT "HID=1" IN_LIST def OR NOT "tinyusb_host" IN_LIST libs OR "tinyusb_device" IN_LIST libs
       OR NOT src MATCHES "/usbhost/hid_app.cpp" OR src MATCHES "/usb/usb.c")
        message(FATAL_ERROR "Common HID mismatch")
    endif()
else()
    if("HID=1" IN_LIST def OR NOT "tinyusb_device" IN_LIST libs OR "tinyusb_host" IN_LIST libs
       OR NOT src MATCHES "/usb/usb.c" OR src MATCHES "/usbhost/hid_app.cpp")
        message(FATAL_ERROR "Common PS/2 mismatch")
    endif()
endif()
file(WRITE "${CMAKE_BINARY_DIR}/app.c" "int main(void){return 0;}")
add_executable(app "${CMAKE_BINARY_DIR}/app.c")
target_link_libraries(app PRIVATE common)
'''

SOURCES = '''src/main.cpp src/resident_services.cpp src/ui/ui_video.c
 src/tools/file_editor.c src/tools/file_viewer.c
 drivers/fatfs/ff.c drivers/fatfs/f_util.c drivers/fatfs/ffsystem.c drivers/fatfs/ffunicode.c
 drivers/sdcard/sdcard.c drivers/sdcard/pio_spi.c drivers/sdcard/spi.pio
 drivers/nespad/nespad.cpp drivers/i2cjoy/i2c_joy.c drivers/ps2kbd/ps2.cpp drivers/ps2kbd/ps2kbd_mrmltr.cpp
 drivers/ps2kbd/ps2kbd_mrmltr.pio drivers/ps2kbd/ps2kbd_mrmltr2.pio
 drivers/ps2/ps2.c drivers/usbhost/hid_app.cpp drivers/usb/usb.c'''.split()

# SCK, MOSI, MISO, CS, PS/2 clock/data, NES CLK/DATA/LAT.
# P1 values verified against pico-gameboy boards/{murmulator,murmulator2,olimex-pico-pc}.h.
PINS = {
    'm1': (2, 3, 4, 5, 0, 1, 14, 16, 15),
    'm2': (6, 7, 4, 5, 2, 3, 20, 26, 21),
    'PC': (6, 7, 4, 22, 0, 1, 5, 20, 9),
    'z0': (30, 31, 40, 43, 2, 3, 4, 7, 5),
    'PC3': (30, 31, 28, 33, 2, 3, 4, 6, 5),
}
PIN_NAMES = ('SDCARD_PIN_SPI0_SCK', 'SDCARD_PIN_SPI0_MOSI', 'SDCARD_PIN_SPI0_MISO',
             'SDCARD_PIN_SPI0_CS', 'KBD_CLOCK_PIN', 'KBD_DATA_PIN',
             'NES_GPIO_CLK', 'NES_GPIO_DATA', 'NES_GPIO_LAT')


def main():
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        launcher = base / 'launcher'
        shutil.copytree(ROOT / 'cmake', launcher / 'cmake')
        shutil.copy(ROOT / 'CMakeLists.txt', launcher)  # the version
        (base / 'CMakeLists.txt').write_text(PROJECT)
        for source in SOURCES:
            p = launcher / source
            p.parent.mkdir(parents=True, exist_ok=True)
            p.touch()

        def configure(platform, profile, hid, error=None):
            pins = ';'.join(f'{k}={v}' for k, v in zip(PIN_NAMES, PINS[profile[:-2]]))
            result = subprocess.run(['cmake', '-S', str(base), '-B',
                str(base / f'{platform}-{profile}-{hid}'), f'-DPICO_PLATFORM={platform}',
                f'-DPROFILE={profile}', f'-DHID={hid}', f'-DEXPECT_PINS={pins}'],
                text=True, capture_output=True)
            output = result.stdout + result.stderr
            if error:
                assert result.returncode and error in output, output
            else:
                assert result.returncode == 0, output

        for platform, profiles in (('rp2040', ('m1p1', 'm2p1', 'PCp1')),
                                   ('rp2350-arm-s', ('m1p2', 'm2p2', 'PCp2', 'PC3p2', 'z0p2'))):
            for profile in profiles:
                for hid in ('ON', 'OFF'):
                    configure(platform, profile, hid)
        configure('rp2040', 'z0p2', 'ON', 'requires a P1 profile')
        configure('rp2350-arm-s', 'm1p1', 'OFF', 'requires a P2 profile')
        configure('rp2350-riscv', 'm2p2', 'ON', 'requires RP2040 or RP2350 ARM secure')
    print('Common platforms: 16 valid and 3 rejected configurations passed.')


if __name__ == '__main__':
    main()
