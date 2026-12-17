#include <assert.h>
#include <stdio.h>
#include "../common/msr_policy.h"
#include "../common/cpuid_result.h"

int main(void)
{
    const uint32_t ebx = 0x756e6547U, edx = 0x49656e69U, ecx = 0x6c65746eU;
    assert(VDEV_MSR_TSC_INDEX == 0x10U && VDEV_MSR_BYTES == 8U);
    assert(vdev_tsc_vendor_ok(1, ebx, edx, ecx));
    assert(!vdev_tsc_vendor_ok(0, ebx, edx, ecx));
    assert(!vdev_tsc_vendor_ok(1, ebx, ecx, edx));
    assert(!vdev_tsc_vendor_ok(1, 0x68747541U, 0x69746e65U, 0x444d4163U));
    for (unsigned bits = 0; bits < 64; ++bits)
        assert(vdev_tsc_features_ok(bits) == (bits >= 48));
    for (size_t input = 0; input <= 16; ++input) {
        for (size_t output = 0; output <= 16; ++output) {
            assert(vdev_msr_lengths_ok(0, input, output) == (input == 0 && output == 8));
            assert(vdev_msr_lengths_ok(1, input, output) == (input == 8 && output == 0));
        }
    }
    assert(!vdev_msr_lengths_ok(0, 0, SIZE_MAX));
    assert(!vdev_msr_lengths_ok(1, SIZE_MAX, 0));
    assert(sizeof(VDEV_CPUID_RESULT) == VDEV_CPUID_RESULT_BYTES);
    for (size_t input = 0; input <= 33; ++input)
        for (size_t output = 0; output <= 33; ++output)
            assert(vdev_cpuid_lengths_ok(input, output) == (input == 0 && output == 32));
    puts("PASS: CPUID uses a fixed 32-byte output and no input");
    puts("PASS: Intel vendor and TSC/MSR feature gates; strict 64-bit buffer policy");
    return 0;
}
