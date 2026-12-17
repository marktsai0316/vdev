#pragma once

/* An ordinary memory byte, not an I/O port mapping. No address is accepted. */
#define VDEV_SIM_RESET 0xA0U
#define VDEV_SIM_MASK  0x0FU

#if defined(_MSC_VER)
#define VDEV_SIM_INLINE __inline
#else
#define VDEV_SIM_INLINE inline
#endif
static VDEV_SIM_INLINE int vdev_sim_write(unsigned char *reg, unsigned char nibble)
{
    if (!reg || nibble > VDEV_SIM_MASK) return 0;
    *reg = (unsigned char)((*reg & ~VDEV_SIM_MASK) | nibble);
    return 1;
}
#undef VDEV_SIM_INLINE
