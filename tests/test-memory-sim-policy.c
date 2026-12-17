#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../common/memory_sim_policy.h"

int main(void)
{
    uint8_t ram[VDEV_MEM_SIM_BYTES];
    uint8_t input[VDEV_MEM_SIM_REQUEST_BYTES];
    uint32_t offset = 0, len = 0;
    vdev_mem_sim_init(ram);
    assert(ram[0] == 0 && ram[1] == 1 && ram[256] == 1 && ram[4095] == 0xf0);
    for (uint32_t start = 0; start <= VDEV_MEM_SIM_BYTES; ++start) {
        for (uint32_t count = 0; count <= VDEV_MEM_SIM_MAX_READ + 1; ++count) {
            const int valid = count > 0 && count <= VDEV_MEM_SIM_MAX_READ &&
                              start + count <= VDEV_MEM_SIM_BYTES;
            vdev_mem_sim_make_header(input, start, count);
            assert(vdev_mem_sim_read_range(input, sizeof(input), count, &offset, &len) == valid);
            if (valid) assert(offset == start && len == count);
        }
    }
    vdev_mem_sim_make_header(input, UINT64_MAX, 2);
    assert(!vdev_mem_sim_read_range(input, sizeof(input), 2, &offset, &len));
    vdev_mem_sim_make_header(input, 0, UINT32_MAX);
    assert(!vdev_mem_sim_read_range(input, sizeof(input), SIZE_MAX, &offset, &len));
    vdev_mem_sim_make_header(input, 0, 2);
    assert(!vdev_mem_sim_read_range(input, sizeof(input)-1, 2, &offset, &len));
    assert(!vdev_mem_sim_read_range(input, sizeof(input)+1, 2, &offset, &len));
    assert(!vdev_mem_sim_read_range(input, sizeof(input), 1, &offset, &len));
    assert(!vdev_mem_sim_read_range(input, sizeof(input), 3, &offset, &len));
    assert(!vdev_mem_sim_read_range(NULL, sizeof(input), 2, &offset, &len));
    uint8_t saved[VDEV_MEM_SIM_BYTES];
    uint8_t write[VDEV_MEM_SIM_REQUEST_BYTES + VDEV_MEM_SIM_MAX_WRITE + 1] = {0};
    memcpy(saved, ram, sizeof(saved));
    vdev_mem_sim_make_header(write, 4095, 2);
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 2, 0));
    vdev_mem_sim_make_header(write, UINT64_MAX, 2);
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 2, 0));
    vdev_mem_sim_make_header(write, 0, UINT32_MAX);
    assert(!vdev_mem_sim_write(ram, write, SIZE_MAX, 0));
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 2, 0));
    vdev_mem_sim_make_header(write, 0, 2);
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 1, 0));
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 3, 0));
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 2, 1));
    assert(!vdev_mem_sim_write(ram, NULL, VDEV_MEM_SIM_REQUEST_BYTES + 2, 0));
    vdev_mem_sim_make_header(write, 0, 0);
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 0, 0));
    vdev_mem_sim_make_header(write, 0, VDEV_MEM_SIM_MAX_WRITE + 1);
    assert(!vdev_mem_sim_write(ram, write, sizeof(write), 0));
    /* 低 32-bit 看似合法；高位非零時，讀寫都不能截斷後放行。 */
    const uint8_t high[] = {1,0,0,0, 1,0,0,0, 2,0,0,0, 0x5a,0x5a};
    vdev_mem_sim_make_header(input, UINT64_C(0x100000001), 2);
    assert(sizeof(input) == 12 && memcmp(input, high, sizeof(input)) == 0);
    assert(!vdev_mem_sim_read_range(high, sizeof(input), 2, &offset, &len));
    assert(!vdev_mem_sim_write(ram, high, sizeof(high), 0));
    vdev_mem_sim_make_header(write, UINT64_C(0x8000000000000000), 2);
    assert(!vdev_mem_sim_read_range(write, sizeof(input), 2, &offset, &len));
    assert(!vdev_mem_sim_write(ram, write, VDEV_MEM_SIM_REQUEST_BYTES + 2, 0));

    /* 舊 8-byte 標頭：舊 WRITE 補到合法新長度，仍必須因高位非零被拒絕。 */
    const uint8_t old_read[] = {1,0,0,0, 4,0,0,0};
    const uint8_t old_write[] = {1,0,0,0, 8,0,0,0, 4,0,0,0, 0x5a,0x5a,0x5a,0x5a};
    assert(!vdev_mem_sim_read_range(old_read, sizeof(old_read), 4, &offset, &len));
    assert(!vdev_mem_sim_write(ram, old_write, sizeof(old_write), 0));
    assert(memcmp(ram, saved, sizeof(saved)) == 0);

    vdev_mem_sim_make_header(write, VDEV_MEM_SIM_BYTES - VDEV_MEM_SIM_MAX_WRITE,
                             VDEV_MEM_SIM_MAX_WRITE);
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
