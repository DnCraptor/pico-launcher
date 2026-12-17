#include "resident_psram_probe.h"
#include "pico.h"

#if PICO_RP2350
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/structs/io_bank0.h"
#include "hardware/structs/pads_bank0.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/sysinfo.h"

#if !defined(CH_PSRAM_CS_A) || !defined(CH_PSRAM_CS_B)
#error "Resident RP2350 profile must provide both PSRAM CS1 pins"
#endif

/* QMI direct mode blocks flash XIP. Do not call anything in flash, or use
 * flash-resident constants, between enabling and disabling it. */
static __force_inline bool wait_direct(uint32_t mask, uint32_t expected) {
    for (unsigned i = 0; i < 100000u; ++i)
        if ((qmi_hw->direct_csr & mask) == expected) return true;
    return false;
}

static __force_inline void deselect_delay(void) {
    for (volatile unsigned i = 0; i < 64u; ++i) { }
}

static bool __no_inline_not_in_flash_func(read_psram_id)(void) {
    const uint32_t control = (30u << QMI_DIRECT_CSR_CLKDIV_LSB) | QMI_DIRECT_CSR_EN_BITS;
    const uint32_t saved = qmi_hw->direct_csr;
    const uint32_t selected = QMI_DIRECT_CSR_ASSERT_CS0N_BITS | QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    if (saved & (QMI_DIRECT_CSR_EN_BITS | selected))
        return false;
    bool found = false;
    qmi_hw->direct_csr = control;
    if (!wait_direct(QMI_DIRECT_CSR_BUSY_BITS, 0)) goto done;
    /* No stale RX data may contribute to a positive identification. */
    for (unsigned i = 0; i < 8u && !(qmi_hw->direct_csr & QMI_DIRECT_CSR_RXEMPTY_BITS); ++i)
        (void)qmi_hw->direct_rx;
    if (!(qmi_hw->direct_csr & QMI_DIRECT_CSR_RXEMPTY_BITS)) goto done;

    for (unsigned attempt = 0; attempt < 3u && !found; ++attempt) {
        /* As in Game Boy's tested probe, leave QPI mode after a warm reset.
         * No reset-memory command, write or mapped read is performed. */
        qmi_hw->direct_csr = control | QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
        qmi_hw->direct_tx = QMI_DIRECT_TX_NOPUSH_BITS | QMI_DIRECT_TX_OE_BITS |
            (QMI_DIRECT_TX_IWIDTH_VALUE_Q << QMI_DIRECT_TX_IWIDTH_LSB) | 0xf5u;
        if (!wait_direct(QMI_DIRECT_CSR_BUSY_BITS | QMI_DIRECT_CSR_TXEMPTY_BITS,
                         QMI_DIRECT_CSR_TXEMPTY_BITS)) goto done;
        qmi_hw->direct_csr = control;
        deselect_delay();

        qmi_hw->direct_csr = control | QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
        uint8_t mfid = 0, kgd = 0;
        for (unsigned i = 0; i < 6; ++i) {
            qmi_hw->direct_tx = i == 0 ? 0x9fu : i < 4 ? 0u : 0xffu;
            if (!wait_direct(QMI_DIRECT_CSR_BUSY_BITS | QMI_DIRECT_CSR_TXEMPTY_BITS,
                             QMI_DIRECT_CSR_TXEMPTY_BITS) ||
                !wait_direct(QMI_DIRECT_CSR_RXEMPTY_BITS, 0)) goto done;
            const uint8_t v = (uint8_t)qmi_hw->direct_rx;
            if (i == 4u) mfid = v;
            if (i == 5u) kgd = v;
        }
        qmi_hw->direct_csr = control;
        deselect_delay();
        // Same KGD detection as pico-gameboy (the good-die byte is 5Dh).
        found = kgd == 0x5du || mfid == 0x5du;
    }
done:
    qmi_hw->direct_csr = control; // deassert both chip selects
    qmi_hw->direct_csr = saved & (QMI_DIRECT_CSR_CLKDIV_BITS |
        QMI_DIRECT_CSR_AUTO_CS0N_BITS | QMI_DIRECT_CSR_AUTO_CS1N_BITS);
    return found;
}

bool ch_resident_psram_probe(void) {
    const uint pin = (sysinfo_hw->package_sel & SYSINFO_PACKAGE_SEL_BITS)
        ? CH_PSRAM_CS_A : CH_PSRAM_CS_B;
    const uint32_t ints = save_and_disable_interrupts();
    const uint32_t ctrl = io_bank0_hw->io[pin].ctrl;
    const uint32_t pad = pads_bank0_hw->io[pin];
    gpio_set_function(pin, GPIO_FUNC_XIP_CS1);
    const bool found = read_psram_id();
    // Restore the profile's GPIO state even on an absent chip or timeout.
    io_bank0_hw->io[pin].ctrl = ctrl;
    pads_bank0_hw->io[pin] = pad;
    restore_interrupts(ints);
    return found;
}
#else
bool ch_resident_psram_probe(void) {
    return false;
}
#endif
