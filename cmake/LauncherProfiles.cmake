include_guard(GLOBAL)

# Existing standalone pin maps. A profile is selected by the caller, not
# inferred from global options or from the SDK board name (pico2 is ambiguous).
function(ch_launcher_apply_profile target profile)
    if (profile STREQUAL "PCp2")
        # Pin mapping matches DnCraptor/murmulator-os2, PICO_PC configuration.
        target_compile_definitions(${target} PRIVATE
            PICO_PC=1

            HDMI_BASE_PIN=12

            SDCARD_SPI_BUS=spi0
            SDCARD_PIN_SPI0_MISO=4
            SDCARD_PIN_SPI0_SCK=6
            SDCARD_PIN_SPI0_MOSI=7
            SDCARD_PIN_SPI0_CS=22

            # Optional external PS/2 keyboard
            KBD_CLOCK_PIN=0
            KBD_DATA_PIN=1

            # Optional NES gamepads on UEXT1 (DATA2 = DATA + 1)
            NES_GPIO_CLK=5
            NES_GPIO_LAT=9
            NES_GPIO_DATA=20

            DEP_EXT="PCp2"
        )
    elseif (profile STREQUAL "z0p2")
        target_compile_definitions(${target} PRIVATE
            ZERO2=1

            # VGA 8 pins starts from pin:
            VGA_BASE_PIN=32

            # HDMI 8 pins starts from pin:
            HDMI_BASE_PIN=32

            # TFT
            TFT_CS_PIN=12
            TFT_RST_PIN=14
            TFT_LED_PIN=15
            TFT_DC_PIN=16
            TFT_DATA_PIN=18
            TFT_CLK_PIN=19

            # SDCARD
            SDCARD_SPI_BUS=spi1
            SDCARD_PIN_SPI0_SCK=30
            SDCARD_PIN_SPI0_MOSI=31
            SDCARD_PIN_SPI0_MISO=40
            SDCARD_PIN_SPI0_CS=43

            # PS2 keyboard
            KBD_CLOCK_PIN=2
            KBD_DATA_PIN=3

            # NES Gamepad
            NES_GPIO_CLK=4
            NES_GPIO_LAT=5
            NES_GPIO_DATA=7

            DEP_EXT="z0p2"
        )
    elseif (profile STREQUAL "m2p2")
        target_compile_definitions(${target} PRIVATE

            # VGA 8 pins starts from pin:
            VGA_BASE_PIN=12

            # HDMI 8 pins starts from pin:
            HDMI_BASE_PIN=12

            # TFT
            TFT_CS_PIN=12
            TFT_RST_PIN=14
            TFT_LED_PIN=15
            TFT_DC_PIN=16
            TFT_DATA_PIN=18
            TFT_CLK_PIN=19

            # SDCARD
            SDCARD_PIN_SPI0_CS=5
            SDCARD_PIN_SPI0_SCK=6
            SDCARD_PIN_SPI0_MOSI=7
            SDCARD_PIN_SPI0_MISO=4

            # PS2 keyboard
            KBD_CLOCK_PIN=2
            KBD_DATA_PIN=3

            # NES Gamepad
            NES_GPIO_CLK=20
            NES_GPIO_LAT=21
            NES_GPIO_DATA=26

            DEP_EXT="m2p2"
        )
    elseif (profile STREQUAL "m1p2")
        target_compile_definitions(${target} PRIVATE

            # VGA 8 pins starts from pin:
            VGA_BASE_PIN=6

            # HDMI 8 pins starts from pin:
            HDMI_BASE_PIN=6

            # TFT
            TFT_CS_PIN=6
            TFT_RST_PIN=8
            TFT_LED_PIN=9
            TFT_DC_PIN=10
            TFT_DATA_PIN=12
            TFT_CLK_PIN=13

            # SDCARD
            SDCARD_PIN_SPI0_SCK=2
            SDCARD_PIN_SPI0_MOSI=3
            SDCARD_PIN_SPI0_MISO=4
            SDCARD_PIN_SPI0_CS=5

            # PS2 keyboard
            KBD_CLOCK_PIN=0
            KBD_DATA_PIN=1

            # NES Gamepad
            NES_GPIO_CLK=14
            NES_GPIO_LAT=15
            NES_GPIO_DATA=16

            DEP_EXT="m1p2"
        )
    else()
        message(FATAL_ERROR "Unknown launcher profile: ${profile}")
    endif()
endfunction()
