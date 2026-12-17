#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef void (*VDEV_CPUID_QUERY)(int regs[4], int leaf);

typedef struct _VDEV_CPU_ID {
    char vendor[13];
    unsigned family;
    unsigned model;
    unsigned stepping;
    unsigned tsc;
    unsigned msr;
} VDEV_CPU_ID;

static int vdev_query_cpu_id(VDEV_CPUID_QUERY query, VDEV_CPU_ID *id)
{
    static const unsigned order[] = {1, 3, 2}; /* EBX、EDX、ECX */
    int regs[4];
    VDEV_CPU_ID result = {0};
    unsigned base_family;
    uint32_t signature;

    query(regs, 0);
    if ((uint32_t)regs[0] < 1U) return 0;
    for (unsigned word = 0; word < 3U; ++word) {
        uint32_t part = (uint32_t)regs[order[word]];
        for (unsigned byte = 0; byte < 4U; ++byte) {
            unsigned ch = (unsigned)((part >> (byte * 8U)) & 0xffU);
            result.vendor[word * 4U + byte] = ch >= 32U && ch <= 126U ? (char)ch : '?';
        }
    }

    query(regs, 1);
    signature = (uint32_t)regs[0];
    base_family = (signature >> 8) & 0xfU;
    result.family = base_family;
    result.model = (signature >> 4) & 0xfU;
    result.stepping = signature & 0xfU;
    /* AMD 在 Base Family 0xF 才使用延伸欄位；Intel Family 6 也使用 Extended Model。 */
    if (base_family == 0xfU) result.family += (signature >> 20) & 0xffU;
    if (base_family == 0xfU ||
        (base_family == 6U && strcmp(result.vendor, "AuthenticAMD") != 0))
        result.model |= ((signature >> 16) & 0xfU) << 4;
    result.tsc = ((uint32_t)regs[3] >> 4) & 1U;
    result.msr = ((uint32_t)regs[3] >> 5) & 1U;
    *id = result;
    return 1;
}

static int vdev_print_cpu_id(FILE *out, const VDEV_CPU_ID *id)
{
    return fprintf(out, "Vendor: %s\nFamily: %u\nModel: %u\nStepping: %u\n"
                        "TSC support: %s\nMSR support: %s\n",
                   id->vendor, id->family, id->model, id->stepping,
                   id->tsc ? "Yes" : "No", id->msr ? "Yes" : "No") >= 0;
}
