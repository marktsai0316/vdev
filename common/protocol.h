#pragma once
/* Include after ntddk.h or windows.h + winioctl.h. */
/* 驅動程式與服務共用的介面契約；未知 IOCTL 專供拒絕測試。 */
#define VDEV_SERVICE_NAME L"VdevReader"
#define VDEV_EXPECTED_VALUE 42UL
#define VDEV_IOCTL_READ CTL_CODE(0x8001, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)
#define VDEV_IOCTL_TEST_UNKNOWN CTL_CODE(0x8001, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)
/* Lab-only buffered operations on one in-memory byte; no register selector. */
/* 讀、寫分別要求控制代碼相應的存取權；不接受任何埠位址。 */
#define VDEV_IOCTL_SIM_READ CTL_CODE(0x8001, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)
#define VDEV_IOCTL_SIM_WRITE CTL_CODE(0x8001, 0x803, METHOD_BUFFERED, FILE_WRITE_ACCESS)
/* 此 GUID 用於註冊及列舉同一個 VDEV 裝置介面。 */
#if defined(VDEV_QEMU_PORT80)
/* VM 專用：不接受位址、數值或其他輸入；僅允許可寫入的裝置 handle。 */
#define VDEV_IOCTL_DEBUG80 CTL_CODE(0x8001, 0x804, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define VDEV_QEMU_POST_PORT 0x80U
#define VDEV_QEMU_POST_MARKER 0xD7U
#endif
#if defined(VDEV_QEMU_MSR)
/* 唯讀固定的 TSC；另有獨立的 64-bit 軟體模擬值，兩者不共用資料。 */
#define VDEV_IOCTL_MSR_TSC_READ CTL_CODE(0x8001, 0x805, METHOD_BUFFERED, FILE_READ_ACCESS)
#define VDEV_IOCTL_MSR_SIM_READ CTL_CODE(0x8001, 0x806, METHOD_BUFFERED, FILE_READ_ACCESS)
#define VDEV_IOCTL_MSR_SIM_WRITE CTL_CODE(0x8001, 0x807, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#endif
#if defined(VDEV_QEMU_CPUID)
#define VDEV_IOCTL_CPUID_READ CTL_CODE(0x8001, 0x808, METHOD_BUFFERED, FILE_READ_ACCESS)
#endif
#define VDEV_GUID_INIT {0xe6574096,0x019b,0x4e2c,{0x8a,0x4b,0x4c,0x4c,0xdd,0x65,0xdc,0x85}}
