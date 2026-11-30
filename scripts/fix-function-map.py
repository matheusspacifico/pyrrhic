#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Post-process the Ghidra function map before recompiling.

    scripts/fix-function-map.py [--trim-labels] [--in TOML] [--out-dir DIR] [--recomp-dir DIR]

Reads the TOML + CSV written by scripts/ghidra-export.sh and writes a corrected pair
(everything stays under generated/). Two independent fixes:

1. Gap functions (always). Ghidra's auto-analysis leaves parts of .text outside any
   function: mostly routines that are only reached through pointers stored in data
   (virtual tables, callback tables). The recompiler never sees them, and the game stops at
   the first indirect call into one. Every uncovered range becomes one or more `FUN_*`
   records, split at addresses that data words or `jal` instructions in the gaps point to.

2. --trim-labels (optional). ExportPS2Functions.java exports every referenced code label as
   an `entry_*` record. For labels inside a function Ghidra already found, the recompiler
   emits that code a second time as a standalone function, although the owning function is
   already resumable at the addresses the recompiler discovers itself. This drops those
   nested `entry_*` records. Switch-case labels and labels outside any function are kept.

Defaults: generated/config/gow.toml -> generated/config-fixed/ -> generated/recomp
          (--trim-labels: generated/config-trim/ -> generated/recomp-trim)
"""
import argparse
import bisect
import csv
import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
LABEL_PREFIXES = ("entry_", "caseD_", "default", "switchD")


def elf_sections(data: bytes):
    """Yield (name, type, address, offset, size) for each section of a 32-bit LE ELF."""
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
    headers = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]
    strtab = headers[shstrndx][4]
    for name, kind, _flags, addr, offset, size, *_ in headers:
        end = data.index(b"\0", strtab + name)
        yield data[strtab + name:end].decode(), kind, addr, offset, size


def find_gaps(records, text_start, text_end):
    gaps, cursor = [], text_start
    for start, end in sorted(records):
        if start > cursor:
            gaps.append((cursor, min(start, text_end)))
        cursor = max(cursor, end)
    if cursor < text_end:
        gaps.append((cursor, text_end))
    return [(a, b) for a, b in gaps if b > a]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--trim-labels", action="store_true")
    parser.add_argument("--in", dest="toml_in", type=pathlib.Path, default=ROOT / "generated/config/gow.toml")
    parser.add_argument("--out-dir", type=pathlib.Path)
    parser.add_argument("--recomp-dir", type=pathlib.Path)
    args = parser.parse_args()
    suffix = "trim" if args.trim_labels else "fixed"
    out_dir = args.out_dir or ROOT / f"generated/config-{suffix}"
    recomp_dir = args.recomp_dir or ROOT / ("generated/recomp-trim" if args.trim_labels else "generated/recomp")

    toml = args.toml_in.read_text()
    csv_in = pathlib.Path(re.search(r'^ghidra_output\s*=\s*"(.*)"', toml, re.M).group(1))
    elf = pathlib.Path(re.search(r'^input\s*=\s*"(.*)"', toml, re.M).group(1)).read_bytes()

    with csv_in.open(newline="") as f:
        rows = [(r["Name"], int(r["Start"], 16), int(r["End"], 16)) for r in csv.DictReader(f)]
    total_in = len(rows)

    sections = list(elf_sections(elf))
    _, _, text_start, text_offset, text_size = next(s for s in sections if s[0] == ".text")
    text_end = text_start + text_size

    def word(address: int) -> int:
        return struct.unpack_from("<I", elf, text_offset + address - text_start)[0]

    # --- 1. gap functions
    gaps = find_gaps([(s, e) for _, s, e in rows], text_start, text_end)
    gap_starts = [a for a, _ in gaps]

    def in_gap(address: int) -> bool:
        i = bisect.bisect_right(gap_starts, address) - 1
        return i >= 0 and gaps[i][0] <= address < gaps[i][1]

    targets = set()
    for name, kind, addr, offset, size in sections:  # code pointers stored in data
        if name == ".text" or kind != 1 or addr == 0:
            continue
        for pos in range(0, size - 3, 4):
            value, = struct.unpack_from("<I", elf, offset + pos)
            if value % 4 == 0 and in_gap(value):
                targets.add(value)
    for a, b in gaps:  # direct calls between gap routines
        for pc in range(a, b, 4):
            insn = word(pc)
            if insn >> 26 == 3:  # jal
                target = ((pc + 4) & 0xF0000000) | ((insn & 0x03FFFFFF) << 2)
                if in_gap(target):
                    targets.add(target)

    added = 0
    for a, b in gaps:
        while a < b and word(a) == 0:  # leading alignment padding
            a += 4
        while b > a and word(b - 4) == 0 and word(b - 8) == 0:  # trailing padding (keep a delay-slot nop)
            b -= 4
        if a >= b:
            continue
        cuts = [a] + sorted(t for t in targets if a < t < b) + [b]
        for start, end in zip(cuts, cuts[1:]):
            rows.append((f"FUN_{start:08x}", start, end))
            added += 1

    # --- 2. nested label entries
    dropped = 0
    if args.trim_labels:
        functions = sorted((s, e) for n, s, e in rows if not n.startswith(LABEL_PREFIXES))
        starts = [s for s, _ in functions]

        def nested(address: int) -> bool:
            i = bisect.bisect_right(starts, address) - 1
            return i >= 0 and functions[i][0] < address < functions[i][1]

        kept = [r for r in rows if not (r[0].startswith("entry_") and nested(r[1]))]
        dropped = len(rows) - len(kept)
        rows = kept

    rows.sort(key=lambda r: r[1])
    out_dir.mkdir(parents=True, exist_ok=True)
    recomp_dir.mkdir(parents=True, exist_ok=True)
    csv_out = out_dir / csv_in.name
    with csv_out.open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Name", "Start", "End", "Size"])
        for name, start, end in rows:
            writer.writerow([name, f"0x{start:08X}", f"0x{end:08X}", end - start])

    toml = re.sub(r'^ghidra_output\s*=.*$', f'ghidra_output = "{csv_out}"', toml, flags=re.M)
    toml = re.sub(r'^output\s*=.*$', f'output = "{recomp_dir}"', toml, flags=re.M)
    toml_out = out_dir / args.toml_in.name
    toml_out.write_text(toml)

    gap_bytes = sum(b - a for a, b in gaps)
    print(f"gaps in .text: {len(gaps)} ({gap_bytes} bytes), pointer/call targets inside them: {len(targets)}")
    print(f"records: {total_in} + {added} gap functions - {dropped} nested labels = {len(rows)}")
    print(f"wrote {toml_out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
