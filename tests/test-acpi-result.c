#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../common/acpi_result.h"
#include "../common/wmbb_input.h"

int main(void)
{
    const uint32_t sig = UINT32_C(0x41424344);
    /* 建立已知正確的 ACPI 整數回傳，再逐一檢查截短及欄位損毀。 */
    const unsigned char good[20] = {
        0x44,0x43,0x42,0x41, 20,0,0,0, 1,0,0,0, 0,0,4,0, 42,0,0,0
    };
    unsigned char bad[20];
    uint32_t value = 0;
    assert(vdev_parse_result(good,sizeof(good),sig,0,&value) && value == 42);
    /* 解析應拒絕不完整資料，且不能覆蓋原有輸出值。 */
    for (size_t n=0; n<20; ++n) {
        value = 99;
        assert(!vdev_parse_result(good,n,sig,0,&value) && value == 99);
    }
    for (size_t i=0; i<16; ++i) {
        value = 99;
        memcpy(bad,good,20);
        bad[i] ^= 1;
        assert(!vdev_parse_result(bad,20,sig,0,&value) && value == 99);
    }
    assert(!vdev_parse_result(NULL,20,sig,0,&value));
    assert(!vdev_parse_result(good,20,sig,0,NULL));
    /* 檢查 WMBB V1 封裝的實際位元組，以及回傳整數 0 和非整數拒絕。 */
    const VDEV_WMBB_INPUT in = vdev_wmbb_input(sig, 0);
    const unsigned char expected[] = {
        0x44,0x43,0x42,0x41, 'W','M','B','B', 24,0,0,0, 3,0,0,0,
        0,0,4,0,1,0,0,0, 0,0,4,0,2,0,0,0, 0,0,4,0,3,0,0,0
    };
    assert(offsetof(VDEV_WMBB_INPUT, Args) == 16);
    assert(sizeof(in) == sizeof(expected) && memcmp(&in,expected,sizeof(in)) == 0);
    memcpy(bad,good,sizeof(bad));
    bad[16] = 0;
    assert(vdev_parse_result(bad,sizeof(bad),sig,0,&value) && value == 0);
    bad[12] = 1;
    value = 99;
    assert(!vdev_parse_result(bad,sizeof(bad),sig,0,&value) && value == 99);
    puts("PASS: WMBB fixed arguments, 24-byte argument area, 40-byte input and strict integer reply");
    puts("PASS: valid UINT32; rejects truncation, corrupt headers and null arguments");
    return 0;
}
