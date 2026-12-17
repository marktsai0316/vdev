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
/* 以完整 IOCTL 查表。權限或傳輸方式位元不同，也不是已核准的操作。 */
typedef enum { VDEV_MSR_READ_ONLY = 1 } VDEV_MSR_ACCESS;
typedef enum { VDEV_MSR_CPU_INTEL_TSC = 1 } VDEV_MSR_CPU_GATE;
typedef struct {
    uint32_t ioctl;
    uint32_t index;
    VDEV_MSR_ACCESS access;
    VDEV_MSR_CPU_GATE cpu_gate;
    size_t input_bytes;
    size_t output_bytes;
} VDEV_MSR_HW_RULE;

/* 呼叫前須先載入 Windows IOCTL 定義及 protocol.h。 */
static const VDEV_MSR_HW_RULE VdevMsrHwAllowlist[] = {
    { VDEV_IOCTL_MSR_TSC_READ, VDEV_MSR_TSC_INDEX, VDEV_MSR_READ_ONLY,
      VDEV_MSR_CPU_INTEL_TSC, 0, VDEV_MSR_BYTES }
};

static VDEV_MSR_INLINE const VDEV_MSR_HW_RULE *vdev_msr_find_hw_rule(uint32_t ioctl)
{
    for (size_t i = 0; i < sizeof(VdevMsrHwAllowlist) / sizeof(VdevMsrHwAllowlist[0]); ++i)
        if (VdevMsrHwAllowlist[i].ioctl == ioctl) return &VdevMsrHwAllowlist[i];
    return NULL;
}

static VDEV_MSR_INLINE int vdev_msr_hw_lengths_ok(const VDEV_MSR_HW_RULE *rule,
                                                 size_t input, size_t output)
{
    return rule && input == rule->input_bytes && output == rule->output_bytes;
}
#undef VDEV_MSR_INLINE
