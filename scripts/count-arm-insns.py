#!/usr/bin/env python3
import array, os, struct, subprocess, sys, time
from unicorn import *
from unicorn.arm_const import *

elf, snap, frames, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
tracePath = sys.argv[5] if len(sys.argv) > 5 else None
TRACE_ON, TRACE_OFF, TRACE_FRAME = 0, 1, 2
trace = array.array("I")
NM = os.environ.get("DEVKITARM", "/opt/devkitpro/devkitARM") + "/bin/arm-none-eabi-nm"
sym = {}
for l in subprocess.run([NM, elf], capture_output=True, text=True).stdout.split("\n"):
    p = l.split()
    if len(p) == 3:
        sym.setdefault(p[2], int(p[0], 16))

def find(part):
    c = [k for k in sym if part in k]
    assert len(c) == 1, (part, c)
    return sym[c[0]]

data = open(elf, "rb").read()
phoff, phentsize, phnum = struct.unpack_from("<I", data, 28)[0], struct.unpack_from("<H", data, 42)[0], struct.unpack_from("<H", data, 44)[0]
uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
uc.ctl_set_cpu_model(UC_CPU_ARM_11MPCORE)
lo, hi = 1 << 32, 0
segs = []
for i in range(phnum):
    t, off, va, pa, fsz, msz, fl, al = struct.unpack_from("<8I", data, phoff + i * phentsize)
    if t == 1:
        segs.append((va, off, fsz, msz))
        lo = min(lo, va & ~0xFFF)
        hi = max(hi, (va + msz + 0xFFF) & ~0xFFF)
uc.mem_map(lo, hi - lo)
for va, off, fsz, msz in segs:
    uc.mem_write(va, data[off:off + fsz])
TEXT_LO, TEXT_HI = segs[0][0], segs[0][0] + segs[0][3]

STACK, STACK_SIZE = 0x0F000000, 0x00800000
HEAP, HEAP_SIZE = 0x20000000, 0x08000000
TLS = 0x1F000000
STOP = 0x1E000000
uc.mem_map(STACK, STACK_SIZE)
uc.mem_map(HEAP, HEAP_SIZE)
uc.mem_map(TLS, 0x10000)
uc.mem_map(STOP, 0x1000)
uc.mem_write(STOP, b"\xfe\xff\xff\xea")
heap_top = [HEAP]

def alloc(n, align=16):
    a = (heap_top[0] + align - 1) & ~(align - 1)
    heap_top[0] = a + n
    assert heap_top[0] < HEAP + HEAP_SIZE
    return a

uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | (0xF << 20))
uc.reg_write(UC_ARM_REG_C13_C0_3, TLS)
uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
uc.reg_write(UC_ARM_REG_FPSCR, 0x03000000)

BXLR = struct.pack("<I", 0xE12FFF1E)
counting = [False]
state = {"frames": 0, "pauses": 0, "reports": []}
hooks = {}

def stub(name_part, fn, exact=False):
    a = sym[name_part] if exact else find(name_part)
    uc.mem_write(a, BXLR)
    hooks[a] = fn

def cstr(a):
    b = bytearray()
    while True:
        c = uc.mem_read(a, 64)
        i = c.find(b"\0")
        if i >= 0:
            return (b + c[:i]).decode("latin1")
        b += c
        a += 64

def ret(v):
    uc.reg_write(UC_ARM_REG_R0, v & 0xFFFFFFFF)

def h_calloc(u):
    ret(alloc(u.reg_read(UC_ARM_REG_R0) * u.reg_read(UC_ARM_REG_R1)))
def h_malloc(u):
    ret(alloc(u.reg_read(UC_ARM_REG_R0)))
def h_ticks(u):
    ret(0); u.reg_write(UC_ARM_REG_R1, 0)
def h_start(u):
    set_counting(True)
def h_pause(u):
    set_counting(False); state["pauses"] += 1
def h_resume(u):
    set_counting(True)
def h_stop(u):
    set_counting(False); state["frames"] += 1
    if tracePath:
        trace.append(TRACE_FRAME)
    sret = u.reg_read(UC_ARM_REG_R0)
    u.mem_write(sret, b"\0" * 12)
    if True:
        print("frame", state["frames"], "%.0fs" % (time.time() - t0), flush=True)
def h_report(u):
    state["reports"].append((cstr(u.reg_read(UC_ARM_REG_R0)), u.reg_read(UC_ARM_REG_R1), u.reg_read(UC_ARM_REG_R2), u.reg_read(UC_ARM_REG_R3)))

snapdata = open(snap, "rb").read()
def h_read_snapshot(u):
    rdram, scratch, ctx = u.reg_read(UC_ARM_REG_R1), u.reg_read(UC_ARM_REG_R2), u.reg_read(UC_ARM_REG_R3)
    sp = u.reg_read(UC_ARM_REG_SP)
    info = struct.unpack("<I", u.mem_read(sp, 4))[0]
    h = struct.unpack_from("<16I", snapdata, 0)
    magic, version, ramSize, pageSize, pageCount, ctxSize, spSize, irqCount = h[:8]
    p = 64
    u.mem_write(ctx, snapdata[p:p + ctxSize]); p += ctxSize
    u.mem_write(scratch, snapdata[p:p + spSize]); p += spSize
    irq = snapdata[p:p + 16 * irqCount]; p += 16 * irqCount
    for _ in range(pageCount):
        idx = struct.unpack_from("<I", snapdata, p)[0]; p += 4
        u.mem_write(rdram + idx * pageSize, snapdata[p:p + pageSize]); p += pageSize
    if info:
        u.mem_write(info, snapdata[:64] + irq)
    print("snapshot: ctx", ctxSize, "pages", pageCount, "irq", irqCount, flush=True)
    ret(1)

stub("calloc", h_calloc, True)
stub("malloc", h_malloc, True)
stub("free", lambda u: None, True)
stub("3hal10clockTicksEv", h_ticks)
stub("3hal9perfStartEm", h_start)
stub("3hal9perfPauseEv", h_pause)
stub("3hal10perfResumeEv", h_resume)
stub("3hal8perfStopEv", h_stop)
stub("7reportfEPKcz", h_report)
stub("_ZN7pyrrhic12readSnapshotEPKcPhS2_P12R5900ContextPNS_12SnapshotInfoEPS1_", h_read_snapshot, True)
pair_count = find("3hal13perfPairCountEv")
uc.mem_write(pair_count, struct.pack("<II", 0xE3A00001, 0xE12FFF1E))

for a, fn in hooks.items():
    uc.hook_add(UC_HOOK_CODE, (lambda u, addr, size, f: f(u)), fn, a, a)

NSLOT = (TEXT_HI - TEXT_LO) >> 2
counts = array.array("Q", bytes(8 * NSLOT))
sizes = array.array("I", bytes(4 * NSLOT))
nblocks = [0]
def on_traced_block(u, addr, size, _):
    i = (addr - TEXT_LO) >> 2
    n = size >> 2
    while n > 511:
        trace.append(i | (511 << 23))
        i += 511
        n -= 511
    if n:
        trace.append(i | (n << 23))
    if counting[0]:
        on_block(u, addr, size, _)
def on_block(u, addr, size, _):
    i = (addr - TEXT_LO) >> 2
    counts[i] += 1
    sizes[i] = size
    nblocks[0] += 1
    if nblocks[0] % 2000000 == 0:
        print("  blocks %dM pc %08x frames %d %.0fs" % (nblocks[0] // 1000000, addr, state["frames"], time.time() - t0), flush=True)
block_hook = [None]
def set_counting(on):
    counting[0] = on
    if tracePath:
        trace.append(TRACE_ON if on else TRACE_OFF)
        if block_hook[0] is None:
            block_hook[0] = uc.hook_add(UC_HOOK_BLOCK, on_traced_block, None, TEXT_LO, TEXT_HI)
        return
    if on and block_hook[0] is None:
        block_hook[0] = uc.hook_add(UC_HOOK_BLOCK, on_block, None, TEXT_LO, TEXT_HI)
    elif not on and block_hook[0] is not None:
        uc.hook_del(block_hook[0]); block_hook[0] = None

def on_bad(u, access, addr, size, value, _):
    print("BAD access %d at %08x size %d pc %08x lr %08x" % (access, addr, size, u.reg_read(UC_ARM_REG_PC), u.reg_read(UC_ARM_REG_LR)), flush=True)
    return False
uc.hook_add(UC_HOOK_MEM_UNMAPPED, on_bad)
def on_intr(u, no, _):
    print("INTR %d pc %08x lr %08x (returns 0)" % (no, u.reg_read(UC_ARM_REG_PC), u.reg_read(UC_ARM_REG_LR)), flush=True)
    ret(0)
uc.hook_add(UC_HOOK_INTR, on_intr)

def call(addr, *args):
    for r, v in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM_REG_SP, STACK + STACK_SIZE - 0x100)
    uc.reg_write(UC_ARM_REG_LR, STOP)
    uc.emu_start(addr, STOP)
    return uc.reg_read(UC_ARM_REG_R0)

t0 = time.time()
call(sym["initThreadVars"], 0)
call(sym["__libc_init_array"])
print("init", call(find("4mini10initialiseEv")), flush=True)
err = alloc(16); path = alloc(16)
uc.mem_write(path, b"snap\0")
ok = call(find("4game18loadReplaySnapshotEPKc"), path, err)
print("load", ok & 0xFF, flush=True)
call(sym["_ZN7pyrrhic4game21setReplayPerfCountersEb"], 1)
res = alloc(1024)
call(find("4game12replayFramesEm"), res, frames)
raw = bytes(uc.mem_read(res, 64))
framesRun = struct.unpack_from("<I", raw, 0)[0]
checksum = struct.unpack_from("<Q", raw, 56)[0]
total = 0
with open(out, "w") as f:
    i = 0
    while i < NSLOT:
        c = counts[i]
        if c:
            f.write("%x %d %d\n" % (TEXT_LO + 4 * i, sizes[i], c))
            total += c * (sizes[i] >> 2)
        i += 1
if tracePath:
    assert NSLOT < (1 << 23)
    with open(tracePath, "wb") as f:
        f.write(struct.pack("<4sII", b"PYTR", TEXT_LO, len(trace)))
        trace.tofile(f)
    print("trace: %d entries -> %s" % (len(trace), tracePath))
for r in state["reports"]:
    try:
        print("report:", (r[0] % r[1:1 + r[0].count("%")]).strip())
    except Exception:
        print("report:", r)
print("frames run %d counted frames %d pauses %d checksum %016x" % (framesRun, state["frames"], state["pauses"], checksum))
print("ARM instructions %d total, %.0f per frame, %.0fs" % (total, total / max(state["frames"], 1), time.time() - t0))
