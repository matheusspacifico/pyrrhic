#!/usr/bin/env python3
import bisect, collections, json, os, re, struct, subprocess, sys

elf, countfile, frames = sys.argv[1], sys.argv[2], int(sys.argv[3])
TOP = int(os.environ.get("TOP", "40"))
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DKA = os.environ.get("DEVKITARM", "/opt/devkitpro/devkitARM") + "/bin/arm-none-eabi-"

cnt = collections.Counter()
for l in open(countfile):
    a, size, c = l.split()
    a = int(a, 16); size = int(size); c = int(c)
    for x in range(a, a + size, 4):
        cnt[x] += c
total = sum(cnt.values())

syms = []
for l in subprocess.run([DKA + "nm", "-S", "--defined-only", elf], capture_output=True, text=True).stdout.split("\n"):
    p = l.split()
    if len(p) == 4 and p[2] in "tTwW":
        syms.append((int(p[0], 16), int(p[1], 16), p[3]))
syms.sort()
starts = [s[0] for s in syms]
def symbol(a):
    i = bisect.bisect_right(starts, a) - 1
    if i >= 0 and a < syms[i][0] + max(syms[i][1], 4):
        return syms[i]
    return (a & ~0xFFF, 0x1000, "?%x" % (a & ~0xFFF))
names = sorted(set(symbol(a)[2] for a in cnt))
dem = dict(zip(names, subprocess.run([DKA + "c++filt"], input="\n".join(names), capture_output=True, text=True).stdout.split("\n")))

cache = countfile + ".a2l"
if os.path.exists(cache) and os.path.getmtime(cache) > os.path.getmtime(countfile):
    chains = {int(k): v for k, v in json.load(open(cache)).items()}
else:
    addrs = sorted(cnt)
    out = subprocess.run([DKA + "addr2line", "-e", elf, "-i", "-f", "-a"], input="\n".join("0x%x" % a for a in addrs),
                         capture_output=True, text=True).stdout.split("\n")
    chains = {}; cur = None; i = 0
    while i < len(out):
        l = out[i]
        if l.startswith("0x") and ":" not in l:
            cur = int(l, 16); chains[cur] = []; i += 1
        elif l:
            fl = out[i + 1].rsplit(":", 1)
            line = fl[1].split()[0] if len(fl) > 1 else "0"
            chains[cur].append((l, fl[0], int(line) if line.isdigit() else 0))
            i += 2
        else:
            i += 1
    json.dump(chains, open(cache, "w"))

srcmap = {}
def guest_of(path, line):
    m = srcmap.get(path)
    if m is None:
        m = []; cur = None
        try:
            lines = open(path).read().split("\n")
        except OSError:
            lines = []
        for l in lines:
            g = re.match(r"\s*// (0x[0-9a-f]+): 0x[0-9a-f]+\s+(\S+)", l)
            if g:
                cur = (int(g.group(1), 16), g.group(2))
            elif re.match(r"^void \w+\(uint8_t", l):
                cur = None
            m.append(cur)
        srcmap[path] = m
    return m[line - 1] if 0 < line <= len(m) else None

raw = open(os.environ.get("COUNTS", os.path.join(ROOT, "build/pc-scalar/bench-counts.bin")), "rb").read()
gcounts = struct.unpack("<%dQ" % (len(raw) // 8), raw)
def gcnt(a):
    return gcounts[((a - 0x100000) >> 2) & ((1 << 19) - 1)]

WAIT = range((0x17a1d0 - 0x100000) >> 2, (0x17a2a0 - 0x100000) >> 2)
GUEST_TOTAL = sum(gcounts) - sum(gcounts[WAIT.start:WAIT.stop])
GUEST_PER_FRAME = GUEST_TOTAL / frames

def is_guest_file(p):
    return "/generated/recomp" in p

kind = {}
op_inline = collections.Counter(); op_addrs = collections.defaultdict(set)
inl = collections.Counter(); inl_by_op = collections.Counter()
self_fn = collections.Counter()
guest_fn_syms = set()
for a, c in cnt.items():
    ch = chains.get(a) or [("?", "?", 0)]
    outer = ch[-1]
    s = symbol(a)
    if is_guest_file(outer[1]):
        guest_fn_syms.add(s[0])
        g = guest_of(outer[1], outer[2])
        op = g[1] if g else "(function entry/exit, resume switch)"
        if g:
            op_addrs[op].add(g[0])
        kind[a] = ("guest", op)
        op_inline[op] += c
        if len(ch) > 1:
            helper = ch[0][0]
            inl[helper] += c; inl_by_op[(op, helper)] += c
    else:
        kind[a] = ("fn", s[0])
        self_fn[s[0]] += c

calls = collections.defaultdict(collections.Counter)
dis = subprocess.Popen([DKA + "objdump", "-d", "--no-show-raw-insn", elf], stdout=subprocess.PIPE, text=True)
pat = re.compile(r"^\s*([0-9a-f]+):\s+(bl|b|blx)([a-z]{2})?\s+([0-9a-f]+) <")
for l in dis.stdout:
    m = pat.match(l)
    if not m:
        continue
    a = int(m.group(1), 16)
    c = cnt.get(a)
    if not c:
        continue
    t = int(m.group(4), 16)
    here = symbol(a)[0]
    ts = symbol(t)
    if ts[0] != t or ts[0] == here:
        continue
    if m.group(3):
        nxt = cnt.get(a + 4, 0)
        if m.group(2) == "b":
            c = max(c - nxt, 0)
    calls[a][t] += c

entry = {f: cnt.get(f, 0) for f in self_fn}
edges = collections.defaultdict(collections.Counter)
for a, d in calls.items():
    k = kind[a]
    if k[0] == "fn":
        for t, c in d.items():
            if t in self_fn:
                edges[k[1]][t] += c
incl = dict(self_fn)
for _ in range(30):
    new = {}
    for f in self_fn:
        v = self_fn[f]
        for t, c in edges[f].items():
            if entry.get(t):
                v += c * incl[t] / entry[t]
        new[f] = v
    incl = new
op_helper = collections.Counter(); helper_from_guest = collections.Counter(); op_helper_detail = collections.Counter()
for a, d in calls.items():
    k = kind[a]
    if k[0] == "guest":
        for t, c in d.items():
            if t in self_fn and entry.get(t):
                v = c * incl[t] / entry[t]
                op_helper[k[1]] += v; helper_from_guest[t] += v; op_helper_detail[(k[1], t)] += v

def nm(f):
    i = bisect.bisect_left(starts, f)
    return dem.get(syms[i][2], syms[i][2])[:70]

perframe = total / frames
print("total ARM instructions %.0f per frame = %.2f per guest instruction" % (perframe, perframe / GUEST_PER_FRAME))
guest_inline = sum(op_inline.values()); fn_total = sum(self_fn.values())
att = sum(op_helper.values())
print("  inline in recompiled functions %5.1f%%  (%.2f per guest insn)" % (100 * guest_inline / total, guest_inline / frames / GUEST_PER_FRAME))
print("  out-of-line code               %5.1f%%  (%.2f per guest insn); of it %.1f%% of total reached by direct calls from guest opcodes" % (100 * fn_total / total, fn_total / frames / GUEST_PER_FRAME, 100 * att / total))
print("  code inlined from helper headers into recompiled functions: %.1f%% of total" % (100 * sum(inl.values()) / total))

print("\n== by guest opcode (ARM per execution: inline + called helpers)")
print("%-14s %7s %7s %8s %8s %8s %7s %7s" % ("opcode", "guest%", "ARM%", "inline", "helpers", "total", "cum%", "sites"))
rows = []
for op in op_inline:
    g = sum(gcnt(x) for x in op_addrs[op] if not (0x17a1d0 <= x < 0x17a2a0)) if op_addrs[op] else 0
    rows.append((op_inline[op] + op_helper[op], op, g))
rows.sort(reverse=True)
cum = 0; gsum = 0
for v, op, g in rows[:TOP]:
    cum += v; gsum += g
    d = g if g else 1
    print("%-14s %6.1f%% %6.1f%% %8.1f %8.1f %8.1f %6.1f%% %7d" % (op[:14], 100 * g / GUEST_TOTAL, 100 * v / total, op_inline[op] / d, op_helper[op] / d, v / d, 100 * cum / total, len(op_addrs[op])))
print("guest instructions covered by all rows: %d" % sum(r[2] for r in rows))

print("\n== out-of-line functions by self instructions")
print("%7s %7s %9s %8s  %s" % ("self%", "incl%", "calls/fr", "ins/call", "function"))
for f, c in self_fn.most_common(TOP):
    e = entry.get(f, 0)
    print("%6.2f%% %6.2f%% %9.0f %8.1f  %s" % (100 * c / total, 100 * incl[f] / total, e / frames, incl[f] / e if e else 0, nm(f)))

print("\n== helper-header code inlined into recompiled functions (innermost inline frame)")
for h, c in inl.most_common(TOP):
    print("%6.2f%%  %s" % (100 * c / total, h[:80]))

if os.environ.get("DETAIL"):
    print("\n== helpers called per opcode")
    for (op, t), v in op_helper_detail.most_common(60):
        print("%6.2f%%  %-12s -> %s" % (100 * v / total, op, nm(t)))
    print("\n== inlined helper per opcode")
    for (op, h), v in inl_by_op.most_common(60):
        print("%6.2f%%  %-12s  %s" % (100 * v / total, op, h[:70]))

def op_class(op):
    if op.startswith("("):
        return "function entry/exit, resume switch"
    if op in ("lq", "sq", "lqc2", "sqc2"):
        return "128-bit load/store (lq sq lqc2 sqc2)"
    if op in ("lb", "lbu", "lh", "lhu", "lw", "lwu", "ld", "sb", "sh", "sw", "sd", "lwl", "lwr", "ldl", "ldr", "swl", "swr", "sdl", "sdr", "lwc1", "swc1"):
        return "memory 8-64 bit"
    if op.startswith("v") or op in ("qmfc2", "qmtc2", "cfc2", "ctc2"):
        return "VU0 (COP2) operations"
    if op.endswith(".s") or op.endswith(".w") or op in ("mfc1", "mtc1", "bc1t", "bc1f", "bc1tl", "bc1fl", "cfc1", "ctc1"):
        return "FPU (COP1)"
    if op in ("jal", "jalr", "jr", "j"):
        return "calls and returns (jal jalr jr j)"
    if op.startswith("b"):
        return "branches"
    if op.startswith("p") and op not in ("pref",):
        return "MMI 128-bit integer"
    return "integer ALU, shifts, moves, mult/div"

print("\n== by opcode class")
print("%-40s %7s %7s %9s %9s" % ("class", "guest%", "ARM%", "ARM/exec", "ARM/guest"))
cl = collections.defaultdict(lambda: [0, 0.0])
for v, op, g in rows:
    e = cl[op_class(op)]; e[0] += g; e[1] += v
for k, (g, v) in sorted(cl.items(), key=lambda x: -x[1][1]):
    print("%-40s %6.1f%% %6.1f%% %9.1f %9.2f" % (k, 100 * g / GUEST_TOTAL, 100 * v / total, v / g if g else 0, v / GUEST_TOTAL))
rest = total - sum(v for v, _, _ in rows)
print("%-40s %7s %6.1f%% %9s %9.2f" % ("not reached by a direct call (driver, guest-to-guest glue)", "", 100 * rest / total, "", rest / GUEST_TOTAL))
