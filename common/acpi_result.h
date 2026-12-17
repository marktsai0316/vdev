#pragma once
#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER)
#define VDEV_INLINE __inline
#else
#define VDEV_INLINE inline
#endif

/* 逐位元組組合小端序整數，不依賴緩衝區的對齊方式。 */
static VDEV_INLINE uint32_t vdev_le32(const unsigned char *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
           ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/* ACPI_EVAL_OUTPUT_BUFFER V1: 12-byte header, one ULONG integer argument. */
static VDEV_INLINE int vdev_parse_result(const unsigned char *b, size_t n,
                                    uint32_t signature, unsigned integer_type,
                                    uint32_t *value)
{
    /* 只接受完整的 20 位元組格式；檢查失敗時不改呼叫端的輸出值。 */
    if (!b || !value || n < 20) return 0;
    if (vdev_le32(b) != signature || vdev_le32(b + 4) != 20U ||
        vdev_le32(b + 8) != 1U ||
        ((unsigned)b[12] | ((unsigned)b[13] << 8)) != integer_type ||
        b[14] != 4U || b[15] != 0U) return 0;
    *value = vdev_le32(b + 16);
    return 1;
}

#undef VDEV_INLINE
