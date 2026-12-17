#include <ntddk.h>
#include <wdf.h>
#include <acpiioct.h>
#include "../common/protocol.h"
#include "../common/acpi_result.h"
#include "../common/wmbb_input.h"
#include "../common/sim_register.h"
#if defined(VDEV_QEMU_MEM_SIM)
#include "../common/memory_sim_policy.h"
#endif
#if defined(VDEV_QEMU_IO_SIM) || defined(VDEV_QEMU_PORT80)
#include "../common/io_port_policy.h"
#endif
#if defined(VDEV_QEMU_MSR) || defined(VDEV_QEMU_CPUID)
#include <intrin.h>
#endif
#if defined(VDEV_QEMU_CPUID)
#if !defined(_M_AMD64)
#error The CPUID lab build requires x64.
#endif
#include "../common/cpuid_result.h"
#endif
#if defined(VDEV_QEMU_MSR)
#if !defined(_M_AMD64)
#error The MSR lab build requires x64.
#endif
#include "../common/msr_policy.h"
#endif

/* KMDF 進入點、PnP 裝置新增，以及 IOCTL 請求處理常式。 */
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD VdevAdd;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL VdevIoctl;
#if defined(VDEV_QEMU_PORT80)
#if !defined(_M_AMD64)
#error The QEMU Port 80 lab build requires x64.
#endif
EVT_WDF_DEVICE_PREPARE_HARDWARE VdevPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE VdevReleaseHardware;
#endif

/* 每個裝置各自保存模擬暫存器；選用的 VM Port 80 路徑另行處理。 */
typedef struct _VDEV_CONTEXT {
    UCHAR SimRegister;
#if defined(VDEV_QEMU_MEM_SIM)
    PUCHAR SimMemory;
#endif
#if defined(VDEV_QEMU_IO_SIM)
    PUCHAR SimIoPorts;
#endif
#if defined(VDEV_QEMU_MSR)
    ULONGLONG SimMsr;
#endif
#if defined(VDEV_QEMU_PORT80)
    PUCHAR DebugPort;
#endif
} VDEV_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(VDEV_CONTEXT, VdevGetContext)

static const GUID VdevInterface = VDEV_GUID_INIT;

/* 在編譯時確認 WDK 的 ACPI 結構配置符合回傳資料解析器的預期。 */
C_ASSERT(FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) == 12);
C_ASSERT(FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) == 4);
C_ASSERT(sizeof(ULONG) == sizeof(uint32_t));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_INPUT, Args) ==
         FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Argument));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_INPUT, Signature) ==
         FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Signature));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_INPUT, MethodName) ==
         FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, MethodName));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_INPUT, Size) ==
         FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Size));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_INPUT, Count) ==
         FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, ArgumentCount));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_ARGUMENT, Type) == FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Type));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_ARGUMENT, Length) == FIELD_OFFSET(ACPI_METHOD_ARGUMENT, DataLength));
C_ASSERT(FIELD_OFFSET(VDEV_WMBB_ARGUMENT, Data) == FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data));
C_ASSERT(sizeof(VDEV_WMBB_ARGUMENT) == (FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) + sizeof(ULONG)));
C_ASSERT(sizeof(VDEV_WMBB_INPUT) == FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Argument) +
         VDEV_WMBB_ARG_COUNT * sizeof(VDEV_WMBB_ARGUMENT));
C_ASSERT(FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Signature) == 0);
C_ASSERT(FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Length) == 4);
C_ASSERT(FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Count) == 8);
C_ASSERT(FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) == 12);
C_ASSERT(VDEV_WMBB_REPLY_BYTES == FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) +
         FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) + VDEV_WMBB_BUFFER_BYTES);

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, VdevAdd);
    return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES,
                           &config, WDF_NO_HANDLE);
}

#if defined(VDEV_QEMU_PORT80)
/* 只接受單一、恰好一個位元組的 0x80 I/O 資源；不掃描、不猜測。 */
static PCM_PARTIAL_RESOURCE_DESCRIPTOR VdevFindDebugPort(WDFCMRESLIST resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR port;
    if (WdfCmResourceListGetCount(resources) != 1) return NULL;
    port = WdfCmResourceListGetDescriptor(resources, 0);
    if (!port || port->Type != CmResourceTypePort ||
        !(port->Flags & CM_RESOURCE_PORT_IO) ||
        port->u.Port.Start.QuadPart != VDEV_QEMU_POST_PORT ||
        port->u.Port.Length != 1) return NULL;
    return port;
}

NTSTATUS VdevPrepareHardware(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    VDEV_CONTEXT *ctx = VdevGetContext(device);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR port;
    ctx->DebugPort = NULL;
    port = VdevFindDebugPort(translated);
    if (VdevFindDebugPort(raw) && port)
        ctx->DebugPort = (PUCHAR)(ULONG_PTR)port->u.Port.Start.LowPart;
    /* 沒有分配時只停用 Debug80，保留 GTMP 與模擬讀寫功能。 */
    return STATUS_SUCCESS;
}

NTSTATUS VdevReleaseHardware(WDFDEVICE device, WDFCMRESLIST translated)
{
    UNREFERENCED_PARAMETER(translated);
    VdevGetContext(device)->DebugPort = NULL;
    return STATUS_SUCCESS;
}

static VOID VdevHardwareIoIoctl(WDFDEVICE device, WDFREQUEST request,
                                size_t out_len, size_t in_len, const VDEV_IO_HW_RULE *rule)
{
    PUCHAR port = VdevGetContext(device)->DebugPort;
    if (rule->port != VDEV_QEMU_POST_PORT || rule->action != VDEV_IO_HW_FIXED_WRITE ||
        rule->width_bytes != 1 || rule->value != VDEV_QEMU_POST_MARKER) {
        WdfRequestComplete(request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
    if (in_len != 0 || out_len != 0) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    if (!port || (ULONG_PTR)port != rule->port) {
        WdfRequestComplete(request, STATUS_DEVICE_NOT_READY);
        return;
    }
    /* 直接寫固定的 POST 測試碼；不呼叫 ASL，也不以埠讀回驗證。 */
    WRITE_PORT_UCHAR(port, VDEV_QEMU_POST_MARKER);
    WdfRequestComplete(request, STATUS_SUCCESS);
}
#endif

NTSTATUS VdevAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    NTSTATUS status;
    WDFDEVICE device;
    WDF_IO_QUEUE_CONFIG queue;
    WDF_OBJECT_ATTRIBUTES attrs, deviceAttrs;
#if defined(VDEV_QEMU_IO_SIM)
    WDF_OBJECT_ATTRIBUTES simIoAttrs;
    WDFMEMORY simIoMemory;
    PVOID simIoBuffer;
#endif
#if defined(VDEV_QEMU_PORT80)
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
#endif
#if defined(VDEV_QEMU_MEM_SIM)
    WDF_OBJECT_ATTRIBUTES simMemAttrs;
    WDFMEMORY simMemObject;
    PVOID simMemBuffer;
#endif
    UNREFERENCED_PARAMETER(driver);

#if defined(VDEV_QEMU_PORT80)
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = VdevPrepareHardware;
    pnp.EvtDeviceReleaseHardware = VdevReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pnp);
#endif
    /* 讓透過裝置命名空間開啟的請求也套用裝置安全描述元。 */
    WdfDeviceInitSetCharacteristics(init, FILE_DEVICE_SECURE_OPEN, TRUE);
    WdfDeviceInitSetDeviceType(init, 0x8001);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&deviceAttrs, VDEV_CONTEXT);
    status = WdfDeviceCreate(&init, &deviceAttrs, &device);
    if (!NT_SUCCESS(status)) return status;
    VdevGetContext(device)->SimRegister = VDEV_SIM_RESET;
#if defined(VDEV_QEMU_MEM_SIM)
    WDF_OBJECT_ATTRIBUTES_INIT(&simMemAttrs);
    simMemAttrs.ParentObject = device;
    status = WdfMemoryCreate(&simMemAttrs, NonPagedPoolNx, 'mMdV',
                             VDEV_MEM_SIM_BYTES, &simMemObject, &simMemBuffer);
    if (!NT_SUCCESS(status)) return status;
    vdev_mem_sim_init(simMemBuffer);
    VdevGetContext(device)->SimMemory = simMemBuffer;
#endif
#if defined(VDEV_QEMU_IO_SIM)
    /* 裝置生命週期管理 RAM；初始化後才對外註冊裝置介面。 */
    WDF_OBJECT_ATTRIBUTES_INIT(&simIoAttrs);
    simIoAttrs.ParentObject = device;
    status = WdfMemoryCreate(&simIoAttrs, NonPagedPoolNx, 'oIdV',
                             VDEV_IO_SIM_PORT_COUNT, &simIoMemory, &simIoBuffer);
    if (!NT_SUCCESS(status)) return status;
    RtlZeroMemory(simIoBuffer, VDEV_IO_SIM_PORT_COUNT);
    VdevGetContext(device)->SimIoPorts = simIoBuffer;
#endif
#if defined(VDEV_QEMU_MSR)
    VdevGetContext(device)->SimMsr = 0;
#endif

    /* 順序處理請求以避免模擬值的讀寫交錯；在 PASSIVE_LEVEL 執行。 */
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
#if defined(VDEV_QEMU_PORT80)
    /* 僅在 D0 分派寫入請求；資源釋放前 KMDF 會停止此佇列。 */
    queue.PowerManaged = WdfTrue;
#endif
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

/* 專門處理固定的 ASL GTMP 呼叫、驗證回傳值並完成請求。 */
static VOID VdeAcpiIoctl(WDFQUEUE queue, WDFREQUEST request, size_t out_len,
                        size_t in_len)
{
    NTSTATUS status;
    PVOID destination;
    ACPI_EVAL_INPUT_BUFFER input = {0};
    struct { ACPI_EVAL_OUTPUT_BUFFER value; UCHAR spare[32]; } reply = {0};
    WDF_MEMORY_DESCRIPTOR in_desc, out_desc;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR returned = 0;
    uint32_t reading;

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

#if defined(VDEV_QEMU_MSR)
C_ASSERT(sizeof(ULONGLONG) == VDEV_MSR_BYTES);

static NTSTATUS VdevReadFixedTsc(ULONGLONG *value)
{
    int cpu[4];
    __cpuid(cpu, 0);
    if (!vdev_tsc_vendor_ok((uint32_t)cpu[0], (uint32_t)cpu[1],
                            (uint32_t)cpu[3], (uint32_t)cpu[2]))
        return STATUS_NOT_SUPPORTED;
    __cpuid(cpu, 1);
    if (!vdev_tsc_features_ok((uint32_t)cpu[3])) return STATUS_NOT_SUPPORTED;

    /* 只讀一個硬編碼的索引；若 VM 拒絕此指令，不提供替代數值。 */
    __try {
        *value = __readmsr(VDEV_MSR_TSC_INDEX);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return STATUS_NOT_SUPPORTED;
    }
    return STATUS_SUCCESS;
}

/* 硬體操作與 RAM 模擬完全分開。就算誤加規則，也只執行固定 TSC 唯讀。 */
static VOID VdevHardwareMsrIoctl(WDFREQUEST request, size_t out_len, size_t in_len,
                                 const VDEV_MSR_HW_RULE *rule)
{
    NTSTATUS status;
    PVOID buffer;
    ULONGLONG value;

    if (rule->index != VDEV_MSR_TSC_INDEX || rule->access != VDEV_MSR_READ_ONLY ||
        rule->cpu_gate != VDEV_MSR_CPU_INTEL_TSC || rule->input_bytes != 0 ||
        rule->output_bytes != sizeof(value)) {
        WdfRequestComplete(request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
    if (!vdev_msr_hw_lengths_ok(rule, in_len, out_len)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(request, sizeof(value), &buffer, NULL);
    if (NT_SUCCESS(status)) status = VdevReadFixedTsc(&value);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }
    RtlCopyMemory(buffer, &value, sizeof(value));
    WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(value));
}

static VOID VdevSimMsrIoctl(WDFDEVICE device, WDFREQUEST request,
                         size_t out_len, size_t in_len, ULONG code)
{
    VDEV_CONTEXT *ctx = VdevGetContext(device);
    const int sim_write = code == VDEV_IOCTL_MSR_SIM_WRITE;
    NTSTATUS status;
    PVOID buffer;
    ULONG_PTR transferred = 0;
    ULONGLONG value;
    if (!vdev_msr_lengths_ok(sim_write, in_len, out_len)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    if (sim_write) {
        status = WdfRequestRetrieveInputBuffer(request, sizeof(value), &buffer, NULL);
        /* 只改每個裝置的 RAM 模擬值；永遠不寫 CPU 暫存器。 */
        if (NT_SUCCESS(status)) RtlCopyMemory(&ctx->SimMsr, buffer, sizeof(value));
    } else {
        status = WdfRequestRetrieveOutputBuffer(request, sizeof(value), &buffer, NULL);
        if (NT_SUCCESS(status)) {
            value = ctx->SimMsr;
            RtlCopyMemory(buffer, &value, sizeof(value));
            transferred = sizeof(value);
        }
    }
    WdfRequestCompleteWithInformation(request, status, transferred);
}
#endif

#if defined(VDEV_QEMU_CPUID)
C_ASSERT(sizeof(VDEV_CPUID_RESULT) == VDEV_CPUID_RESULT_BYTES);

static VOID VdevCpuidIoctl(WDFREQUEST request, size_t out_len, size_t in_len)
{
    int regs[4];
    PVOID buffer;
    NTSTATUS status;
    VDEV_CPUID_RESULT result;

    if (!vdev_cpuid_lengths_ok(in_len, out_len)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(request, sizeof(result), &buffer, NULL);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }
    /* 只查固定 leaf；先確認 leaf 1 存在，不支援時不回傳部分資料。 */
    __cpuid(regs, 0);
    if ((uint32_t)regs[0] < 1U) {
        WdfRequestComplete(request, STATUS_NOT_SUPPORTED);
        return;
    }
    RtlCopyMemory(result.Leaf0, regs, sizeof(result.Leaf0));
    __cpuid(regs, 1);
    RtlCopyMemory(result.Leaf1, regs, sizeof(result.Leaf1));
    RtlCopyMemory(buffer, &result, sizeof(result));
    WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(result));
}
#endif

#if defined(VDEV_QEMU_IO_SIM)
static VOID VdevSimPortIoctl(WDFDEVICE device, WDFREQUEST request, size_t out_len,
                             size_t in_len, int write)
{
    NTSTATUS status;
    PVOID input, output = NULL;
    if (!vdev_io_sim_lengths_ok(write, in_len, out_len)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveInputBuffer(request, in_len, &input, NULL);
    if (NT_SUCCESS(status) && !write)
        status = WdfRequestRetrieveOutputBuffer(request, out_len, &output, NULL);
    if (NT_SUCCESS(status) &&
        !vdev_io_sim_access(VdevGetContext(device)->SimIoPorts, write, input, in_len, output, out_len))
        status = STATUS_INVALID_PARAMETER;
    WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? out_len : 0);
}
#endif

#if defined(VDEV_QEMU_MEM_SIM)
static VOID VdevSimMemWriteIoctl(WDFDEVICE device, WDFREQUEST request,
                                 size_t out_len, size_t in_len)
{
    NTSTATUS status;
    PVOID input;
    if (out_len != 0 || in_len <= VDEV_MEM_SIM_REQUEST_BYTES ||
        in_len > VDEV_MEM_SIM_REQUEST_BYTES + VDEV_MEM_SIM_MAX_WRITE) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveInputBuffer(request, in_len, &input, NULL);
    if (NT_SUCCESS(status) &&
        !vdev_mem_sim_write(VdevGetContext(device)->SimMemory, input, in_len, out_len))
        status = STATUS_INVALID_PARAMETER;
    WdfRequestCompleteWithInformation(request, status, 0);
}

static VOID VdevSimMemReadIoctl(WDFDEVICE device, WDFREQUEST request,
                                size_t out_len, size_t in_len)
{
    NTSTATUS status;
    PVOID input, output;
    uint32_t offset, length;
    if (in_len != VDEV_MEM_SIM_REQUEST_BYTES) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveInputBuffer(request, in_len, &input, NULL);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }
    /* METHOD_BUFFERED 的輸出可能覆蓋輸入，因此先把範圍讀到區域變數。 */
    if (!vdev_mem_sim_read_range(input, in_len, out_len, &offset, &length)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(request, length, &output, NULL);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }
    RtlCopyMemory(output, VdevGetContext(device)->SimMemory + offset, length);
    WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, length);
}
#endif

/* 固定兩個整數及一個測試 Buffer，不接受外部方法名稱、參數或路徑。 */
static VOID VdevWmbbIoctl(WDFQUEUE queue, WDFREQUEST request, size_t out_len, size_t in_len)
{
    VDEV_WMBB_INPUT input;
    struct { ACPI_EVAL_OUTPUT_BUFFER value; UCHAR spare[32]; } reply = {0};
    WDF_MEMORY_DESCRIPTOR in_desc, out_desc;
    WDF_REQUEST_SEND_OPTIONS options;
    PVOID output;
    ULONG_PTR returned = 0;
    const uint32_t result = VDEV_WMBB_EXPECTED_VALUE;
    NTSTATUS status;

    if (in_len != 0 || out_len > sizeof(result)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    if (out_len < sizeof(result)) {
        WdfRequestComplete(request, STATUS_BUFFER_TOO_SMALL);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(request, sizeof(result), &output, NULL);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }
    input = vdev_wmbb_input(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE,
                           ACPI_METHOD_ARGUMENT_INTEGER, ACPI_METHOD_ARGUMENT_BUFFER);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&in_desc, &input, sizeof(input));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&out_desc, &reply, sizeof(reply));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&options, WDF_REL_TIMEOUT_IN_SEC(3));
    status = WdfIoTargetSendIoctlSynchronously(
        WdfDeviceGetIoTarget(WdfIoQueueGetDevice(queue)), NULL, IOCTL_ACPI_EVAL_METHOD,
        &in_desc, &out_desc, &options, &returned);
    if (NT_SUCCESS(status)) {
        if (returned > sizeof(reply) ||
            !vdev_wmbb_reply_valid((const unsigned char *)&reply, (size_t)returned,
                                   ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE,
                                   ACPI_METHOD_ARGUMENT_BUFFER)) {
            status = STATUS_DEVICE_PROTOCOL_ERROR;
        } else {
            RtlCopyMemory(output, &result, sizeof(result));
            WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(result));
            return;
        }
    }
    WdfRequestComplete(request, status);
}

/* 依 IOCTL 分派請求；各處理常式負責完成自己的請求。 */
VOID VdevIoctl(WDFQUEUE queue, WDFREQUEST request, size_t out_len,
               size_t in_len, ULONG code)
{
    switch (code) {
    case VDEV_IOCTL_WMBB_READ:
        VdevWmbbIoctl(queue, request, out_len, in_len);
        return;
    case VDEV_IOCTL_READ:
        VdeAcpiIoctl(queue, request, out_len, in_len);
        return;
#if defined(VDEV_QEMU_IO_SIM)
    case VDEV_IOCTL_IO_SIM_READ:
    case VDEV_IOCTL_IO_SIM_WRITE:
        VdevSimPortIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len,
                         code == VDEV_IOCTL_IO_SIM_WRITE);
        return;
#endif
#if defined(VDEV_QEMU_MSR)
    case VDEV_IOCTL_MSR_SIM_READ:
    case VDEV_IOCTL_MSR_SIM_WRITE:
        VdevSimMsrIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len, code);
        return;
#endif
#if defined(VDEV_QEMU_CPUID)
    case VDEV_IOCTL_CPUID_READ:
        VdevCpuidIoctl(request, out_len, in_len);
        return;
#endif
#if defined(VDEV_QEMU_MEM_SIM)
    case VDEV_IOCTL_MEM_SIM_WRITE:
        VdevSimMemWriteIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len);
        return;
    case VDEV_IOCTL_MEM_SIM_READ:
        VdevSimMemReadIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len);
        return;
#endif
    case VDEV_IOCTL_SIM_READ:
    case VDEV_IOCTL_SIM_WRITE:
        VdevSimIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len, code);
        return;
    default:
#if defined(VDEV_QEMU_PORT80)
        {
            const VDEV_IO_HW_RULE *rule = vdev_io_find_hw_rule(code);
            if (rule) {
                VdevHardwareIoIoctl(WdfIoQueueGetDevice(queue), request, out_len, in_len, rule);
                return;
            }
        }
#endif
#if defined(VDEV_QEMU_MSR)
        {
            const VDEV_MSR_HW_RULE *rule = vdev_msr_find_hw_rule(code);
            if (rule) {
                VdevHardwareMsrIoctl(request, out_len, in_len, rule);
                return;
            }
        }
#endif
        WdfRequestComplete(request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
}
