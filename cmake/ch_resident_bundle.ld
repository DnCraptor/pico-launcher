/* Include inside SECTIONS, after all initialized RAM load images and before
 * the SDK .flash_end section. The parent must provide the FLASH region. */
.ch_resident_bundle : {
    . = ALIGN(4096);
    __ch_resident_bundle_start__ = .;
    KEEP(*(.ch_resident_bundle))
    __ch_resident_bundle_end__ = .;
} > FLASH
ASSERT(ADDR(.ch_resident_bundle) == __ch_resident_bundle_start__, "bundle alignment")
ASSERT((__ch_resident_bundle_start__ & 4095) == 0, "bundle start alignment")
ASSERT((__ch_resident_bundle_end__ & 4095) == 0, "bundle end alignment")
ASSERT(__ch_resident_bundle_end__ > __ch_resident_bundle_start__, "missing resident bundle")
