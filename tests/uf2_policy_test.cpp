#include "../src/uf2_policy.h"
#include <cassert>

using namespace uf2_policy;

int main() {
    for (unsigned n = 20; n <= 24; ++n) {
        const uint32_t size = 1u << n;
        const uint32_t limit = size - reserved_size;
        assert(capacity(0xef, 0x40, n) == size);
        assert(classify(xip_base, 256, family_present, family_rp2040, size, family_rp2040) == action::program);
        assert(classify(xip_base, 256, family_present, family_arm_s, size, family_rp2040) == action::reject);
        assert(classify(xip_base + zero_offset, 256, family_present, family_rp2040, size, family_rp2040) == action::reserved);
        assert(classify(xip_base + xip_size - 256, 256, family_present, family_absolute, size, family_rp2040) == action::reject);
        assert(classify(xip_base, 256, family_present, family_arm_s, size) == action::program);
        assert(classify(xip_base + limit - 256, 256, family_present, family_arm_s, size) == action::program);
        const auto boundary = classify(xip_base + limit, 256, family_present, family_arm_s, size);
        assert(boundary == (size == xip_size ? action::reserved : action::reject));
        assert(classify(xip_base + zero_offset, 256, family_present, family_arm_s, size) == action::reserved);
        assert(classify(xip_base + xip_size - 256, 256, family_present, family_absolute, size) == action::skip);
        assert(classify(xip_base + xip_size - 256, 256, family_present, family_arm_s, size) == action::reserved);
        assert(classify(xip_base + xip_size, 256, family_present, family_arm_s, size) == action::reject);
        assert(classify(xip_base + 1, 256, family_present, family_arm_s, size) == action::reject);
        assert(classify(xip_base, 512, family_present, family_arm_s, size) == action::reject);
        assert(classify(xip_base, 256, family_present, 0xe48bff56u, size) == action::reject);
        if (size < xip_size)
            assert(classify(xip_base + size, 256, family_present, family_arm_s, size) == action::reject);
    }
    assert(capacity(0xff, 0xff, 0xff) == 0);
    assert(capacity(0xef, 0x40, 0x19) == 0);
    assert(classify(xip_base, 256, 0, 0, 0) == action::reject);
    ch_launcher_abi_v1 abi{CH_LAUNCHER_MAGIC0, CH_LAUNCHER_MAGIC1,
        CH_LAUNCHER_ABI_VERSION, sizeof(ch_launcher_abi_v1), CH_LAUNCHER_CAP_MENU, 0, 0, 0};
    assert(valid_abi(abi));
    abi.version++;
    assert(!valid_abi(abi));
    abi.version--;
    abi.size--;
    assert(!valid_abi(abi));
    abi.size++;
    abi.magic1 = 0;
    assert(!valid_abi(abi));
}
