#include <assert.h>
#include <stdlib.h>
#if defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#endif
#include "../service/cpu-id-cli.h"

static int fixture[2][4];
static unsigned calls;
static void fake_query(int out[4], int leaf)
{
    assert(leaf >= 0 && leaf <= 1 && (unsigned)leaf == calls++);
    memcpy(out, fixture[leaf], sizeof(fixture[leaf]));
}

#if defined(__i386__) || defined(__x86_64__)
static void host_query(int out[4], int leaf)
{
    unsigned a, b, c, d;
    __cpuid_count((unsigned)leaf, 0, a, b, c, d);
    out[0] = (int)a; out[1] = (int)b; out[2] = (int)c; out[3] = (int)d;
}
#endif

int main(void)
{
    VDEV_CPU_ID id;
    FILE *f;
    char result[192] = {0};
    fixture[0][0] = 1;
    fixture[0][1] = 0x756e6547; fixture[0][2] = 0x6c65746e; fixture[0][3] = 0x49656e69;
    fixture[1][0] = 0x000b06a2; fixture[1][3] = 0x30;
    assert(vdev_query_cpu_id(fake_query, &id) && calls == 2);
    assert(strcmp(id.vendor, "GenuineIntel") == 0);
    assert(id.family == 6 && id.model == 186 && id.stepping == 2 && id.tsc && id.msr);
    f = tmpfile();
    assert(f && vdev_print_cpu_id(f, &id));
    rewind(f);
    assert(fread(result, 1, sizeof(result)-1, f) > 0);
    assert(strcmp(result, "Vendor: GenuineIntel\nFamily: 6\nModel: 186\nStepping: 2\n"
                          "TSC support: Yes\nMSR support: Yes\n") == 0);
    assert(fclose(f) == 0);
    fixture[0][1] = 0x68747541; fixture[0][2] = 0x444d4163; fixture[0][3] = 0x69746e65;
    fixture[1][0] = 0x00a20f11; fixture[1][3] = 0x20;
    calls = 0;
    assert(vdev_query_cpu_id(fake_query, &id) && calls == 2);
    assert(strcmp(id.vendor, "AuthenticAMD") == 0);
    assert(id.family == 25 && id.model == 33 && id.stepping == 1 && !id.tsc && id.msr);
    fixture[1][0] = 0x000b06a2; fixture[1][3] = 0x10;
    calls = 0;
    assert(vdev_query_cpu_id(fake_query, &id));
    assert(id.family == 6 && id.model == 10 && id.tsc && !id.msr);
    fixture[0][0] = 0;
    calls = 0;
    assert(!vdev_query_cpu_id(fake_query, &id) && calls == 1 && id.model == 10);
#if defined(__i386__) || defined(__x86_64__)
    assert(vdev_query_cpu_id(host_query, &id));
    assert(vdev_print_cpu_id(stdout, &id));
#endif
    puts("PASS: CPUID CLI vendor order, Intel/AMD decoding, output, feature bits and missing leaf 1");
    return 0;
}
