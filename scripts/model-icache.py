#!/usr/bin/env python3
import array, bisect, collections, multiprocessing, os, struct, subprocess, sys

elf, tracePath = sys.argv[1], sys.argv[2]
TOP = int(os.environ.get("TOP", "30"))
SIZE_KB = int(os.environ.get("ICACHE_KB", "16"))
WAYS = int(os.environ.get("ICACHE_WAYS", "4"))
POLICY = os.environ.get("ICACHE_POLICY", "rr")
OVERFETCH = int(os.environ.get("ICACHE_OVERFETCH", "0"))
NEXT_LINE = os.environ.get("ICACHE_NEXT_LINE", "0") != "0"
DEVICE = float(os.environ.get("DEVICE_MISSES", "0"))
SAMPLED = [int(x) for x in os.environ.get("SAMPLED_FRAMES", "0,8,16,24,32").split(",")]
WHATIF = os.environ.get("WHATIF", "1") != "0"
DKA = os.environ.get("DEVKITARM", "/opt/devkitpro/devkitARM") + "/bin/arm-none-eabi-"
LINE_SHIFT = 3
SLOT_MASK = (1 << 23) - 1
UNCOUNTED = 1 << 31

with open(tracePath, "rb") as f:
    magic, TEXT_LO, entries = struct.unpack("<4sII", f.read(12))
    assert magic == b"PYTR"
    trace = array.array("I")
    trace.fromfile(f, entries)
BASE_LINE = TEXT_LO >> 5

syms = []
for l in subprocess.run([DKA + "nm", "-S", "--defined-only", elf], capture_output=True, text=True).stdout.split("\n"):
    p = l.split()
    if len(p) == 4 and p[2] in "tTwW":
        syms.append((int(p[0], 16), int(p[1], 16), p[3]))
syms.sort()
starts = [s[0] for s in syms]

def symbolIndex(addr):
    i = bisect.bisect_right(starts, addr) - 1
    if i >= 0 and addr < syms[i][0] + max(syms[i][1], 4):
        return i
    return -1

blockStarts = set(v & SLOT_MASK for v in set(trace) if v >> 23)
executedFns = sorted(set(symbolIndex(TEXT_LO + 4 * s) for s in blockStarts) - {-1})
out = subprocess.run([DKA + "addr2line", "-e", elf], input="\n".join("0x%x" % syms[i][0] for i in executedFns),
                     capture_output=True, text=True).stdout.split("\n")
isGuest = {i: "/generated/recomp" in out[k] for k, i in enumerate(executedFns)}
names = [syms[i][2] for i in executedFns]
dem = dict(zip(names, subprocess.run([DKA + "c++filt"], input="\n".join(names), capture_output=True, text=True).stdout.split("\n")))

def fnName(i):
    return "?" if i < 0 else dem.get(syms[i][2], syms[i][2])[:64]

NSLOT = max(blockStarts) + 1024
guestMap = array.array("H", bytes(2 * NSLOT))
guestIds = [None]
for i in executedFns:
    if isGuest[i]:
        guestIds.append(i)
        a = (syms[i][0] - TEXT_LO) >> 2
        n = min(syms[i][1] >> 2, NSLOT - a)
        guestMap[a:a + n] = array.array("H", [len(guestIds) - 1]) * n

def decode(slotMap, wantDetail):
    lines = array.array("I")
    slots = array.array("I") if wantDetail else None
    guests = array.array("H") if wantDetail else None
    frameEnds = []
    flag = UNCOUNTED
    last = -1
    cur = 0
    for v in trace:
        n = v >> 23
        if n == 0:
            if v == 0:
                flag = 0
            elif v == 1:
                flag = UNCOUNTED
            else:
                frameEnds.append(len(lines))
            continue
        i = v & SLOT_MASK
        g = guestMap[i]
        if g:
            cur = g
        j = slotMap[i] if slotMap else i
        a = j >> LINE_SHIFT
        b = (j + n - 1 + OVERFETCH) >> LINE_SHIFT
        if a != last:
            lines.append(a | flag)
            if wantDetail:
                slots.append(i)
                guests.append(cur)
        while a < b:
            a += 1
            lines.append(a | flag)
            if wantDetail:
                slots.append(i + (a << LINE_SHIFT) - j)
                guests.append(cur)
        last = a
    return lines, slots, guests, frameEnds

def simulate(lines, sizeKb, ways, policy, wantMisses=False):
    total = sizeKb * 1024 // 32
    missed = array.array("I")
    add = missed.append
    if ways == 0:
        cache = collections.OrderedDict()
        move = cache.move_to_end
        pop = cache.popitem
        for k, v in enumerate(lines):
            line = v & 0x7FFFFFFF
            if line in cache:
                move(line)
            else:
                cache[line] = 1
                if len(cache) > total:
                    pop(False)
                if v < UNCOUNTED:
                    add(k)
        return missed
    nsets = total // ways
    mask = nsets - 1
    if policy in ("global-rr", "global-lfsr"):
        sets = [[-1] * ways for _ in range(nsets)]
        victim = 0
        lfsr = 0xACE1
        useLfsr = policy == "global-lfsr"
        for k, v in enumerate(lines):
            line = (v & 0x7FFFFFFF) + BASE_LINE
            s = sets[line & mask]
            if line in s:
                continue
            if v < UNCOUNTED:
                add(k)
            if useLfsr:
                lfsr = (lfsr >> 1) ^ (-(lfsr & 1) & 0xB400)
                s[lfsr % ways] = line
            else:
                s[victim] = line
                victim += 1
                if victim == ways:
                    victim = 0
        return missed
    sets = [[] for _ in range(nsets)]
    seed = 12345
    for k, v in enumerate(lines):
        line = (v & 0x7FFFFFFF) + BASE_LINE
        s = sets[line & mask]
        if line in s:
            if policy == "lru" and s[0] != line:
                s.remove(line)
                s.insert(0, line)
            continue
        if v < UNCOUNTED:
            add(k)
        if len(s) < ways:
            s.insert(0, line)
        elif policy == "random":
            seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
            s[(seed >> 16) % ways] = line
        else:
            s.pop()
            s.insert(0, line)
        if NEXT_LINE:
            s = sets[(line + 1) & mask]
            if line + 1 not in s:
                if v < UNCOUNTED:
                    add(k)
                if len(s) >= ways:
                    s.pop()
                s.insert(0, line + 1)
    return missed

def perFrame(missed, frameEnds):
    res = []
    lo = 0
    for e in frameEnds:
        hi = bisect.bisect_left(missed, e)
        res.append(hi - lo)
        lo = hi
    return res

def summary(per):
    sampled = [per[i] for i in SAMPLED if i < len(per)]
    steady = per[1:] or per
    return sum(sampled) / max(len(sampled), 1), sum(steady) / len(steady)

MAPS = {}

def job(args):
    label, key, sizeKb, ways, policy = args
    if key == "real":
        seq, ends = lines, frameEnds
    else:
        seq, _, _, ends = decode(MAPS[key], False)
    return label, summary(perFrame(simulate(seq, sizeKb, ways, policy), ends))

def expand(blocks):
    s = set()
    for v in blocks:
        i = v & SLOT_MASK
        s.update(range(i, i + (v >> 23)))
    return s

lines, slots, guests, frameEnds = decode(None, True)
frames = len(frameEnds)

flag = UNCOUNTED
frameBlocks = set()
allBlocks = set()
perFrameLines = []
perFrameSlots = []
for v in trace:
    if v >> 23 == 0:
        if v == 0:
            flag = 0
        elif v == 1:
            flag = UNCOUNTED
        else:
            e = expand(frameBlocks)
            perFrameSlots.append(len(e))
            perFrameLines.append(len(set(x >> LINE_SHIFT for x in e)))
            allBlocks |= frameBlocks
            frameBlocks = set()
        continue
    if not flag:
        frameBlocks.add(v)
executed = expand(allBlocks)
allLines = set(x >> LINE_SHIFT for x in executed)

missed = simulate(lines, SIZE_KB, WAYS, POLICY, True)
per = perFrame(missed, frameEnds)
sampledMean, steadyMean = summary(per)
print("trace %s: %d frames, %d line fetches per frame" % (os.path.basename(tracePath), frames, sum(1 for v in lines if v < UNCOUNTED) / frames))
print("model: %d KB, %d-way, 32-byte lines, %s replacement, overfetch %d" % (SIZE_KB, WAYS, POLICY, OVERFETCH))
print("misses per frame: %.0f on the frames the device samples (%s), %.0f over frames 2..%d, first frame %d" % (sampledMean, ",".join(str(i + 1) for i in SAMPLED), steadyMean, frames, per[0]))
if DEVICE:
    print("device: %.0f per frame, model/device %.3f" % (DEVICE, sampledMean / DEVICE))
if os.environ.get("PER_FRAME", "0") != "0":
    for k in range(0, frames, 5):
        print("by frame:" + "".join(" %7d" % v for v in per[k:k + 5]))
steadyFrames = max(frames - 1, 1)
print("\n== hot path")
guestSlots = sum(1 for s in executed if guestMap[s])
print("executed code: %d bytes (%d in recompiled functions, %d in the runtime), %d distinct cache lines, %d pages of 4 KB" % (
    4 * len(executed), 4 * guestSlots, 4 * (len(executed) - guestSlots), len(allLines), len(set(s >> 10 for s in executed))))
print("per frame: %d bytes executed, %d distinct lines touched (%.1f times the %d lines of the cache), min %d max %d" % (
    4 * sum(perFrameSlots) / frames, sum(perFrameLines) / frames, sum(perFrameLines) / frames / (SIZE_KB * 32), SIZE_KB * 32, min(perFrameLines), max(perFrameLines)))
print("executed functions: %d, of them recompiled %d" % (len(executedFns), sum(1 for i in executedFns if isGuest[i])))

selfMiss = collections.Counter()
inclMiss = collections.Counter()
lineMiss = collections.Counter()
first = frameEnds[0] if frames > 1 else 0
steadyTotal = 0
for k in missed:
    if k < first:
        continue
    steadyTotal += 1
    s = slots[k]
    selfMiss[symbolIndex(TEXT_LO + 4 * s)] += 1
    inclMiss[guests[k]] += 1
    lineMiss[s >> LINE_SHIFT] += 1
fnOfSlot = {}
fnFetch = collections.Counter()
for k in range(first, len(lines)):
    if lines[k] < UNCOUNTED:
        x = slots[k]
        f = fnOfSlot.get(x)
        if f is None:
            f = fnOfSlot[x] = symbolIndex(TEXT_LO + 4 * x)
        fnFetch[f] += 1
fnBytes = collections.Counter()
for s in executed:
    fnBytes[symbolIndex(TEXT_LO + 4 * s)] += 4
guestSelf = sum(c for i, c in selfMiss.items() if i >= 0 and isGuest.get(i))
print("\n== misses by where the missing line is (frames 2..%d)" % frames)
print("recompiled functions %.1f%%, runtime and helpers %.1f%%" % (100 * guestSelf / steadyTotal, 100 * (steadyTotal - guestSelf) / steadyTotal))

def concentration(counter, label):
    acc = 0
    marks = [50, 80, 90, 95]
    res = []
    for n, (_, c) in enumerate(counter.most_common(), 1):
        acc += c
        while marks and acc >= marks[0] * steadyTotal / 100:
            res.append("%d%%: %d" % (marks.pop(0), n))
    print("%s needed for a share of the misses: %s (of %d with a miss)" % (label, ", ".join(res), len(counter)))

concentration(selfMiss, "functions")
concentration(inclMiss, "guest functions (helpers charged to the caller)")
concentration(lineMiss, "cache lines")

print("\n== by function, self")
print("%8s %6s %6s %8s %9s %6s %7s  %s" % ("miss/fr", "share", "cum", "bytes", "fetch/fr", "miss%", "kind", "function"))
acc = 0
for i, c in selfMiss.most_common(TOP):
    acc += c
    print("%8.0f %5.1f%% %5.1f%% %8d %9.0f %5.1f%% %7s  %s" % (c / steadyFrames, 100 * c / steadyTotal, 100 * acc / steadyTotal, fnBytes[i], fnFetch[i] / steadyFrames, 100 * c / max(fnFetch[i], 1), "guest" if isGuest.get(i) else "runtime", fnName(i)))

print("\n== by guest function, with the helpers it calls")
print("%8s %6s %6s %8s  %s" % ("miss/fr", "share", "cum", "bytes", "function"))
acc = 0
for g, c in inclMiss.most_common(TOP):
    acc += c
    i = guestIds[g] if g else -1
    print("%8.0f %5.1f%% %5.1f%% %8d  %s" % (c / steadyFrames, 100 * c / steadyTotal, 100 * acc / steadyTotal, fnBytes[i] if g else 0, fnName(i) if g else "(before the first guest function)"))

if WHATIF:
    order = sorted(executed)
    ranked = [i for i, _ in selfMiss.most_common() if i >= 0]

    def layout(scaleOf, packOf):
        m = array.array("I", range(NSLOT))
        pos = 0.0
        prevFn = None
        prevSlot = 0
        shift = 0.0
        for s in order:
            f = symbolIndex(TEXT_LO + 4 * s)
            if f != prevFn:
                shift = pos - s if packOf(f) else shift
                prevFn = f
                fnStart = s
                fnPos = s + shift
                packedCount = 0
            if packOf(f):
                pos = fnPos + packedCount / scaleOf(f)
                packedCount += 1
            else:
                pos = fnPos + (s - fnStart) / scaleOf(f)
            m[s] = int(pos)
            pos += 1.0 / scaleOf(f)
        return m

    def topSet(n):
        return set(ranked[:n])

    everything = lambda f: True
    nothing = lambda f: False
    MAPS["packed"] = layout(lambda f: 1, everything)
    jobs = []
    for kb in (16, 32):
        for pol in ("rr", "lru", "random", "global-rr"):
            jobs.append(("geometry %2d KB 4-way %s" % (kb, pol), "real", kb, 4, pol))
    jobs.append(("%d KB direct mapped" % SIZE_KB, "real", SIZE_KB, 1, "rr"))
    jobs.append(("no conflicts: %d KB fully associative LRU" % SIZE_KB, "real", SIZE_KB, 0, "lru"))
    jobs.append(("layout: only executed instructions, packed, every function", "packed", SIZE_KB, WAYS, POLICY))
    jobs.append(("layout: same, fully associative LRU", "packed", SIZE_KB, 0, "lru"))
    for n in (10, 40):
        top = topSet(n)
        MAPS["pack%d" % n] = layout(lambda f: 1, lambda f, top=top: f in top)
        jobs.append(("layout: executed instructions packed in the %d functions with most misses" % n, "pack%d" % n, SIZE_KB, WAYS, POLICY))
        for num, den in ((3, 4), (1, 2)):
            key = "top%d-%d%d" % (n, num, den)
            MAPS[key] = layout(lambda f, top=top, k=den / num: k if f in top else 1, nothing)
            jobs.append(("size: the %d functions with most misses at %d/%d of their size" % (n, num, den), key, SIZE_KB, WAYS, POLICY))
    for num, den in ((4, 5), (3, 4), (2, 3), (1, 2), (1, 3)):
        key = "all-%d%d" % (num, den)
        MAPS[key] = layout(lambda f, k=den / num: k, nothing)
        jobs.append(("size: all code at %d/%d of its size, same layout" % (num, den), key, SIZE_KB, WAYS, POLICY))
    MAPS["packhalf"] = layout(lambda f: 2, everything)
    jobs.append(("size and layout: packed and 1/2 the size", "packhalf", SIZE_KB, WAYS, POLICY))
    print("\n== what-if (misses per frame on the sampled frames; ratio to the model above)")
    with multiprocessing.get_context("fork").Pool(min(len(jobs), os.cpu_count() or 4)) as pool:
        for label, (sm, st) in pool.map(job, jobs, 1):
            print("%8.0f  %5.2f  %s" % (sm, sm / sampledMean, label))
