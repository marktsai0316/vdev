#pragma once
#include <stddef.h>
#include <stdint.h>

/* 真實硬體只讀 IA32_TSC；不接收外部提供的 MSR index。 */
#define VDEV_MSR_TSC_INDEX 0x10U
#define VDEV_MSR_BYTES 8U
#define VDEV_CPUID_TSC_MSR_MASK ((1U << 4) | (1U << 5))

#if defined(_MSC_VER)
#define VDEV_MSR_INLINE __inline
#else
#define VDEV_MSR_INLINE inline
#endif

static VDEV_MSR_INLINE int vdev_tsc_vendor_ok(uint32_t max_leaf, uint32_t ebx,
                                              uint32_t edx, uint32_t ecx)
{
    /* CPUID leaf 0 以 EBX、EDX、ECX 的順序回傳 GenuineIntel。 */
    return max_leaf >= 1U && ebx == 0x756e6547U &&
           edx == 0x49656e69U && ecx == 0x6c65746eU;
}

static VDEV_MSR_INLINE int vdev_tsc_features_ok(uint32_t leaf1_edx)
{
    return (leaf1_edx & VDEV_CPUID_TSC_MSR_MASK) == VDEV_CPUID_TSC_MSR_MASK;
}

static VDEV_MSR_INLINE int vdev_msr_lengths_ok(int simulated_write,
                                              size_t input, size_t output)
{
    return simulated_write ? input == VDEV_MSR_BYTES && output == 0
                           : input == 0 && output == VDEV_MSR_BYTES;
}
#undef VDEV_MSR_INLINE
