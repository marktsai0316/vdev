#pragma once
/* Include after ntddk.h or windows.h + winioctl.h. */
#define VDEV_SERVICE_NAME L"VdevReader"
#define VDEV_EXPECTED_VALUE 42UL
#define VDEV_IOCTL_READ CTL_CODE(0x8001, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)
#define VDEV_IOCTL_TEST_UNKNOWN CTL_CODE(0x8001, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)
/* Lab-only buffered operations on one in-memory byte; no register selector. */
#define VDEV_IOCTL_SIM_READ CTL_CODE(0x8001, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)
#define VDEV_IOCTL_SIM_WRITE CTL_CODE(0x8001, 0x803, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define VDEV_GUID_INIT {0xe6574096,0x019b,0x4e2c,{0x8a,0x4b,0x4c,0x4c,0xdd,0x65,0xdc,0x85}}
