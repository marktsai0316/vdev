#!/usr/bin/env bash
# 在主機上執行 C 回歸測試，不載入 Windows 驅動程式。
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
out="${1:-$(mktemp -d)}"
mkdir -p -- "$out"
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
  -fno-omit-frame-pointer -fno-pie -no-pie "$root/tests/test-acpi-result.c" -o "$out/test-acpi-result"
ASAN_OPTIONS=detect_leaks=0 "$out/test-acpi-result"
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
  -fno-omit-frame-pointer -fno-pie -no-pie "$root/tests/test-sim-register.c" -o "$out/test-sim-register"
ASAN_OPTIONS=detect_leaks=0 "$out/test-sim-register"
# 若有 ACPICA 工具，再編譯 SSDT 並檢查 GTMP 的固定回傳值。
# 驗證固定 MSR 的 CPUID 門檻與緩衝區契約；不執行 RDMSR。
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
  -fno-omit-frame-pointer -fno-pie -no-pie "$root/tests/test-msr-policy.c" -o "$out/test-msr-policy"
ASAN_OPTIONS=detect_leaks=0 "$out/test-msr-policy"
# 驗證使用者模式 CPUID 的解碼及文字輸出；x86 主機也執行自身 CPUID。
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
  -fno-omit-frame-pointer -fno-pie -no-pie "$root/tests/test-cpu-id-cli.c" -o "$out/test-cpu-id-cli"
ASAN_OPTIONS=detect_leaks=0 "$out/test-cpu-id-cli"
# 測試完整 16-bit 模擬埠空間及硬體白名單，不執行 I/O 指令。
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
  -fno-omit-frame-pointer -fno-pie -no-pie "$root/tests/test-io-port-policy.c" -o "$out/test-io-port-policy"
ASAN_OPTIONS=detect_leaks=0 "$out/test-io-port-policy"
# 驗證模擬記憶體的資料與範圍檢查，不讀任何實體地址。
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
  -fno-omit-frame-pointer -fno-pie -no-pie "$root/tests/test-memory-sim-policy.c" -o "$out/test-memory-sim-policy"
ASAN_OPTIONS=detect_leaks=0 "$out/test-memory-sim-policy"
if command -v iasl >/dev/null && command -v acpiexec >/dev/null; then
  iasl -we -p "$out/vdev" "$root/firmware/vdev.asl"
  acpiexec -b 'evaluate \_SB.VDEV.GTMP' "$out/vdev.aml" >"$out/acpiexec.log" 2>&1
  grep -Eq '\[Integer\][[:space:]]*=[[:space:]]*0*2A([[:space:]]|$)' "$out/acpiexec.log"
  echo 'PASS: compiled SSDT and evaluated GTMP=42 using ACPICA'
  # 新 AML 必須能接收三個參數；舊 AML 或空回傳不能通過。
  acpiexec -b 'evaluate \_SB.VDEV.WMBB 1 2 3' "$out/vdev.aml" >"$out/wmbb-acpiexec.log" 2>&1
  grep -Eq '\[Integer\][[:space:]]*=[[:space:]]*0+([[:space:]]|$)' "$out/wmbb-acpiexec.log"
  echo 'PASS: evaluated WMBB(1, 2, 3)=0 using ACPICA'
else
  echo 'SKIP: iasl or acpiexec missing' >&2
fi
