#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <stdio.h>
#include <wchar.h>
#include <intrin.h>
#include "cpu-id-cli.h"
#include "../common/protocol.h"
#include "../common/sim_register.h"
#if defined(VDEV_QEMU_CPUID)
#include <string.h>
#include "../common/cpuid_result.h"
#endif

static const GUID VdevInterface = VDEV_GUID_INIT;
static SERVICE_STATUS_HANDLE g_status;
static HANDLE g_stop;

/* Stage codes reported as SCM ServiceSpecificExitCode. */
enum { S_OPEN = 10, S_QUERY = 11, S_VALUE = 12, S_UNKNOWN = 13,
       S_INPUT = 14, S_OUTPUT = 15, S_STOP_EVENT = 16, S_SIM_READ = 17, S_SIM_RO_HANDLE = 18,
       S_SIM_WRITE = 19, S_SIM_INVALID = 20, S_SIM_RESTORE = 21,
       S_DEBUG80 = 22, S_MSR_TSC = 23, S_MSR_SIM = 24, S_CPUID = 25, S_WMBB = 26, S_MEMORY_SIM = 27 };

/* 使用介面 GUID 查找唯一的現有裝置，再以呼叫端要求的權限開啟。 */
static HANDLE open_vdev(DWORD desired, DWORD *error)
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
    /* 先取得所需緩衝區大小，再讀取介面路徑。 */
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
    handle = CreateFileW(detail->DevicePath, desired, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    *error = handle == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
done:
    if (detail) HeapFree(GetProcessHeap(), 0, detail);
    SetupDiDestroyDeviceInfoList(set);
    return handle;
}

/* 模擬介面的資料固定為一個位元組，不指定硬體位址。 */
static BOOL sim_read(HANDLE h, BYTE *value)
{
    DWORD n = 0;
    return DeviceIoControl(h, VDEV_IOCTL_SIM_READ, NULL, 0, value, 1, &n, NULL) && n == 1;
}

static BOOL sim_write(HANDLE h, BYTE value)
{
    DWORD n = 0;
    return DeviceIoControl(h, VDEV_IOCTL_SIM_WRITE, &value, 1, NULL, 0, &n, NULL) && n == 0;
}

/* 驗證唯讀控制代碼無法寫入，以及非法值和長度不會變更模擬狀態。 */
static DWORD validate_simulated(HANDLE h)
{
    BYTE before = 0, now = 0, invalid = 0x10, malformed[2] = {0,0};
    DWORD error = 0, count = 0, stage = 0;
    HANDLE ro;
    BYTE next;
    if (!sim_read(h, &before) || (before & ~VDEV_SIM_MASK) != VDEV_SIM_RESET) return S_SIM_READ;
    next = (BYTE)((before ^ 5U) & VDEV_SIM_MASK);

    ro = open_vdev(GENERIC_READ, &error);
    if (ro == INVALID_HANDLE_VALUE) return S_SIM_RO_HANDLE;
    if (DeviceIoControl(ro, VDEV_IOCTL_SIM_WRITE, &next, 1, NULL, 0, &count, NULL) ||
        GetLastError() != ERROR_ACCESS_DENIED) stage = S_SIM_RO_HANDLE;
    CloseHandle(ro);

    if (stage == 0 && (!sim_write(h, next) || !sim_read(h, &now) ||
        now != (BYTE)(VDEV_SIM_RESET | next))) stage = S_SIM_WRITE;
    if (stage == 0 &&
        (DeviceIoControl(h, VDEV_IOCTL_SIM_WRITE, &invalid, 1, NULL, 0, &count, NULL) ||
         GetLastError() != ERROR_INVALID_PARAMETER ||
         DeviceIoControl(h, VDEV_IOCTL_SIM_WRITE, malformed, sizeof(malformed), NULL, 0, &count, NULL) ||
         GetLastError() != ERROR_INVALID_PARAMETER ||
         !sim_read(h, &now) || now != (BYTE)(VDEV_SIM_RESET | next))) stage = S_SIM_INVALID;

    /* 復原原值並讀回確認，避免本輪自我測試留下狀態。 */
    if (!sim_write(h, (BYTE)(before & VDEV_SIM_MASK)) ||
        !sim_read(h, &now) || now != before) return S_SIM_RESTORE;
    return stage;
}

/* 驗證固定的 GTMP 回傳值、錯誤請求及模擬讀寫。 */
#if defined(VDEV_QEMU_MSR)
static BOOL msr_read(HANDLE h, DWORD code, ULONGLONG *value)
{
    DWORD count = 0;
    return DeviceIoControl(h, code, NULL, 0, value, sizeof(*value), &count, NULL) &&
           count == sizeof(*value);
}

static BOOL msr_sim_write(HANDLE h, ULONGLONG value)
{
    DWORD count = 0;
    return DeviceIoControl(h, VDEV_IOCTL_MSR_SIM_WRITE, &value, sizeof(value),
                           NULL, 0, &count, NULL) && count == 0;
}

static DWORD validate_msr(HANDLE h)
{
    ULONGLONG tsc = 0, before = 0, after = 0, sample;
    DWORD count = 0, error = 0;
    ULONG index = 0x10U;
    HANDLE ro;
    BOOL ok;

    /* 有輸入時必須拒絕；即使是固定的合法 MSR index 也不接受。 */
    if (DeviceIoControl(h, VDEV_IOCTL_MSR_TSC_READ, &index, sizeof(index),
                        &tsc, sizeof(tsc), &count, NULL) ||
        GetLastError() != ERROR_INVALID_PARAMETER ||
        !msr_read(h, VDEV_IOCTL_MSR_TSC_READ, &tsc)) return S_MSR_TSC;
    if (!msr_read(h, VDEV_IOCTL_MSR_SIM_READ, &before)) return S_MSR_SIM;
    sample = before ^ 0xA55AA55A01234567ULL;
    ro = open_vdev(GENERIC_READ, &error);
    if (ro == INVALID_HANDLE_VALUE) return S_MSR_SIM;
    ok = !DeviceIoControl(ro, VDEV_IOCTL_MSR_SIM_WRITE, &sample, sizeof(sample),
                          NULL, 0, &count, NULL) && GetLastError() == ERROR_ACCESS_DENIED;
    CloseHandle(ro);

    if (!ok ||
        DeviceIoControl(h, VDEV_IOCTL_MSR_SIM_WRITE, &sample, sizeof(sample) - 1,
                        NULL, 0, &count, NULL) ||
        GetLastError() != ERROR_INVALID_PARAMETER ||
        !msr_read(h, VDEV_IOCTL_MSR_SIM_READ, &after) || after != before)
        return S_MSR_SIM;

    ok = msr_sim_write(h, sample) && msr_read(h, VDEV_IOCTL_MSR_SIM_READ, &after) &&
         after == sample;
    /* 即使寫入測試沒有通過，也嘗試還原並核對原值。 */
    if (!msr_sim_write(h, before) || !msr_read(h, VDEV_IOCTL_MSR_SIM_READ, &after) ||
        after != before) return S_MSR_SIM;
    return ok ? 0 : S_MSR_SIM;
}
#endif

#if defined(VDEV_QEMU_CPUID)
static DWORD validate_cpuid(HANDLE h)
{
    VDEV_CPUID_RESULT result;
    int local_leaf0[4];
    DWORD count = 0;
    ULONG leaf = 1;
    if (DeviceIoControl(h, VDEV_IOCTL_CPUID_READ, &leaf, sizeof(leaf), &result,
                        sizeof(result), &count, NULL) ||
        GetLastError() != ERROR_INVALID_PARAMETER ||
        DeviceIoControl(h, VDEV_IOCTL_CPUID_READ, NULL, 0, &result,
                        sizeof(result) - 1, &count, NULL) ||
        GetLastError() != ERROR_INVALID_PARAMETER ||
        !DeviceIoControl(h, VDEV_IOCTL_CPUID_READ, NULL, 0, &result,
                         sizeof(result), &count, NULL) ||
        count != sizeof(result) || result.Leaf0[0] < 1U) return S_CPUID;
    /* 廠牌與使用者模式 CPUID 核對；不比較可能因核心而異的 leaf 1。 */
    __cpuid(local_leaf0, 0);
    if (memcmp(&result.Leaf0[1], &local_leaf0[1],
               sizeof(result.Leaf0) - sizeof(result.Leaf0[0])) != 0) return S_CPUID;
    return 0;
}
#endif

static DWORD validate_wmbb(HANDLE h)
{
    BYTE extra = 0;
    DWORD count = 0, result = MAXDWORD;
    /* 拒絕外部參數及短輸出；整數 0 是驅動核對 AML Buffer 往返成功的訊號。 */
    if (DeviceIoControl(h, VDEV_IOCTL_WMBB_READ, &extra, sizeof(extra), &result,
                        sizeof(result), &count, NULL) ||
        GetLastError() != ERROR_INVALID_PARAMETER ||
        DeviceIoControl(h, VDEV_IOCTL_WMBB_READ, NULL, 0, &result,
                        sizeof(result) - 1, &count, NULL) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        !DeviceIoControl(h, VDEV_IOCTL_WMBB_READ, NULL, 0, &result,
                         sizeof(result), &count, NULL) ||
        count != sizeof(result) || result != VDEV_WMBB_EXPECTED_VALUE)
        return S_WMBB;
    return 0;
}

#if defined(VDEV_QEMU_MEM_SIM)
#include "../common/memory_sim_policy.h"
static BOOL mem_read_tail(HANDLE h, BYTE result[4])
{
    BYTE request[VDEV_MEM_SIM_REQUEST_BYTES];
    DWORD count = 0;
    vdev_mem_sim_make_header(request, VDEV_MEM_SIM_BYTES - 4, 4);
    return DeviceIoControl(h, VDEV_IOCTL_MEM_SIM_READ, request, sizeof(request),
                           result, 4, &count, NULL) && count == 4;
}

static DWORD validate_memory_sim(HANDLE h)
{
    BYTE sample[VDEV_MEM_SIM_REQUEST_BYTES + 4];
    BYTE old_read[] = {0xfc,0x0f,0,0, 4,0,0,0};
    BYTE restore[sizeof(sample)];
    BYTE invalid[sizeof(sample)];
    BYTE before[4], actual[4];
    DWORD count = 0, error = 0;
    HANDLE ro;
    BOOL ok;
    if (DeviceIoControl(h, VDEV_IOCTL_MEM_SIM_READ, old_read, sizeof(old_read), actual,
                        sizeof(actual), &count, NULL) ||
        GetLastError() != ERROR_INVALID_PARAMETER ||
        !mem_read_tail(h, before)) return S_MEMORY_SIM;
    vdev_mem_sim_make_header(sample, VDEV_MEM_SIM_BYTES - 4, 4);
    for (unsigned i = 0; i < 4; ++i) sample[VDEV_MEM_SIM_REQUEST_BYTES + i] = (BYTE)(before[i] ^ 0xA5U);
    memcpy(restore, sample, sizeof(sample));
    memcpy(restore + VDEV_MEM_SIM_REQUEST_BYTES, before, sizeof(before));
    memcpy(invalid, sample, sizeof(sample));
    vdev_mem_sim_make_header(invalid, VDEV_MEM_SIM_BYTES - 3, 4);

    ro = open_vdev(GENERIC_READ, &error);
    if (ro == INVALID_HANDLE_VALUE) return S_MEMORY_SIM;
    ok = !DeviceIoControl(ro, VDEV_IOCTL_MEM_SIM_WRITE, sample, sizeof(sample),
                          NULL, 0, &count, NULL) && GetLastError() == ERROR_ACCESS_DENIED;
    CloseHandle(ro);
    if (ok) {
        ok = !DeviceIoControl(h, VDEV_IOCTL_MEM_SIM_WRITE, invalid, sizeof(invalid),
                              NULL, 0, &count, NULL) && GetLastError() == ERROR_INVALID_PARAMETER &&
             mem_read_tail(h, actual) && memcmp(before, actual, sizeof(before)) == 0 &&
             DeviceIoControl(h, VDEV_IOCTL_MEM_SIM_WRITE, sample, sizeof(sample),
                             NULL, 0, &count, NULL) && count == 0 &&
             mem_read_tail(h, actual) && memcmp(sample + VDEV_MEM_SIM_REQUEST_BYTES, actual, sizeof(actual)) == 0;
    }
    /* 即使測試失敗，也嘗試還原測試區資料。 */
    if (!DeviceIoControl(h, VDEV_IOCTL_MEM_SIM_WRITE, restore, sizeof(restore),
                         NULL, 0, &count, NULL) || count != 0 ||
        !mem_read_tail(h, actual) || memcmp(before, actual, sizeof(before)) != 0)
        return S_MEMORY_SIM;
    return ok ? 0 : S_MEMORY_SIM;
}
#endif

static DWORD validate_authorized(void)
{
    DWORD error = 0, count = 0, value = 0, stage = 0;
    BYTE extra = 0;
    HANDLE h = open_vdev(GENERIC_READ | FILE_WRITE_DATA, &error);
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
    if (stage == 0) stage = validate_wmbb(h);
    if (stage == 0) stage = validate_simulated(h);
#if defined(VDEV_QEMU_MEM_SIM)
    if (stage == 0) stage = validate_memory_sim(h);
#endif
#if defined(VDEV_QEMU_CPUID)
    if (stage == 0) stage = validate_cpuid(h);
#endif
#if defined(VDEV_QEMU_MSR)
    if (stage == 0) stage = validate_msr(h);
#endif
#if defined(VDEV_QEMU_PORT80)
    /* 拒絕有參數的請求，然後只發出一次固定的 VM 測試寫入。 */
    if (stage == 0 &&
        (DeviceIoControl(h, VDEV_IOCTL_DEBUG80, &extra, sizeof(extra), NULL, 0, &count, NULL) ||
         GetLastError() != ERROR_INVALID_PARAMETER ||
         !DeviceIoControl(h, VDEV_IOCTL_DEBUG80, NULL, 0, NULL, 0, &count, NULL) ||
         count != 0)) stage = S_DEBUG80;
#endif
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

/* 只有在自我測試成功後才向 SCM 回報 Running。 */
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

static void query_cpu_leaf(int regs[4], int leaf)
{
    __cpuid(regs, leaf);
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 2 && wcscmp(argv[1], L"--cpu-id") == 0) {
        VDEV_CPU_ID id;
        /* 在 Windows 服務或裝置存取之前直接完成使用者模式查詢。 */
        if (!vdev_query_cpu_id(query_cpu_leaf, &id)) {
            fputs("CPUID leaf 1 is not available.\n", stderr);
            return 2;
        }
        return vdev_print_cpu_id(stdout, &id) && fflush(stdout) == 0 ? 0 : 1;
    }
    if (argc == 2 && wcscmp(argv[1], L"--protocol-version") == 0) {
        puts("vdev-vm-sim-2");
        return 0;
    }
    /* 讀、寫及讀寫三種開啟方式都必須明確收到 Access Denied。 */
    if (argc == 2 && wcscmp(argv[1], L"--probe-denied") == 0) {
        static const DWORD rights[] = {GENERIC_READ, FILE_WRITE_DATA,
                                        GENERIC_READ | FILE_WRITE_DATA};
        for (unsigned i = 0; i < sizeof(rights)/sizeof(rights[0]); ++i) {
            DWORD error;
            HANDLE h = open_vdev(rights[i], &error);
            if (h != INVALID_HANDLE_VALUE) {
                CloseHandle(h);
                fprintf(stderr, "FAIL: process opened the VDEV interface (case %u)\n", i);
                return 2;
            }
            if (error != ERROR_ACCESS_DENIED) {
                fprintf(stderr, "INCONCLUSIVE: case %u failed with Win32 error %lu, not ACCESS_DENIED\n",
                        i, (unsigned long)error);
                return 3;
            }
        }
        puts("PASS: VDEV direct read/write open returned ACCESS_DENIED");
        return 0;
    }
    if (argc != 1) return 64;
    SERVICE_TABLE_ENTRYW table[] = {{(LPWSTR)VDEV_SERVICE_NAME, service_main}, {NULL, NULL}};
    if (!StartServiceCtrlDispatcherW(table)) {
        fprintf(stderr, "Run via SCM, or pass --cpu-id / --probe-denied (Win32 %lu).\n",
                (unsigned long)GetLastError());
        return 1;
    }
    return 0;
}
