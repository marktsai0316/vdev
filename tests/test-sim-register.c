#include <assert.h>
#include <stdio.h>
#include "../common/sim_register.h"

int main(void)
{
    unsigned char r = VDEV_SIM_RESET;
    assert(r == 0xA0);
    assert(!vdev_sim_write(0, 0));
    /* 窮舉所有起始值與輸入值，檢查保留位元及失敗時的狀態。 */
    for (unsigned before=0; before<256U; ++before) {
        for (unsigned val=0; val<256U; ++val) {
            r = (unsigned char)before;
            if (val <= VDEV_SIM_MASK) {
                assert(vdev_sim_write(&r, (unsigned char)val));
                assert(r == ((before & ~VDEV_SIM_MASK) | val));
            } else {
                assert(!vdev_sim_write(&r, (unsigned char)val));
                assert(r == before);
            }
        }
    }
    puts("PASS: all 65536 register/value pairs; reserved bits remain unchanged");
    return 0;
}
