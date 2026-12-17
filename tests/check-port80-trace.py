#!/usr/bin/env python3
"""驗證 QEMU 新增的 trace；不讀取 guest 或實體 I/O port。"""
import argparse
import re
from pathlib import Path

IOPORT80 = re.compile(
    rb"\bmemory_region_ops_write\b.*?\baddr 0x([0-9a-f]+) "
    rb"value 0x([0-9a-f]+) size ([0-9]+) name 'ioport80'\s*$",
    re.IGNORECASE,
)


def marker_count(trace: Path, offset: int) -> int:
    if offset < 0:
        raise ValueError("offset must not be negative")
    with trace.open("rb") as f:
        if f.seek(0, 2) < offset:
            raise ValueError("trace shorter than the recorded offset")
        if offset:
            f.seek(offset - 1)
            # 擷取起點若落在舊紀錄的中間，略過該筆。
            if f.read(1) != b"\n":
                f.readline()
        else:
            f.seek(0)
        count = 0
        for line in f:
            if not line.endswith(b"\n"):
                continue
            m = IOPORT80.search(line)
            # ioport80 是單一位元組的區域；trace 可顯示區域內或絕對位址。
            if (m and int(m[1], 16) in (0, 0x80)
                    and int(m[2], 16) == 0xD7 and int(m[3]) == 1):
                count += 1
        return count


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("trace", type=Path)
    p.add_argument("offset", type=int, help="服務啟動前記錄的檔案位元組長度")
    args = p.parse_args()
    try:
        count = marker_count(args.trace, args.offset)
    except (OSError, ValueError) as exc:
        print(f"NOT PASS: {exc}")
        return 1
    if count != 1:
        print(f"NOT PASS: expected exactly one new ioport80 8-bit 0xD7 write, found {count}")
        return 1
    print("PASS: observed one new ioport80 8-bit 0xD7 write")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
