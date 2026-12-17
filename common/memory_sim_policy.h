#pragma once
#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER)
#define VDEV_MEM_INLINE __inline
#else
#define VDEV_MEM_INLINE inline
#endif

#define VDEV_MEM_SIM_BYTES 4096U
#define VDEV_MEM_SIM_MAX_READ 256U
#define VDEV_MEM_SIM_MAX_WRITE 256U
#define VDEV_MEM_SIM_OFFSET_BYTES 8U
#define VDEV_MEM_SIM_REQUEST_BYTES 12U

static VDEV_MEM_INLINE uint32_t vdev_mem_get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static VDEV_MEM_INLINE uint64_t vdev_mem_get_le64(const uint8_t *p)
{
    return (uint64_t)vdev_mem_get_le32(p) |
           ((uint64_t)vdev_mem_get_le32(p + 4) << 32);
}

static VDEV_MEM_INLINE void vdev_mem_sim_make_header(uint8_t *out, uint64_t offset,
                                                     uint32_t length)
{
    for (unsigned i = 0; i < VDEV_MEM_SIM_OFFSET_BYTES; ++i)
        out[i] = (uint8_t)(offset >> (8U * i));
    for (unsigned i = 0; i < 4U; ++i)
        out[VDEV_MEM_SIM_OFFSET_BYTES + i] = (uint8_t)(length >> (8U * i));
}

static VDEV_MEM_INLINE int vdev_mem_sim_read_range(const uint8_t *input, size_t in_len,
                                                   size_t out_len, uint32_t *offset,
                                                   uint32_t *length)
{
    uint64_t start;
    uint32_t size;
    if (!input || !offset || !length || in_len != VDEV_MEM_SIM_REQUEST_BYTES)
        return 0;
    start = vdev_mem_get_le64(input);
    size = vdev_mem_get_le32(input + VDEV_MEM_SIM_OFFSET_BYTES);
    /* 從緩衝區總長度做減法，不使用可溢位的 start + size。 */
    if (size == 0 || size > VDEV_MEM_SIM_MAX_READ || out_len != size ||
        start >= VDEV_MEM_SIM_BYTES || size > VDEV_MEM_SIM_BYTES - start) return 0;
    *offset = (uint32_t)start; /* 先以 64-bit 驗證，確認在 4 KiB 內才轉型。 */
    *length = size;
    return 1;
}

static VDEV_MEM_INLINE int vdev_mem_sim_write(uint8_t *ram, const uint8_t *input,
                                              size_t in_len, size_t out_len)
{
    uint64_t start;
    uint32_t size;
    if (!ram || !input || out_len != 0 || in_len <= VDEV_MEM_SIM_REQUEST_BYTES ||
        in_len > VDEV_MEM_SIM_REQUEST_BYTES + VDEV_MEM_SIM_MAX_WRITE) return 0;
    start = vdev_mem_get_le64(input);
    size = vdev_mem_get_le32(input + VDEV_MEM_SIM_OFFSET_BYTES);
    /* 全部檢查先完成，失敗時不會部分更新資料。 */
    if (size == 0 || size > VDEV_MEM_SIM_MAX_WRITE ||
        in_len - VDEV_MEM_SIM_REQUEST_BYTES != size ||
        start >= VDEV_MEM_SIM_BYTES || size > VDEV_MEM_SIM_BYTES - start) return 0;
    for (uint32_t i = 0; i < size; ++i)
        ram[(size_t)start + i] = input[VDEV_MEM_SIM_REQUEST_BYTES + i];
    return 1;
}

static VDEV_MEM_INLINE void vdev_mem_sim_init(uint8_t *ram)
{
    /* 用已知測試值初始化全部 RAM，絕不回傳未初始化的核心資料。 */
    for (size_t i = 0; i < VDEV_MEM_SIM_BYTES; ++i)
        ram[i] = (uint8_t)((i ^ (i >> 8)) & 0xffU);
}
#undef VDEV_MEM_INLINE
