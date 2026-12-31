include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/LauncherProfiles.cmake")

# A global property: a parent project calls the functions from its own scope.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../CMakeLists.txt" ch_version REGEX "^set\\(LAUNCHER_VERSION [0-9.]+\\)$")
if (NOT ch_version MATCHES "([0-9.]+)\\)$")
    message(FATAL_ERROR "No LAUNCHER_VERSION in the launcher's CMakeLists.txt")
endif()
set_property(GLOBAL PROPERTY CH_LAUNCHER_VERSION "${CMAKE_MATCH_1}")

# Shared driver sources, compiled once in the consuming executable's CRT.
# Resident consumes them privately, Common exposes INTERFACE sources.
function(ch_launcher_target_io target scope root hid out)
    set(d "${root}/drivers")
    if (hid)
        file(GLOB_RECURSE usb_sources CONFIGURE_DEPENDS "${d}/usbhost/*.cpp" "${d}/usbhost/*.c")
    else()
        file(GLOB_RECURSE usb_sources CONFIGURE_DEPENDS "${d}/usb/*.c")
    endif()

    # Use these exact implementations, never parent driver target names.
    target_sources(${target} ${scope}
        "${d}/fatfs/ff.c" "${d}/fatfs/f_util.c"
        "${d}/fatfs/ffsystem.c" "${d}/fatfs/ffunicode.c"
        "${d}/sdcard/sdcard.c" "${d}/sdcard/pio_spi.c"
        "${d}/nespad/nespad.cpp" "${d}/i2cjoy/i2c_joy.c" ${usb_sources})
    target_include_directories(${target} ${scope} "${root}/src"
        "${d}/fatfs" "${d}/sdcard" "${d}/nespad" "${d}/i2cjoy")
    target_link_libraries(${target} ${scope} pico_runtime pico_stdlib hardware_pio hardware_i2c
        hardware_clocks hardware_spi pico_multicore hardware_flash tinyusb_board)
    pico_generate_pio_header(${target} "${d}/sdcard/spi.pio" OUTPUT_DIR "${out}/pio")
    if (hid)
        target_sources(${target} ${scope} "${d}/ps2kbd/ps2.cpp" "${d}/ps2kbd/ps2kbd_mrmltr.cpp")
        target_include_directories(${target} ${scope} "${d}/ps2kbd" "${d}/usbhost" "${d}/usb")
        target_compile_definitions(${target} ${scope} HID=1)
        target_link_libraries(${target} ${scope} tinyusb_host)
        pico_generate_pio_header(${target} "${d}/ps2kbd/ps2kbd_mrmltr.pio"
            "${d}/ps2kbd/ps2kbd_mrmltr2.pio" OUTPUT_DIR "${out}/pio")
    else()
        target_sources(${target} ${scope} "${d}/ps2/ps2.c")
        target_include_directories(${target} ${scope} "${d}/ps2" "${d}/usb")
        target_link_libraries(${target} ${scope} tinyusb_device)
    endif()

endfunction()

# Create a separate, high-linked launcher ELF from source. The parent must
# have already initialized Pico SDK for RP2040 or RP2350 ARM secure.
# Image packing is optional via ch_launcher_embed_resident; no cross-CRT calls.
# PROFILE is the existing board wiring profile, not PICO_BOARD.
function(ch_launcher_add_resident target)
    cmake_parse_arguments(PARSE_ARGV 1 CH "INSTALLABLE" "PROFILE;VIDEO;HID;FLASH_KIB" "")
    if (CH_UNPARSED_ARGUMENTS OR CH_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "Invalid launcher target arguments: ${ARGN}")
    endif()
    if (TARGET "${target}")
        message(FATAL_ERROR "Launcher target already exists: ${target}")
    endif()
    if (NOT COMMAND pico_set_linker_script OR NOT TARGET pico_stdlib)
        message(FATAL_ERROR "Initialize Pico SDK before creating a launcher target")
    endif()
    set(rp2040 OFF)
    if (PICO_PLATFORM STREQUAL "rp2040")
        if (NOT CH_PROFILE MATCHES "^(PCp1|m2p1|m1p1)$")
            message(FATAL_ERROR "Resident RP2040 requires a P1 profile")
        endif()
        set(rp2040 ON)
    elseif (PICO_PLATFORM MATCHES "^rp2350(-arm-s)?$")
        if (NOT CH_PROFILE MATCHES "^(PCp2|PC3p2|z0p2|m2p2|m1p2)$")
            message(FATAL_ERROR "Resident RP2350 requires a P2 profile")
        endif()
    else()
        message(FATAL_ERROR "Resident requires RP2040 or RP2350 ARM secure; got ${PICO_PLATFORM}")
    endif()
    if (NOT CH_VIDEO MATCHES "^(HDMI|VGA|VGA-HDMI|TV|TV-SOFT|TFT-ST7789|TFT-ILI9341)$")
        message(FATAL_ERROR "Unknown launcher video mode: ${CH_VIDEO}")
    endif()
    if (CH_PROFILE MATCHES "^(PCp[12]|PC3p2)$" AND NOT CH_VIDEO STREQUAL "HDMI")
        message(FATAL_ERROR "${CH_PROFILE} requires HDMI")
    endif()
    if (CH_PROFILE STREQUAL "z0p2" AND CH_VIDEO STREQUAL "VGA-HDMI")
        message(FATAL_ERROR "z0p2 has no VGA: use HDMI")
    endif()
    # Accept CMake's ordinary Boolean spellings, but reject absent/unknown values.
    string(TOUPPER "${CH_HID}" hid)
    if (hid MATCHES "^(ON|YES|TRUE|Y|1)$")
        set(hid ON)
    elseif (hid MATCHES "^(OFF|NO|FALSE|N|0)$")
        set(hid OFF)
    else()
        message(FATAL_ERROR "Specify HID explicitly (ON or OFF)")
    endif()
    if (NOT DEFINED CH_FLASH_KIB)
        if (rp2040)
            set(CH_FLASH_KIB 2048)
        else()
            set(CH_FLASH_KIB 4096)
        endif()
    endif()
    if (NOT CH_FLASH_KIB MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "FLASH_KIB must be a positive integer")
    endif()

    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(d "${root}/drivers")
    set(out "${CMAKE_CURRENT_BINARY_DIR}/ch_launcher/${target}")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${root}/src/*.cpp" "${root}/src/*.c")
    add_executable(${target} ${sources})
    set(CH_RAM_KIB 512)
    set(CH_SCRATCH_X 0x20080000)
    set(CH_SCRATCH_Y 0x20081000)
    set(CH_MAILBOX_BYTES 0)
    set(CH_P1_BOOT2 "")
    set(CH_P1_TEXT_PREFIX "")
    set(CH_P1_VECTOR_ASSERT "")
    set(CH_P1_HDMI_RODATA_EXCLUDE "")
    set(CH_BOOT_HEADER_INPUT "KEEP(*(.binary_info_header)) __binary_info_header_end = .; KEEP(*(.embedded_block)) __embedded_block_end = .;")
    if (rp2040)
        set(CH_RAM_KIB 256)
        set(CH_SCRATCH_X 0x20040000)
        set(CH_SCRATCH_Y 0x20041000)
        set(CH_MAILBOX_BYTES 8)
        set(CH_BOOT_VECTOR_INPUT "")
        set(CH_BOOT_HEADER_INPUT "")
        set(CH_HIGH_SDK_VECTOR_INPUT "")
        set(CH_P1_BOOT2 ".boot2 : { __boot2_start__ = .; KEEP(*(.boot2)) __boot2_end__ = .; } > BOOT2 ASSERT(SIZEOF(.boot2) == 256, \"invalid BOOT2\")")
        set(CH_P1_TEXT_PREFIX ". = ALIGN(256); __logical_binary_start = .; KEEP(*(.vectors)) KEEP(*(.binary_info_header)) __binary_info_header_end = .; __embedded_block_end = .; . = ALIGN(256); KEEP(*(.ch_p1_reset))")
        set(CH_P1_VECTOR_ASSERT "ASSERT(__vectors == 0x10FC0100, \"RP2040 resident vectors moved\") ASSERT((ch_p1_reset & ~1) == 0x10FC0200, \"RP2040 reset stub moved\")")
        target_sources(${target} PRIVATE "${root}/boot2/resident_p1_reset.S")
        if (CH_VIDEO MATCHES "HDMI$")
            # The RP2040 scanline IRQ must not compete with SD/FATFS for XIP.
            set(CH_P1_HDMI_RODATA_EXCLUDE "*hdmi.c.obj *hdmi.c.o")
            target_compile_definitions(${target} PRIVATE PICO_MEM_IN_RAM=1)
        endif()
        # Reuse the SDK-selected Flash setup, overriding only its exit helper.
        file(MAKE_DIRECTORY "${out}/boot2_helpers")
        configure_file("${root}/boot2/exit_from_boot2.S" "${out}/boot2_helpers/exit_from_boot2.S" COPYONLY)
        pico_clone_default_boot_stage2(${target}_boot2)
        target_include_directories(${target}_boot2 BEFORE PRIVATE "${out}")
        target_compile_definitions(${target}_boot2 PRIVATE CUSTOM_XIP_BASE=0x10FC0100 CUSTOM_RESET_ENTRY=0x10FC0201 PICO_FLASH_SPI_CLKDIV=4)
        pico_set_boot_stage2(${target} ${target}_boot2)
    else()
        target_sources(${target} PRIVATE
            "${root}/boot2/resident_high_vectors.S"
            "${root}/boot2/resident_high_vectors.c"
            "${root}/boot2/resident_reset_stub.S")
        target_compile_definitions(${target} PRIVATE
            CH_EXPERIMENTAL_HIGH_VECTORS=1
            CH_EXPERIMENTAL_PRE_CRT=1
            CH_EXPERIMENTAL_PRE_CRT_MENU=1
            PICO_RUNTIME_SKIP_INIT_INSTALL_RAM_VECTOR_TABLE=1
            PICO_CRT0_INCLUDE_PICOBIN_ENTRY_POINT_ITEM=0
            PICO_CRT0_INCLUDE_PICOBIN_VECTOR_TABLE_ITEM=0)
        set(CH_BOOT_VECTOR_INPUT "KEEP(*(.ch_boot_vectors))")
        set(CH_HIGH_SDK_VECTOR_INPUT ". = ALIGN(512); KEEP(*(.vectors))")
    endif()
    if (CH_INSTALLABLE)
        target_compile_definitions(${target} PRIVATE CH_INSTALLABLE_RESIDENT=1)
        set_property(TARGET ${target} PROPERTY CH_LAUNCHER_INSTALLABLE TRUE)
    endif()
    set_target_properties(${target} PROPERTIES C_STANDARD 11 CXX_STANDARD 17)
    ch_launcher_target_io(${target} PRIVATE "${root}" "${hid}" "${out}")
    target_sources(${target} PRIVATE "${d}/graphics/graphics.c")
    target_include_directories(${target} PRIVATE "${d}/graphics")

    if (CH_VIDEO MATCHES "^TFT-")
        set(video_dir st7789)
        set(video_source st7789.c)
        target_compile_definitions(${target} PRIVATE TFT)
        if (CH_VIDEO STREQUAL "TFT-ILI9341")
            target_compile_definitions(${target} PRIVATE ILI9341)
        endif()
        pico_generate_pio_header(${target} "${d}/st7789/st7789.pio" OUTPUT_DIR "${out}/pio")
    elseif (CH_VIDEO STREQUAL "HDMI")
        set(video_dir hdmi)
        set(video_source hdmi.c)
        target_compile_definitions(${target} PRIVATE HDMI)
    elseif (CH_VIDEO STREQUAL "VGA-HDMI")
        # Both drivers, the output is found at power-on.
        set(video_dir vga-hdmi)
        set(video_source vga-hdmi.c)
        target_sources(${target} PRIVATE "${d}/vga-hdmi/vga_part.c" "${d}/vga-hdmi/part_hdmi.c")
        target_include_directories(${target} PRIVATE "${d}/vga-nextgen" "${d}/hdmi")
        target_compile_definitions(${target} PRIVATE VGA HDMI)
    elseif (CH_VIDEO STREQUAL "TV")
        set(video_dir tv)
        set(video_source tv.c)
        target_compile_definitions(${target} PRIVATE TV)
    elseif (CH_VIDEO STREQUAL "TV-SOFT")
        set(video_dir tv-software)
        set(video_source tv-software.c)
        target_compile_definitions(${target} PRIVATE SOFTTV)
    else()
        set(video_dir vga-nextgen)
        set(video_source vga.c)
        target_compile_definitions(${target} PRIVATE VGA)
    endif()
    target_sources(${target} PRIVATE "${d}/${video_dir}/${video_source}")
    target_include_directories(${target} PRIVATE "${d}/${video_dir}")
    target_link_libraries(${target} PRIVATE hardware_dma)

    ch_launcher_apply_profile(${target} "${CH_PROFILE}")
    # CS1 wiring follows the Game Boy board profiles. Select the GPIO by
    # the actual RP2350 package at runtime, not the SDK's generic pico2 board.
    if (NOT rp2040)
        if (CH_PROFILE STREQUAL "m1p2")
            set(psram_cs_a 19)
        else()
            set(psram_cs_a 8)
        endif()
        target_compile_definitions(${target} PRIVATE
            CH_PSRAM_CS_A=${psram_cs_a} CH_PSRAM_CS_B=47)
    endif()
    target_compile_definitions(${target} PRIVATE PICO_FLASH_SIZE_BYTES=16777216 FLASH_SIZE=${CH_FLASH_KIB}
        CH_LAUNCHER_BOARD="${CH_PROFILE}")
    if (CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE
            -Wno-error=suggest-attribute=format -Wno-error=cast-qual
            -Wno-error=unused-parameter -Wno-error=conversion -Wno-error=format=
            -Wno-error=sign-compare -Wno-error=missing-field-initializers
            -Wno-error=switch -Wno-error=implicit-fallthrough=
            -Wno-error=stringop-truncation -Wno-error=restrict -Wall)
    endif()
    target_link_options(${target} PRIVATE -Xlinker --print-memory-usage)
    # The built-in LED shows the SD card and flash erase/program work
    # (src/resident_activity_led.c); Common leaves it to the emulator.
    target_link_options(${target} PRIVATE
        -Wl,--wrap=disk_initialize -Wl,--wrap=disk_read -Wl,--wrap=disk_write -Wl,--wrap=disk_ioctl
        -Wl,--wrap=flash_range_erase -Wl,--wrap=flash_range_program)
    file(MAKE_DIRECTORY "${out}")
    configure_file("${root}/memmap.ld.in" "${out}/memmap.ld" @ONLY)
    pico_set_linker_script(${target} "${out}/memmap.ld")
    pico_set_program_name(${target} "RetroPico Launcher")
    get_property(version GLOBAL PROPERTY CH_LAUNCHER_VERSION)
    pico_set_program_version(${target} "v${version}")
    pico_enable_stdio_uart(${target} 0)
    pico_enable_stdio_usb(${target} 0)
    set_target_properties(${target} PROPERTIES
        CH_LAUNCHER_RESIDENT TRUE CH_LAUNCHER_PROFILE "${CH_PROFILE}"
        CH_LAUNCHER_VIDEO "${CH_VIDEO}" CH_LAUNCHER_HID "${hid}"
        CH_LAUNCHER_FLASH_KIB "${CH_FLASH_KIB}")
    message(STATUS "Launcher ${target}: ${CH_PROFILE}, ${CH_VIDEO}, HID=${hid}, Flash=${CH_FLASH_KIB} KiB")
endfunction()

# Common is a source/interface library, not a second linked runtime or an ELF.
# Link it to one emulator target AFTER pico_sdk_init(). The emulator must not
# also compile its own FATFS/SD/input/USB implementations. Its own video/audio
# and CRT remain unchanged. This is deliberately not the high-image ABI.
function(ch_launcher_add_common target)
    cmake_parse_arguments(PARSE_ARGV 1 CH "" "PROFILE;HID" "")
    if (CH_UNPARSED_ARGUMENTS OR CH_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "Invalid Common arguments: ${ARGN}")
    endif()
    if (TARGET "${target}")
        message(FATAL_ERROR "Launcher target already exists: ${target}")
    endif()
    if (NOT COMMAND pico_generate_pio_header OR NOT TARGET pico_stdlib)
        message(FATAL_ERROR "Initialize Pico SDK before creating a Common target")
    endif()
    if (PICO_PLATFORM STREQUAL "rp2040")
        if (NOT CH_PROFILE MATCHES "^(PCp1|m2p1|m1p1)$")
            message(FATAL_ERROR "Common RP2040 requires a P1 profile; got ${CH_PROFILE}")
        endif()
    elseif (PICO_PLATFORM MATCHES "^rp2350(-arm-s)?$")
        if (NOT CH_PROFILE MATCHES "^(PCp2|PC3p2|z0p2|m2p2|m1p2)$")
            message(FATAL_ERROR "Common RP2350 requires a P2 profile; got ${CH_PROFILE}")
        endif()
    else()
        message(FATAL_ERROR "Common requires RP2040 or RP2350 ARM secure; got ${PICO_PLATFORM}")
    endif()
    string(TOUPPER "${CH_HID}" hid)
    if (hid MATCHES "^(ON|YES|TRUE|Y|1)$")
        set(hid ON)
    elseif (hid MATCHES "^(OFF|NO|FALSE|N|0)$")
        set(hid OFF)
    else()
        message(FATAL_ERROR "Specify HID explicitly (ON or OFF)")
    endif()
    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/ch_launcher/${target}")
    add_library(${target} INTERFACE)
    file(GLOB ui_sources CONFIGURE_DEPENDS "${root}/src/ui/*.c")
    file(GLOB tools_sources CONFIGURE_DEPENDS "${root}/src/tools/*.c")
    target_sources(${target} INTERFACE "${root}/src/main.cpp"
        "${root}/src/resident_services.cpp" ${ui_sources} ${tools_sources})
    target_compile_features(${target} INTERFACE c_std_11 cxx_std_17)
    target_compile_definitions(${target} INTERFACE CH_LAUNCHER_COMMON=1)
    ch_launcher_target_io(${target} INTERFACE "${root}" "${hid}" "${out}")
    ch_launcher_apply_profile(${target} "${CH_PROFILE}" INTERFACE IO_ONLY)
    message(STATUS "Launcher Common ${target}: ${CH_PROFILE}, HID=${hid} (same CRT, application video)")
endfunction()

# Pack this build's independently linked resident into a reclaimable low-flash
# section of the application. Call in the directory creating the app, before
# pico_add_extra_outputs(). Parent linker script must include the fragment
# ch_resident_bundle.ld, AFTER RAM load images and BEFORE .flash_end.
# ch_launcher_add_application_abi(app EMBED_RESIDENT) generates that layout.
function(ch_launcher_embed_resident app resident)
    if (NOT TARGET "${app}" OR NOT TARGET "${resident}" OR app STREQUAL resident)
        message(FATAL_ERROR "Expected distinct application and resident targets")
    endif()
    get_target_property(kind ${app} TYPE)
    get_target_property(is_resident ${resident} CH_LAUNCHER_RESIDENT)
    get_target_property(already ${app} CH_LAUNCHER_BUNDLED)
    if (NOT kind STREQUAL "EXECUTABLE" OR NOT is_resident OR already)
        message(FATAL_ERROR "Expected an executable and one unbundled resident target")
    endif()
    get_target_property(installable ${resident} CH_LAUNCHER_INSTALLABLE)
    if (NOT installable)
        message(FATAL_ERROR "Use INSTALLABLE to embed a resident")
    endif()
    set(pack_options --installable)
    get_target_property(profile ${resident} CH_LAUNCHER_PROFILE)
    get_target_property(video ${resident} CH_LAUNCHER_VIDEO)
    get_target_property(hid ${resident} CH_LAUNCHER_HID)
    get_target_property(flash_kib ${resident} CH_LAUNCHER_FLASH_KIB)
    if (hid)
        set(hid 1)
    else()
        set(hid 0)
    endif()
    if (NOT flash_kib MATCHES "^(1024|2048|4096|8192|16384)$")
        message(FATAL_ERROR "Unsupported bundle FLASH_KIB: ${flash_kib}")
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/ch_launcher/${app}/bundle")
    set(tool "${root}/tools/resident_bundle.py")
    set(blob "${out}/resident.bundle")
    set(assembly "${out}/resident_bundle.S")
    set(fragment "${root}/cmake/ch_resident_bundle.ld")
    add_custom_command(OUTPUT "${assembly}" "${blob}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${out}"
        COMMAND ${Python3_EXECUTABLE} "${tool}" pack
            --elf "$<TARGET_FILE:${resident}>" --bundle "${blob}" --assembly "${assembly}"
            --profile "${profile}" --video "${video}" --hid "${hid}" --flash-kib "${flash_kib}" ${pack_options}
        DEPENDS ${resident} "${tool}"
        VERBATIM)
    set_source_files_properties("${assembly}" PROPERTIES GENERATED TRUE OBJECT_DEPENDS "${blob}")
    target_sources(${app} PRIVATE "${assembly}")
    target_link_options(${app} PRIVATE "LINKER:-L,${root}/cmake")
    set_property(TARGET ${app} APPEND PROPERTY LINK_DEPENDS "${fragment}" "${tool}")
    add_custom_command(TARGET ${app} POST_BUILD
        COMMAND ${Python3_EXECUTABLE} "${tool}" verify --elf "$<TARGET_FILE:${app}>" --bundle "${blob}"
        VERBATIM)
    # Use the same profile/video identifiers at runtime as in the packed header.
    set(profiles m1p2 m2p2 z0p2 PCp2 m1p1 m2p1 PCp1 PC3p2)
    set(videos HDMI VGA TV TV-SOFT TFT-ST7789 TFT-ILI9341 VGA-HDMI)
    list(FIND profiles "${profile}" profile_id)
    list(FIND videos "${video}" video_id)
    if (profile_id LESS 0 OR video_id LESS 0)
        message(FATAL_ERROR "Unknown embedded resident profile or video")
    endif()
    math(EXPR profile_id "${profile_id} + 1")
    math(EXPR video_id "${video_id} + 1")
    target_compile_definitions(${app} PRIVATE CH_EMBEDDED_RESIDENT=1
        CH_EMBEDDED_PROFILE=${profile_id} CH_EMBEDDED_VIDEO=${video_id}
        CH_EMBEDDED_FLAGS=${hid} PICO_FLASH_SIZE_BYTES=16777216)
    set_property(TARGET ${app} PROPERTY CH_LAUNCHER_BUNDLED TRUE)
endfunction()

# A low app with its own CRT and menu advertises the existing ABI v1 page.
# Reserve the entire final page of its first sector, after SDK boot metadata
# and before reset/code. Keep the parent's selected flash/ram layout intact.
function(ch_launcher_add_application_abi app)
    cmake_parse_arguments(PARSE_ARGV 1 CH "EMBED_RESIDENT" "LINKER_SCRIPT" "")
    if (CH_UNPARSED_ARGUMENTS OR CH_KEYWORDS_MISSING_VALUES OR NOT TARGET "${app}")
        message(FATAL_ERROR "Invalid application ABI arguments")
    endif()
    if (CH_EMBED_RESIDENT AND CH_LINKER_SCRIPT)
        message(FATAL_ERROR "Embedded activation requires the default linker layout")
    endif()
    if (NOT CH_LINKER_SCRIPT)
        set(CH_LINKER_SCRIPT "${PICO_LINKER_SCRIPT_PATH}/memmap_default.ld")
    endif()
    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/ch_launcher/${app}/abi")
    file(MAKE_DIRECTORY "${out}")
    file(READ "${CH_LINKER_SCRIPT}" script)
    set(anchor "        KEEP (*(.reset))")
    string(FIND "${script}" "${anchor}" position)
    if (position LESS 0)
        message(FATAL_ERROR "Application linker script has no SDK reset anchor")
    endif()
    string(REPLACE "${anchor}" "        . = ORIGIN(FLASH) + 0xf00;
        __ch_app_abi_start = .;
        KEEP(*(.ch_app_abi))
        __ch_app_abi_end = .;
        ASSERT(__ch_app_abi_end - __ch_app_abi_start == 32, \"invalid application ABI\");
        . = ORIGIN(FLASH) + 0x1000;
${anchor}" script "${script}")
    if (CH_EMBED_RESIDENT)
        if (NOT PICO_PLATFORM MATCHES "^(rp2040|rp2350(-arm-s)?)$")
            message(FATAL_ERROR "Embedded activation requires the default RP2040 or RP2350 ARM linker layout")
        endif()
        set(anchor "    .flash_end : {")
        string(FIND "${script}" "${anchor}" position)
        if (position LESS 0)
            message(FATAL_ERROR "Application linker script has no SDK flash end anchor")
        endif()
        string(REPLACE "${anchor}" "    INCLUDE ch_resident_bundle.ld
${anchor}" script "${script}")
    endif()
    file(WRITE "${out}/memmap.ld" "${script}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CH_LINKER_SCRIPT}")
    pico_set_linker_script(${app} "${out}/memmap.ld")
    target_sources(${app} PRIVATE "${root}/src/launcher_app_abi.S")
endfunction()
