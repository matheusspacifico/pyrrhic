#!/usr/bin/env python3
"""Summarise an instruction-count file written by an instruction-counting PC build.

  scripts/analyze-insn-counts.py [insn-counts.bin] [--frames N] [--top N] [--csv FILE]

Reads the per-address counts (src/runtime/insn_count.cpp) and the function map
(generated/config-trim/gow_functions.csv) and prints, per function, guest instructions
per frame. Output names game addresses: keep it local, do not paste it into docs.
"""
import argparse
import bisect
import csv
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = 0x00100000

parser = argparse.ArgumentParser()
parser.add_argument("counts", nargs="?", default=str(ROOT / "build/pc-scalar/insn-counts.bin"))
parser.add_argument("--map", default=str(ROOT / "generated/config-trim/gow_functions.csv"))
parser.add_argument("--frames", type=int, default=60)
parser.add_argument("--top", type=int, default=25)
parser.add_argument("--csv", help="write the per-function table to this file")
args = parser.parse_args()

raw = Path(args.counts).read_bytes()
counts = struct.unpack("<%dQ" % (len(raw) // 8), raw)

functions = []
with open(args.map, newline="") as handle:
    for row in csv.DictReader(handle):
        functions.append((int(row["Start"], 16), int(row["End"], 16), row["Name"]))
functions.sort()
starts = [f[0] for f in functions]

per_function = {}
unmapped = 0
total = 0
executed_slots = 0
for slot, count in enumerate(counts):
    if count == 0:
        continue
    executed_slots += 1
    total += count
    address = BASE + slot * 4
    index = bisect.bisect_right(starts, address) - 1
    if index >= 0 and address < functions[index][1]:
        entry = per_function.setdefault(index, [0, 0, 0])
        entry[0] += count
        entry[1] += 1
        entry[2] = max(entry[2], count)
    else:
        unmapped += count

frames = args.frames
print("total: %d instructions over %d frames = %d per frame" % (total, frames, total // frames))
print("distinct instructions executed: %d (%.1f%% of %d in the map)" % (
    executed_slots, 100.0 * executed_slots / max(1, sum((e - s) // 4 for s, e, _ in functions)),
    sum((e - s) // 4 for s, e, _ in functions)))
print("functions executed: %d of %d; instructions outside the map: %d" % (len(per_function), len(functions), unmapped))

ranked = sorted(per_function.items(), key=lambda item: -item[1][0])
print("\n%-28s %12s %7s %7s %10s" % ("function", "insns/frame", "share", "cum", "hottest/fr"))
cumulative = 0
for index, (count, slots, hottest) in ranked[: args.top]:
    cumulative += count
    start, end, name = functions[index]
    print("%-28s %12d %6.1f%% %6.1f%% %10d" % (
        "%s@%x" % (name[:18], start), count // frames, 100.0 * count / total, 100.0 * cumulative / total, hottest // frames))

if args.csv:
    with open(args.csv, "w", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(["start", "end", "name", "insns", "slots", "hottest"])
        for index, (count, slots, hottest) in ranked:
            start, end, name = functions[index]
            writer.writerow(["0x%x" % start, "0x%x" % end, name, count, slots, hottest])
