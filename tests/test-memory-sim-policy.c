#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../common/memory_sim_policy.h"

static void le32(uint8_t *out, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(v >> (i * 8));
}

int main(void)
{
    uint8_t ram[VDEV_MEM_SIM_BYTES];
    uint8_t input[VDEV_MEM_SIM_REQUEST_BYTES];
    uint32_t offset = 0, len = 0;
    vdev_mem_sim_init(ram);
    assert(ram[0] == 0 && ram[1] == 1 && ram[256] == 1 && ram[4095] == 0xf0);
    for (uint32_t start = 0; start <= VDEV_MEM_SIM_BYTES; ++start) {
        le32(input, start);
        for (uint32_t count = 0; count <= VDEV_MEM_SIM_MAX_READ + 1; ++count) {
            const int valid = count > 0 && count <= VDEV_MEM_SIM_MAX_READ &&
                              start + count <= VDEV_MEM_SIM_BYTES;
            le32(input + 4, count);
            assert(vdev_mem_sim_read_range(input, sizeof(input), count, &offset, &len) == valid);
            if (valid) assert(offset == start && len == count);
        }
    }
    le32(input, UINT32_MAX); le32(input + 4, 2);
    assert(!vdev_mem_sim_read_range(input, sizeof(input), 2, &offset, &len));
    le32(input, 0); le32(input + 4, UINT32_MAX);
    assert(!vdev_mem_sim_read_range(input, sizeof(input), SIZE_MAX, &offset, &len));
    le32(input + 4, 2);
    assert(!vdev_mem_sim_read_range(input, sizeof(input)-1, 2, &offset, &len));
    assert(!vdev_mem_sim_read_range(input, sizeof(input)+1, 2, &offset, &len));
    assert(!vdev_mem_sim_read_range(input, sizeof(input), 1, &offset, &len));
    assert(!vdev_mem_sim_read_range(input, sizeof(input), 3, &offset, &len));
    assert(!vdev_mem_sim_read_range(NULL, sizeof(input), 2, &offset, &len));
    uint8_t saved[VDEV_MEM_SIM_BYTES];
    uint8_t write[VDEV_MEM_SIM_REQUEST_BYTES + VDEV_MEM_SIM_MAX_WRITE + 1] = {0};
    memcpy(saved, ram, sizeof(saved));
    le32(write, 4095); le32(write + 4, 2);
    assert(!vdev_mem_sim_write(ram, write, 10, 0));
    le32(write, UINT32_MAX);
    assert(!vdev_mem_sim_write(ram, write, 10, 0));
    le32(write, 0); le32(write + 4, UINT32_MAX);
    assert(!vdev_mem_sim_write(ram, write, SIZE_MAX, 0));
    assert(!vdev_mem_sim_write(ram, write, 10, 0));
    le32(write + 4, 2);
    assert(!vdev_mem_sim_write(ram, write, 9, 0));
    assert(!vdev_mem_sim_write(ram, write, 11, 0));
    assert(!vdev_mem_sim_write(ram, write, 10, 1));
    assert(!vdev_mem_sim_write(ram, NULL, 10, 0));
    le32(write + 4, 0);
    assert(!vdev_mem_sim_write(ram, write, 8, 0));
    le32(write + 4, VDEV_MEM_SIM_MAX_WRITE + 1);
    assert(!vdev_mem_sim_write(ram, write, sizeof(write), 0));
    assert(memcmp(ram, saved, sizeof(saved)) == 0);

    le32(write, VDEV_MEM_SIM_BYTES - VDEV_MEM_SIM_MAX_WRITE);
    le32(write + 4, VDEV_MEM_SIM_MAX_WRITE);
    memset(write + VDEV_MEM_SIM_REQUEST_BYTES, 0x5A, VDEV_MEM_SIM_MAX_WRITE);
    assert(vdev_mem_sim_write(ram, write, sizeof(write) - 1, 0));
    assert(vdev_mem_sim_read_range(write, VDEV_MEM_SIM_REQUEST_BYTES, VDEV_MEM_SIM_MAX_WRITE,
                                   &offset, &len));
    assert(memcmp(ram + offset, write + VDEV_MEM_SIM_REQUEST_BYTES, len) == 0);
    assert(memcmp(ram, saved, offset) == 0);
    memcpy(write + VDEV_MEM_SIM_REQUEST_BYTES, saved + offset, len);
    assert(vdev_mem_sim_write(ram, write, sizeof(write) - 1, 0));
    assert(memcmp(ram, saved, sizeof(saved)) == 0);
    puts("PASS: simulated memory write/read/restore and rejected requests do not mutate RAM");
    puts("PASS: all in-range memory offsets, length limits, overflow and exact buffers");
    return 0;
}
