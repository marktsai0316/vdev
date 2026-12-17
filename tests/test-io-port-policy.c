#include <assert.h>
#include <stdio.h>

#define CTL_CODE(device, function, method, access) \
    (((unsigned)(device) << 16) | ((access) << 14) | ((function) << 2) | (method))
#define METHOD_BUFFERED 0U
#define FILE_READ_ACCESS 1U
#define FILE_WRITE_ACCESS 2U
#define VDEV_QEMU_PORT80
#define VDEV_QEMU_IO_SIM
#include "../common/protocol.h"
#include "../common/io_port_policy.h"

static uint8_t ports[VDEV_IO_SIM_PORT_COUNT];
static uint8_t second[VDEV_IO_SIM_PORT_COUNT];

int main(void)
{
    const VDEV_IO_HW_RULE *rule = vdev_io_find_hw_rule(VDEV_IOCTL_DEBUG80);
    assert(rule && rule->port == 0x80U && rule->value == 0xD7U &&
           rule->width_bytes == 1 && rule->action == VDEV_IO_HW_FIXED_WRITE);
    assert(!vdev_io_find_hw_rule(VDEV_IOCTL_IO_SIM_READ));
    assert(!vdev_io_find_hw_rule(VDEV_IOCTL_IO_SIM_WRITE));
    for (unsigned fn = 0; fn < 4096; ++fn)
        for (unsigned access = 0; access < 4; ++access)
            for (unsigned method = 0; method < 4; ++method)
                assert((vdev_io_find_hw_rule(CTL_CODE(0x8001U, fn, method, access)) != NULL) ==
                       (fn == 0x804U && access == FILE_WRITE_ACCESS && method == METHOD_BUFFERED));

    for (unsigned shift = 0; shift <= 8; shift += 8) {
        for (unsigned p = 0; p < VDEV_IO_SIM_PORT_COUNT; ++p) {
            const uint8_t req[] = {(uint8_t)p, (uint8_t)(p >> 8), (uint8_t)(p >> shift)};
            assert(vdev_io_sim_access(ports, 1, req, sizeof(req), NULL, 0));
        }
        for (unsigned p = 0; p < VDEV_IO_SIM_PORT_COUNT; ++p) {
            uint8_t req[] = {(uint8_t)p, (uint8_t)(p >> 8)};
            uint8_t got = 255;
            assert(vdev_io_sim_access(second, 0, req, sizeof(req), &got, 1) && got == 0);
            assert(vdev_io_sim_access(ports, 0, req, sizeof(req), req, 1));
            assert(req[0] == (uint8_t)(p >> shift));
        }
    }
    const uint8_t invalid[] = {255, 255, 0};
    assert(!vdev_io_sim_access(ports, 1, invalid, 2, NULL, 0));
    assert(!vdev_io_sim_access(ports, 1, invalid, SIZE_MAX, NULL, 0));
    assert(!vdev_io_sim_access(ports, 0, invalid, 2, NULL, 1));
    assert(!vdev_io_sim_access(ports, 0, invalid, 1, ports, 1));
    assert(ports[65535] == 255 && ports[0] == 0);
    puts("PASS: all 65536 simulated ports, independent device RAM, and 65536 hardware IOCTL variants");
    return 0;
}
