include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/LauncherProfiles.cmake")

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
        "${d}/nespad/nespad.cpp" ${usb_sources})
    target_include_directories(${target} ${scope} "${root}/src"
        "${d}/fatfs" "${d}/sdcard" "${d}/nespad")
    target_link_libraries(${target} ${scope} pico_runtime pico_stdlib hardware_pio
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
# have already initialized Pico SDK for the same RP2350 ARM secure platform.
# Image packing is optional via ch_launcher_embed_resident; no cross-CRT calls.
# PROFILE is the existing board wiring profile, not PICO_BOARD.
function(ch_launcher_add_resident target)
    cmake_parse_arguments(PARSE_ARGV 1 CH "HIGH_VECTORS;RESET_STUB;PRE_CRT;PRE_CRT_MENU;INSTALLABLE" "PROFILE;VIDEO;HID;FLASH_KIB" "")
    if (CH_UNPARSED_ARGUMENTS OR CH_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "Invalid launcher target arguments: ${ARGN}")
    endif()
    # Installation is explicit and always uses the complete tested chain.
    if (CH_INSTALLABLE)
        set(CH_HIGH_VECTORS ON)
        set(CH_RESET_STUB ON)
        set(CH_PRE_CRT ON)
        set(CH_PRE_CRT_MENU ON)
    endif()
    if (CH_PRE_CRT_MENU AND NOT CH_PRE_CRT)
        message(FATAL_ERROR "PRE_CRT_MENU requires PRE_CRT")
    endif()
    if (CH_PRE_CRT AND NOT CH_RESET_STUB)
        message(FATAL_ERROR "PRE_CRT requires the tested RESET_STUB path")
    endif()
    if (CH_RESET_STUB AND NOT CH_HIGH_VECTORS)
        message(FATAL_ERROR "RESET_STUB requires the tested HIGH_VECTORS path")
    endif()
    if (TARGET "${target}")
        message(FATAL_ERROR "Launcher target already exists: ${target}")
    endif()
    if (NOT COMMAND pico_set_linker_script OR NOT TARGET pico_stdlib)
        message(FATAL_ERROR "Initialize Pico SDK before creating a launcher target")
    endif()
    if (NOT PICO_PLATFORM MATCHES "^rp2350(-arm-s)?$")
        message(FATAL_ERROR "Resident launcher currently requires RP2350 ARM secure; got ${PICO_PLATFORM}")
    endif()
    if (NOT CH_PROFILE MATCHES "^(PCp2|z0p2|m2p2|m1p2)$")
        message(FATAL_ERROR "Unknown launcher profile: ${CH_PROFILE}")
    endif()
    if (NOT CH_VIDEO MATCHES "^(HDMI|VGA|TV|TV-SOFT|TFT-ST7789|TFT-ILI9341)$")
        message(FATAL_ERROR "Unknown launcher video mode: ${CH_VIDEO}")
    endif()
    if (CH_PROFILE STREQUAL "PCp2" AND NOT CH_VIDEO STREQUAL "HDMI")
        message(FATAL_ERROR "PCp2 requires HDMI")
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
        set(CH_FLASH_KIB 4096)
    endif()
    if (NOT CH_FLASH_KIB MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "FLASH_KIB must be a positive integer")
    endif()

    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(d "${root}/drivers")
    set(out "${CMAKE_CURRENT_BINARY_DIR}/ch_launcher/${target}")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${root}/src/*.cpp" "${root}/src/*.c")
    add_executable(${target} ${sources})
    if (CH_HIGH_VECTORS)
        # Explicitly opt in; no change to the SDK reset entry or low header.
        target_sources(${target} PRIVATE
            "${root}/boot2/resident_high_vectors.S"
            "${root}/boot2/resident_high_vectors.c")
        target_compile_definitions(${target} PRIVATE
            CH_EXPERIMENTAL_HIGH_VECTORS=1
            PICO_RUNTIME_SKIP_INIT_INSTALL_RAM_VECTOR_TABLE=1)
    endif()
    # Keep the normal boot layout unless this target explicitly opts in.
    set(CH_BOOT_VECTOR_INPUT "KEEP(*(.vectors))")
    set(CH_HIGH_SDK_VECTOR_INPUT "")
    if (CH_RESET_STUB)
        target_sources(${target} PRIVATE "${root}/boot2/resident_reset_stub.S")
        target_compile_definitions(${target} PRIVATE
            PICO_CRT0_INCLUDE_PICOBIN_ENTRY_POINT_ITEM=0
            PICO_CRT0_INCLUDE_PICOBIN_VECTOR_TABLE_ITEM=0)
        set(CH_BOOT_VECTOR_INPUT "KEEP(*(.ch_boot_vectors))")
        set(CH_HIGH_SDK_VECTOR_INPUT ". = ALIGN(512); KEEP(*(.vectors))")
        set_property(TARGET ${target} PROPERTY CH_LAUNCHER_EXPERIMENTAL_RESET_STUB TRUE)
    endif()
    if (CH_INSTALLABLE)
        target_compile_definitions(${target} PRIVATE CH_INSTALLABLE_RESIDENT=1)
        set_property(TARGET ${target} PROPERTY CH_LAUNCHER_INSTALLABLE TRUE)
    endif()
    if (CH_PRE_CRT)
        target_compile_definitions(${target} PRIVATE CH_EXPERIMENTAL_PRE_CRT=1)
    endif()
    if (CH_PRE_CRT_MENU)
        target_compile_definitions(${target} PRIVATE CH_EXPERIMENTAL_PRE_CRT_MENU=1)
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
    target_compile_definitions(${target} PRIVATE PICO_FLASH_SIZE_BYTES=16777216 FLASH_SIZE=${CH_FLASH_KIB})
    if (CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE
            -Wno-error=suggest-attribute=format -Wno-error=cast-qual
            -Wno-error=unused-parameter -Wno-error=conversion -Wno-error=format=
            -Wno-error=sign-compare -Wno-error=missing-field-initializers
            -Wno-error=switch -Wno-error=implicit-fallthrough=
            -Wno-error=stringop-truncation -Wno-error=restrict -w)
    endif()
    target_link_options(${target} PRIVATE -Xlinker --print-memory-usage)
    file(MAKE_DIRECTORY "${out}")
    configure_file("${root}/memmap.ld.in" "${out}/memmap.ld" @ONLY)
    pico_set_linker_script(${target} "${out}/memmap.ld")
    pico_set_program_name(${target} "RetroPico Launcher")
    pico_set_program_version(${target} "test")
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
    if (NOT PICO_PLATFORM MATCHES "^rp2350(-arm-s)?$")
        message(FATAL_ERROR "Common currently requires RP2350 ARM secure; got ${PICO_PLATFORM}")
    endif()
    if (NOT CH_PROFILE MATCHES "^(PCp2|z0p2|m2p2|m1p2)$")
        message(FATAL_ERROR "Unknown launcher profile: ${CH_PROFILE}")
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
    get_target_property(experimental ${resident} CH_LAUNCHER_EXPERIMENTAL_RESET_STUB)
    get_target_property(installable ${resident} CH_LAUNCHER_INSTALLABLE)
    set(pack_options)
    if (installable)
        list(APPEND pack_options --installable)
    elseif (experimental)
        message(FATAL_ERROR "Use INSTALLABLE, not standalone RESET_STUB, to embed a reset hook")
    endif()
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
    set_property(TARGET ${app} PROPERTY CH_LAUNCHER_BUNDLED TRUE)
endfunction()
