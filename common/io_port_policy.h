#pragma once
#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER)
#define VDEV_IO_INLINE __inline
#else
#define VDEV_IO_INLINE inline
#endif

#define VDEV_IO_SIM_PORT_COUNT 65536U
#define VDEV_IO_SIM_READ_INPUT_BYTES 2U
#define VDEV_IO_SIM_WRITE_INPUT_BYTES 3U
#define VDEV_IO_SIM_READ_OUTPUT_BYTES 1U

/* 獨立的 RAM 表，每個 16-bit 埠對應一個位元組，沒有硬體指令。 */
static VDEV_IO_INLINE int vdev_io_sim_lengths_ok(int write, size_t in_len, size_t out_len)
{
    return write ? in_len == VDEV_IO_SIM_WRITE_INPUT_BYTES && out_len == 0
                 : in_len == VDEV_IO_SIM_READ_INPUT_BYTES && out_len == VDEV_IO_SIM_READ_OUTPUT_BYTES;
}

static VDEV_IO_INLINE unsigned vdev_io_sim_index(const uint8_t *input)
{
    return (unsigned)input[0] | ((unsigned)input[1] << 8);
}

static VDEV_IO_INLINE int vdev_io_sim_access(uint8_t *ports, int write,
                                              const uint8_t *input, size_t in_len,
                                              uint8_t *output, size_t out_len)
{
    unsigned port;
    if (!ports || !input || (!write && !output) ||
        !vdev_io_sim_lengths_ok(write, in_len, out_len)) return 0;
    port = vdev_io_sim_index(input);
    if (write) ports[port] = input[2];
    else output[0] = ports[port]; /* 先解析索引，支援輸入輸出共用緩衝區。 */
    return 1;
}

#if defined(VDEV_QEMU_PORT80)
typedef enum { VDEV_IO_HW_FIXED_WRITE = 1 } VDEV_IO_HW_ACTION;
typedef struct {
    uint32_t ioctl;
    uint16_t port;
    uint8_t width_bytes;
    uint8_t value;
    VDEV_IO_HW_ACTION action;
} VDEV_IO_HW_RULE;

/* 硬體白名單只比對完整 IOCTL；不接收位址、寬度或值。 */
static const VDEV_IO_HW_RULE VdevIoHwAllowlist[] = {
    { VDEV_IOCTL_DEBUG80, VDEV_QEMU_POST_PORT, 1, VDEV_QEMU_POST_MARKER,
      VDEV_IO_HW_FIXED_WRITE }
};

static VDEV_IO_INLINE const VDEV_IO_HW_RULE *vdev_io_find_hw_rule(uint32_t ioctl)
{
    for (size_t i = 0; i < sizeof(VdevIoHwAllowlist) / sizeof(VdevIoHwAllowlist[0]); ++i)
        if (VdevIoHwAllowlist[i].ioctl == ioctl) return &VdevIoHwAllowlist[i];
    return NULL;
}
#endif
#undef VDEV_IO_INLINE
