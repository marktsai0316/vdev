#pragma once
#include <stdint.h>

#define VDEV_WMBB_ARG_COUNT 3U
typedef struct {
    uint16_t Type;
    uint16_t Length;
    uint32_t Value;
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

/* V1 整數固定 4 bytes；Size 只計參數區，完整緩衝區另計。 */
static VDEV_WMBB_INLINE VDEV_WMBB_INPUT vdev_wmbb_input(uint32_t signature, uint16_t integer_type)
{
    VDEV_WMBB_INPUT input = {
        signature, { 'W', 'M', 'B', 'B' }, (uint32_t)(VDEV_WMBB_ARG_COUNT * sizeof(VDEV_WMBB_ARGUMENT)),
        VDEV_WMBB_ARG_COUNT,
        {{integer_type, 4, 1}, {integer_type, 4, 2}, {integer_type, 4, 3}}
    };
    return input;
}
#undef VDEV_WMBB_INLINE
