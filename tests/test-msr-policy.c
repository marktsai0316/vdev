#include <assert.h>
#include <stdio.h>
/* 主機測試使用 Windows CTL_CODE 的位元配置，不需 WDK。 */
#define CTL_CODE(device, function, method, access) \
    (((unsigned)(device) << 16) | ((access) << 14) | ((function) << 2) | (method))
#define METHOD_BUFFERED 0U
#define FILE_READ_ACCESS 1U
#define FILE_WRITE_ACCESS 2U
#define VDEV_QEMU_MSR
#include "../common/protocol.h"
#include "../common/msr_policy.h"
#include "../common/cpuid_result.h"

int main(void)
{
    const VDEV_MSR_HW_RULE *rule = vdev_msr_find_hw_rule(VDEV_IOCTL_MSR_TSC_READ);
    assert(rule && rule->index == 0x10U && rule->access == VDEV_MSR_READ_ONLY);
    assert(rule->cpu_gate == VDEV_MSR_CPU_INTEL_TSC);
    assert(!vdev_msr_find_hw_rule(VDEV_IOCTL_MSR_SIM_READ));
    assert(!vdev_msr_find_hw_rule(VDEV_IOCTL_MSR_SIM_WRITE));
    assert(!vdev_msr_find_hw_rule(VDEV_IOCTL_MSR_TSC_READ ^ (1U << 16)));
    assert(!vdev_msr_hw_lengths_ok(NULL, 0, 8));
    for (unsigned fn = 0; fn < 4096; ++fn)
        for (unsigned access = 0; access < 4; ++access)
            for (unsigned method = 0; method < 4; ++method) {
                const unsigned ioctl = CTL_CODE(0x8001U, fn, method, access);
                assert((vdev_msr_find_hw_rule(ioctl) != NULL) ==
                       (fn == 0x805U && access == FILE_READ_ACCESS && method == METHOD_BUFFERED));
            }
    for (size_t input = 0; input <= 16; ++input)
        for (size_t output = 0; output <= 16; ++output)
            assert(vdev_msr_hw_lengths_ok(rule, input, output) == (input == 0 && output == 8));
    assert(!vdev_msr_hw_lengths_ok(rule, 0, SIZE_MAX));
    puts("PASS: 65536 IOCTL variants checked; exactly one hardware MSR operation approved");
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
