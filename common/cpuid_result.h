#pragma once
#include <stddef.h>
#include <stdint.h>

/* 每一組固定以 EAX、EBX、ECX、EDX 排列；沒有輸入 leaf 或 subleaf。 */
typedef struct _VDEV_CPUID_RESULT {
    uint32_t Leaf0[4];
    uint32_t Leaf1[4];
} VDEV_CPUID_RESULT;
#define VDEV_CPUID_RESULT_BYTES 32U

#if defined(_MSC_VER)
#define VDEV_CPUID_INLINE __inline
#else
#define VDEV_CPUID_INLINE inline
#endif
static VDEV_CPUID_INLINE int vdev_cpuid_lengths_ok(size_t input, size_t output)
{
    return input == 0 && output == VDEV_CPUID_RESULT_BYTES;
}
#undef VDEV_CPUID_INLINE
