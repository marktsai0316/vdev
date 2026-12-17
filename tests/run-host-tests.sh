#!/usr/bin/env bash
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
if command -v iasl >/dev/null && command -v acpiexec >/dev/null; then
  iasl -we -p "$out/vdev" "$root/firmware/vdev.asl"
  acpiexec -b 'evaluate \_SB.VDEV.GTMP' "$out/vdev.aml" >"$out/acpiexec.log" 2>&1
  grep -Eq '\[Integer\][[:space:]]*=[[:space:]]*0*2A([[:space:]]|$)' "$out/acpiexec.log"
  echo 'PASS: compiled SSDT and evaluated GTMP=42 using ACPICA'
else
  echo 'SKIP: iasl or acpiexec missing' >&2
fi
