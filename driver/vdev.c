#include <ntddk.h>
#include <wdf.h>
#include <acpiioct.h>
#include "../common/protocol.h"
#include "../common/acpi_result.h"
#include "../common/sim_register.h"

/* KMDF 進入點、PnP 裝置新增，以及 IOCTL 請求處理常式。 */
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD VdevAdd;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL VdevIoctl;

/* 每個裝置各自保存一個模擬暫存器；不會存取實體 I/O Port。 */
typedef struct _VDEV_CONTEXT {
    UCHAR SimRegister;
} VDEV_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(VDEV_CONTEXT, VdevGetContext)

static const GUID VdevInterface = VDEV_GUID_INIT;

/* 在編譯時確認 WDK 的 ACPI 結構配置符合回傳資料解析器的預期。 */
C_ASSERT(FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) == 12);
C_ASSERT(FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) == 4);
C_ASSERT(sizeof(ULONG) == sizeof(uint32_t));

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, VdevAdd);
    return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES,
                           &config, WDF_NO_HANDLE);
}

NTSTATUS VdevAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    NTSTATUS status;
    WDFDEVICE device;
    WDF_IO_QUEUE_CONFIG queue;
    WDF_OBJECT_ATTRIBUTES attrs, deviceAttrs;
    UNREFERENCED_PARAMETER(driver);

    /* 讓透過裝置命名空間開啟的請求也套用裝置安全描述元。 */
    WdfDeviceInitSetCharacteristics(init, FILE_DEVICE_SECURE_OPEN, TRUE);
    WdfDeviceInitSetDeviceType(init, 0x8001);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&deviceAttrs, VDEV_CONTEXT);
    status = WdfDeviceCreate(&init, &deviceAttrs, &device);
    if (!NT_SUCCESS(status)) return status;
    VdevGetContext(device)->SimRegister = VDEV_SIM_RESET;

    /* 順序處理請求以避免模擬值的讀寫交錯；在 PASSIVE_LEVEL 執行。 */
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.EvtIoDeviceControl = VdevIoctl;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ExecutionLevel = WdfExecutionLevelPassive;
    status = WdfIoQueueCreate(device, &queue, &attrs, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) return status;
    return WdfDeviceCreateDeviceInterface(device, &VdevInterface, NULL);
}

/* The default queue is sequential: reads and writes of the lab byte are serialized. */
static VOID VdevSimIoctl(WDFDEVICE device, WDFREQUEST request, size_t out_len,
                         size_t in_len, ULONG code)
{
    VDEV_CONTEXT *ctx = VdevGetContext(device);
    PVOID buffer;
    NTSTATUS status;
    ULONG_PTR transferred = 0;

    /* 讀取不帶輸入，且輸出必須恰好為一個位元組。 */
    if (code == VDEV_IOCTL_SIM_READ) {
        if (in_len != 0) {
            WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
            return;
        }
        if (out_len != sizeof(UCHAR)) {
            WdfRequestComplete(request, out_len == 0 ? STATUS_BUFFER_TOO_SMALL
                                                     : STATUS_INVALID_PARAMETER);
            return;
        }
        status = WdfRequestRetrieveOutputBuffer(request, sizeof(UCHAR), &buffer, NULL);
        if (NT_SUCCESS(status)) {
            *(UCHAR *)buffer = ctx->SimRegister;
            transferred = sizeof(UCHAR);
        }
    } else {
        /* 寫入不回傳資料；輸入的高四位元須為 0，原值的高四位元不變。 */
        if (in_len != sizeof(UCHAR) || out_len != 0) {
            WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
            return;
        }
        status = WdfRequestRetrieveInputBuffer(request, sizeof(UCHAR), &buffer, NULL);
        if (NT_SUCCESS(status) && !vdev_sim_write(&ctx->SimRegister, *(const UCHAR *)buffer))
            status = STATUS_INVALID_PARAMETER;
    }
    WdfRequestCompleteWithInformation(request, status, transferred);
}

VOID VdevIoctl(WDFQUEUE queue, WDFREQUEST request, size_t out_len,
               size_t in_len, ULONG code)
{
    NTSTATUS status;
    PVOID destination;
    ACPI_EVAL_INPUT_BUFFER input = {0};
    struct { ACPI_EVAL_OUTPUT_BUFFER value; UCHAR spare[32]; } reply = {0};
    WDF_MEMORY_DESCRIPTOR in_desc, out_desc;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR returned = 0;
    uint32_t reading;

    /* 模擬請求不走 ACPI；其餘只接受既定的讀取 IOCTL。 */
    if (code == VDEV_IOCTL_SIM_READ || code == VDEV_IOCTL_SIM_WRITE) {
        VdevSimIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len, code);
        return;
    }
    if (code != VDEV_IOCTL_READ) {
        WdfRequestComplete(request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
    if (in_len != 0) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    if (out_len < sizeof(reading)) {
        WdfRequestComplete(request, STATUS_BUFFER_TOO_SMALL);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(request, sizeof(reading), &destination, NULL);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }

    /* 同步呼叫固定的 GTMP 方法，設定 3 秒逾時；不接受自訂方法名稱。 */
    input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(input.MethodName, "GTMP", 4);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in_desc, &input, sizeof(input));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&out_desc, &reply, sizeof(reply));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&options, WDF_REL_TIMEOUT_IN_SEC(3));
    status = WdfIoTargetSendIoctlSynchronously(
        WdfDeviceGetIoTarget(WdfIoQueueGetDevice(queue)), NULL, IOCTL_ACPI_EVAL_METHOD,
        &in_desc, &out_desc, &options, &returned);
    if (NT_SUCCESS(status)) {
        /* 先確認回傳長度與 ACPI 整數格式，再把數值複製給呼叫端。 */
        if (returned > sizeof(reply) ||
            !vdev_parse_result((const unsigned char *)&reply, (size_t)returned,
                               ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE,
                               ACPI_METHOD_ARGUMENT_INTEGER, &reading)) {
            status = STATUS_DEVICE_PROTOCOL_ERROR;
        } else {
            RtlCopyMemory(destination, &reading, sizeof(reading));
            WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(reading));
            return;
        }
    }
    WdfRequestComplete(request, status);
}
