#pragma once
#include "acpi_result.h"

#define VDEV_WMBB_ARG_COUNT 3U
#define VDEV_WMBB_BUFFER_BYTES 4U
#define VDEV_WMBB_REPLY_BYTES 20U
typedef struct {
    uint16_t Type;
    uint16_t Length;
    uint8_t Data[VDEV_WMBB_BUFFER_BYTES];
} VDEV_WMBB_ARGUMENT;
typedef struct {
    uint32_t Signature;
    uint8_t MethodName[4];
    uint32_t Size;
    uint32_t Count;
    VDEV_WMBB_ARGUMENT Args[VDEV_WMBB_ARG_COUNT];
} VDEV_WMBB_INPUT;

#if defined(_MSC_VER)
#define VDEV_WMBB_INLINE __inline
#else
#define VDEV_WMBB_INLINE inline
#endif

static const uint8_t VdevWmbbProbe[VDEV_WMBB_BUFFER_BYTES] = {0x11, 0x22, 0x33, 0x44};

/* 兩個 Integer 和一個 Buffer 各占 8 bytes；Size 只計參數區。 */
static VDEV_WMBB_INLINE VDEV_WMBB_INPUT vdev_wmbb_input(uint32_t signature, uint16_t integer_type, uint16_t buffer_type)
{
    VDEV_WMBB_INPUT input = {
        signature, { 'W', 'M', 'B', 'B' }, (uint32_t)(VDEV_WMBB_ARG_COUNT * sizeof(VDEV_WMBB_ARGUMENT)),
        VDEV_WMBB_ARG_COUNT,
        {{integer_type, 4, {0, 0, 0, 0}}, {integer_type, 4, {1, 0, 0, 0}},
         {buffer_type, VDEV_WMBB_BUFFER_BYTES, {0}}}
    };
    size_t i;
    for (i = 0; i < VDEV_WMBB_BUFFER_BYTES; ++i) input.Args[2].Data[i] = VdevWmbbProbe[i];
    return input;
}

/* V1 回傳只接受一個等長且內容正確的 Buffer，不接受舊版 Integer。 */
static VDEV_WMBB_INLINE int vdev_wmbb_reply_valid(const unsigned char *b, size_t n,
                                                uint32_t signature, uint16_t buffer_type)
{
    size_t i;
    if (!b || n != VDEV_WMBB_REPLY_BYTES ||
        vdev_le32(b) != signature || vdev_le32(b + 4) != VDEV_WMBB_REPLY_BYTES ||
        vdev_le32(b + 8) != 1U ||
        ((unsigned)b[12] | ((unsigned)b[13] << 8)) != buffer_type ||
        b[14] != VDEV_WMBB_BUFFER_BYTES || b[15] != 0U) return 0;
    for (i = 0; i < VDEV_WMBB_BUFFER_BYTES; ++i)
        if (b[16 + i] != VdevWmbbProbe[i]) return 0;
    return 1;
}
#undef VDEV_WMBB_INLINE
