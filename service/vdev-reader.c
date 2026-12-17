#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <stdio.h>
#include <wchar.h>
#include "../common/protocol.h"

static const GUID VdevInterface = VDEV_GUID_INIT;
static SERVICE_STATUS_HANDLE g_status;
static HANDLE g_stop;

/* Stage codes reported as SCM ServiceSpecificExitCode. */
enum { S_OPEN = 10, S_QUERY = 11, S_VALUE = 12, S_UNKNOWN = 13,
       S_INPUT = 14, S_OUTPUT = 15, S_STOP_EVENT = 16 };

static HANDLE open_vdev(DWORD *error)
{
    HDEVINFO set;
    SP_DEVICE_INTERFACE_DATA iface = {0};
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W detail = NULL;
    HANDLE handle = INVALID_HANDLE_VALUE;
    DWORD required = 0;
    iface.cbSize = sizeof(iface);
    set = SetupDiGetClassDevsW(&VdevInterface, NULL, NULL,
                               DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return handle;
    }
    if (!SetupDiEnumDeviceInterfaces(set, NULL, &VdevInterface, 0, &iface)) {
        *error = GetLastError();
        goto done;
    }
    {
        SP_DEVICE_INTERFACE_DATA second = {0};
        second.cbSize = sizeof(second);
        if (SetupDiEnumDeviceInterfaces(set, NULL, &VdevInterface, 1, &second)) {
            *error = ERROR_DUP_NAME;
            goto done;
        }
        *error = GetLastError();
        if (*error != ERROR_NO_MORE_ITEMS) goto done;
    }
    if (SetupDiGetDeviceInterfaceDetailW(set, &iface, NULL, 0, &required, NULL) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        required < (DWORD)sizeof(*detail) || required > 65536U) {
        *error = ERROR_INVALID_DATA;
        goto done;
    }
    detail = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, required);
    if (!detail) {
        *error = ERROR_OUTOFMEMORY;
        goto done;
    }
    detail->cbSize = sizeof(*detail);
    if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, required, NULL, NULL)) {
        *error = GetLastError();
        goto done;
    }
    handle = CreateFileW(detail->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    *error = handle == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
done:
    if (detail) HeapFree(GetProcessHeap(), 0, detail);
    SetupDiDestroyDeviceInfoList(set);
    return handle;
}

static DWORD validate_authorized(void)
{
    DWORD error = 0, count = 0, value = 0, stage = 0;
    BYTE extra = 0;
    HANDLE h = open_vdev(&error);
    if (h == INVALID_HANDLE_VALUE) return S_OPEN;
    if (!DeviceIoControl(h, VDEV_IOCTL_READ, NULL, 0, &value,
                         sizeof(value), &count, NULL)) stage = S_QUERY;
    else if (count != sizeof(value) || value != VDEV_EXPECTED_VALUE) stage = S_VALUE;
    else if (DeviceIoControl(h, VDEV_IOCTL_TEST_UNKNOWN, NULL, 0, &value,
                             sizeof(value), &count, NULL) ||
             GetLastError() != ERROR_INVALID_FUNCTION) stage = S_UNKNOWN;
    else if (DeviceIoControl(h, VDEV_IOCTL_READ, &extra, sizeof(extra), &value,
                             sizeof(value), &count, NULL) ||
             GetLastError() != ERROR_INVALID_PARAMETER) stage = S_INPUT;
    else if (DeviceIoControl(h, VDEV_IOCTL_READ, NULL, 0, &value,
                             1, &count, NULL) ||
             GetLastError() != ERROR_INSUFFICIENT_BUFFER) stage = S_OUTPUT;
    CloseHandle(h);
    return stage;
}

static BOOL report(DWORD state, DWORD stage)
{
    SERVICE_STATUS s = {0};
    s.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s.dwCurrentState = state;
    s.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0;
    s.dwWin32ExitCode = stage ? ERROR_SERVICE_SPECIFIC_ERROR : ERROR_SUCCESS;
    s.dwServiceSpecificExitCode = stage;
    s.dwCheckPoint = state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING ? 1 : 0;
    s.dwWaitHint = s.dwCheckPoint ? 10000 : 0;
    return SetServiceStatus(g_status, &s);
}

static DWORD WINAPI control(DWORD command, DWORD kind, LPVOID data, LPVOID context)
{
    UNREFERENCED_PARAMETER(kind);
    UNREFERENCED_PARAMETER(data);
    UNREFERENCED_PARAMETER(context);
    if (command != SERVICE_CONTROL_STOP) return ERROR_CALL_NOT_IMPLEMENTED;
    report(SERVICE_STOP_PENDING, 0);
    SetEvent(g_stop);
    return NO_ERROR;
}

static VOID WINAPI service_main(DWORD argc, LPWSTR *argv)
{
    DWORD stage;
    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    g_status = RegisterServiceCtrlHandlerExW(VDEV_SERVICE_NAME, control, NULL);
    if (!g_status) return;
    report(SERVICE_START_PENDING, 0);
    g_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_stop) {
        report(SERVICE_STOPPED, S_STOP_EVENT);
        return;
    }
    stage = validate_authorized();
    if (stage == 0 && report(SERVICE_RUNNING, 0))
        WaitForSingleObject(g_stop, INFINITE);
    CloseHandle(g_stop);
    report(SERVICE_STOPPED, stage);
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 2 && wcscmp(argv[1], L"--probe-denied") == 0) {
        DWORD error;
        HANDLE h = open_vdev(&error);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            fputs("FAIL: process opened the VDEV interface\n", stderr);
            return 2;
        }
        if (error != ERROR_ACCESS_DENIED) {
            fprintf(stderr, "INCONCLUSIVE: open failed with Win32 error %lu, not ACCESS_DENIED\n",
                    (unsigned long)error);
            return 3;
        }
        puts("PASS: VDEV direct open returned ACCESS_DENIED");
        return 0;
    }
    if (argc != 1) return 64;
    SERVICE_TABLE_ENTRYW table[] = {{(LPWSTR)VDEV_SERVICE_NAME, service_main}, {NULL, NULL}};
    if (!StartServiceCtrlDispatcherW(table)) {
        fprintf(stderr, "Run via SCM, or pass --probe-denied (Win32 %lu).\n",
                (unsigned long)GetLastError());
        return 1;
    }
    return 0;
}
