#include <ntddk.h>
#include <wdf.h>
#include <acpiioct.h>
#include "../common/protocol.h"
#include "../common/acpi_result.h"

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD VdevAdd;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL VdevIoctl;

static const GUID VdevInterface = VDEV_GUID_INIT;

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
    WDF_OBJECT_ATTRIBUTES attrs;
    UNREFERENCED_PARAMETER(driver);

    WdfDeviceInitSetCharacteristics(init, FILE_DEVICE_SECURE_OPEN, TRUE);
    WdfDeviceInitSetDeviceType(init, 0x8001);
    status = WdfDeviceCreate(&init, WDF_NO_OBJECT_ATTRIBUTES, &device);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.EvtIoDeviceControl = VdevIoctl;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ExecutionLevel = WdfExecutionLevelPassive;
    status = WdfIoQueueCreate(device, &queue, &attrs, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) return status;
    return WdfDeviceCreateDeviceInterface(device, &VdevInterface, NULL);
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
