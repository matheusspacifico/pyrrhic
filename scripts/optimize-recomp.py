#!/usr/bin/env python3
import argparse
import csv
import os
import re
import shutil
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ALL_STEPS = ("entry", "pc", "locals", "calls", "memory", "vu0")
DEFAULT_STEPS = ("entry", "pc", "locals", "calls", "memory")

parser = argparse.ArgumentParser()
parser.add_argument("--src", default=str(ROOT / "generated/recomp-trim"))
parser.add_argument("--out", default=str(ROOT / "generated/recomp-opt"))
parser.add_argument("--list", required=True)
parser.add_argument("--steps", default=",".join(DEFAULT_STEPS))
parser.add_argument("--keep-dispatch-from", action="append", default=[])
parser.add_argument("--optimize", default="")
parser.add_argument("--top", type=int, default=0)
parser.add_argument("--stack-base", action="store_true")
parser.add_argument("--assume-ram", action="store_true")
parser.add_argument("--cold-src", default="")
parser.add_argument("--count-hooks", action="store_true")
args = parser.parse_args()

STACK_BASE = r"ADD32\((?:\(\(uint32_t\)g29\)|GPR_U32\(ctx, 29\)), \d+\)"
ANY_BASE = r"ADD32\("
RE_ACCESS = re.compile(
    r"\b(?:PYR_)?(READ|WRITE)(8|16|32|64|128)(_GPR)?\(((?:\d+, g\d+, )?)(?=%s)" % (ANY_BASE if args.assume_ram else STACK_BASE))
SRC = Path(args.src)
OUT = Path(args.out).resolve()
if (ROOT / "generated").resolve() not in OUT.parents:
    sys.exit("output must be under generated/")
STEPS = set(filter(None, args.steps.split(",")))
if STEPS - set(ALL_STEPS):
    sys.exit("unknown steps: %s" % ", ".join(sorted(STEPS - set(ALL_STEPS))))

RE_FUNC = re.compile(r"^void (\w+)\(uint8_t\* rdram, R5900Context\* ctx, PS2Runtime \*runtime\) \{$")
RE_PC_CONST = re.compile(r"^ctx->pc = (0x[0-9A-Fa-f]+)u;$")
RE_LABEL = re.compile(r"^(\w+):$")
RE_GOTO = re.compile(r"^goto (\w+);$")
RE_CASE_GOTO = re.compile(r"^case 0x[0-9A-Fa-f]+u: goto \w+;$")
RE_DIRECT = re.compile(
    r"^if \(!runtime->dispatchGuestBranch\(rdram, ctx, (0x[0-9A-Fa-f]+)u, (0x[0-9A-Fa-f]+)u, (0x[0-9A-Fa-f]+)u, "
    r"PS2Runtime::GuestBranchKind::DirectCall, \"JAL\"\)\) \{$")
RE_INDIRECT = re.compile(
    r"^if \(!runtime->dispatchGuestBranch\(rdram, ctx, jumpTarget, 0x[0-9A-Fa-f]+u, 0x[0-9A-Fa-f]+u, "
    r"PS2Runtime::GuestBranchKind::Indirect(Call|Jump), \"\w+\"\)\) \{$")
RE_TAIL = re.compile(r"^\w+\(rdram, ctx, runtime\); return;$")
RE_SET = re.compile(r"\bSET_GPR_(U32|S32|ZE32|U64|S64|VEC)\(ctx,\s*(\d+),\s*")
RE_GET = re.compile(r"(?<![A-Za-z_])GPR_(U32|S32|U64|S64|VEC)\(ctx,\s*(\d+)\)")
RE_CTX_OK = re.compile(
    r"runtime->(Load|Store)\d+\(rdram, ctx|ps2TraceGuestWrite\([^;]*?, ctx\)|SignalException\(ctx|"
    r"PS2_PMFHL_\w+\(ctx\)|PS2_PMTHL_LW\(ctx|FPU_SET_ACC\(ctx|PYR_\w+\(ctx")
RE_SAVE_VEC = re.compile(r"^WRITE128\((.*), GPR_VEC\(ctx, (\d+)\)\);$")
RE_RESTORE_VEC = re.compile(r"^SET_GPR_VEC\(ctx, (\d+), READ128\((.*)\)\);$")
GET_FORMS = {"U32": "((uint32_t)g%d)", "S32": "((int32_t)g%d)", "U64": "g%d", "S64": "((int64_t)g%d)"}
ZERO_FORMS = {"U32": "0U", "S32": "0", "U64": "0ULL", "S64": "0LL", "VEC": "_mm_setzero_si128()"}


class Unsupported(Exception):
    pass


def functionNames():
    names = {}
    for line in (SRC / "ps2_recompiled_functions.h").read_text().splitlines():
        match = re.match(r"^void (\w+_0x([0-9a-f]+))\(", line)
        if match:
            names[int(match.group(2), 16)] = match.group(1)
    return names


def keptTargets():
    kept = set()
    for path in args.keep_dispatch_from:
        for value in re.findall(r"0x[0-9A-Fa-f]{6,8}", Path(path).read_text()):
            kept.add(int(value, 16))
    return kept


NAMES = functionNames()
KEPT = keptTargets()


def resolvePreprocessor(lines):
    result = []
    index = 0
    while index < len(lines):
        text = lines[index].strip()
        if text == "#ifdef PS2_FUNCTION_LOG_TRACKER":
            while lines[index].strip() != "#endif":
                index += 1
        elif text.startswith("#if defined(PS2X_STRICT_RETURN_DIAGNOSTICS)"):
            while lines[index].strip() != "#else":
                index += 1
            index += 1
            while lines[index].strip() != "#endif":
                result.append(lines[index])
                index += 1
        elif text.startswith("#"):
            raise Unsupported("preprocessor line")
        else:
            result.append(lines[index])
        index += 1
    return result


def readsOf(text):
    reads = {int(match.group(2)) for match in RE_GET.finditer(text)}
    if "if (" in text or "else " in text:
        reads |= {int(match.group(2)) for match in RE_SET.finditer(text)}
    reads.discard(0)
    return reads


def writesOf(text):
    writes = {int(match.group(2)) for match in RE_SET.finditer(text)}
    writes.discard(0)
    return writes


class FunctionRewriter:
    def __init__(self, name, body, labelIn, dirtyIn):
        self.name = name
        self.start = int(name.rsplit("_0x", 1)[1], 16)
        self.body = body
        self.out = []
        self.valid = set()
        self.edges = {}
        self.labelPosition = {}
        for position, line in enumerate(body):
            match = RE_LABEL.match(line.strip())
            if match:
                self.labelPosition[match.group(1)] = position
        self.dirty = set()
        self.stack = []
        self.pending = None
        self.terminated = False
        self.locals = "locals" in STEPS
        self.dropPc = "pc" in STEPS
        self.used = set()
        if self.locals:
            for line in self.body:
                for match in list(RE_SET.finditer(line)) + list(RE_GET.finditer(line)):
                    if int(match.group(2)) != 0:
                        self.used.add(int(match.group(2)))
        self.directCalls = 0
        self.keptCalls = 0
        self.labelIn = labelIn if labelIn is not None else {label: set(self.used) for label in self.labelPosition}
        self.dirtyIn = dirtyIn if dirtyIn is not None else {label: set() for label in self.labelPosition}
        self.dirtySolved = {}

    def edge(self, label, position, indent):
        if not self.locals:
            return
        if label not in self.labelPosition:
            raise Unsupported("jump to an unknown label")
        self.edges.setdefault(label, []).append((position, frozenset(self.valid), frozenset(self.dirty)))
        for reg in sorted(self.labelIn[label] - self.valid):
            self.emit(indent, "g%d = PYR_G_LOAD(%d);" % (reg, reg))

    def solveLabels(self):
        solved = {}
        for label, position in self.labelPosition.items():
            preds = self.edges.get(label, [])
            back = [valid for at, valid, dirty in preds if at > position]
            forward = [valid for at, valid, dirty in preds if at <= position]
            carried = set()
            for at, valid, dirty in preds:
                carried |= dirty
            self.dirtySolved[label] = carried
            if back:
                last = max(at for at, valid, dirty in preds if at > position)
                wanted = set()
                for line in self.body[position:int(last) + 1]:
                    wanted |= readsOf(line)
                if forward:
                    wanted |= set.intersection(*map(set, forward))
                solved[label] = set.intersection(*map(set, back)) & wanted
            elif forward:
                solved[label] = set.intersection(*map(set, forward))
            else:
                solved[label] = set()
            solved[label] |= carried
        return solved, self.dirtySolved

    def emit(self, indent, text):
        self.out.append(indent + text)

    def flush(self, indent):
        for reg in sorted(self.dirty):
            self.emit(indent, "PYR_G_STORE(%d, g%d);" % (reg, reg))

    def reload(self, indent):
        self.valid = set()

    def emitPc(self, indent, required=True):
        if not self.dropPc:
            return
        if isinstance(self.pending, int):
            self.emit(indent, "ctx->pc = 0x%xu;" % self.pending)
            self.pending = "live"
        elif self.pending != "live" and required:
            raise Unsupported("no known pc at an observer")

    def rewriteRegisters(self, text, indent):
        if not self.locals:
            return text

        reads = readsOf(text)
        for reg in sorted(reads - self.valid):
            self.emit(indent, "g%d = PYR_G_LOAD(%d);" % (reg, reg))
        self.valid |= reads | writesOf(text)

        save = RE_SAVE_VEC.match(text)
        if save and int(save.group(2)) != 0:
            text = "PYR_WRITE128_GPR(%s, %s, g%s);" % (save.group(1), save.group(2), save.group(2))
        restore = RE_RESTORE_VEC.match(text)
        if restore and int(restore.group(1)) != 0:
            text = "PYR_READ128_GPR(%s, g%s, %s);" % (restore.group(1), restore.group(1), restore.group(2))
            self.dirty.add(int(restore.group(1)))

        def setter(match):
            kind, reg = match.group(1), int(match.group(2))
            if reg == 0:
                return "PYR_DISCARD("
            if kind == "VEC":
                return "PYR_SET_VEC(%d, g%d, " % (reg, reg)
            self.dirty.add(reg)
            return "PYR_SET_%s(g%d, " % ("U64" if kind == "S64" else kind, reg)

        def getter(match):
            kind, reg = match.group(1), int(match.group(2))
            if reg == 0:
                return ZERO_FORMS[kind]
            if kind == "VEC":
                return "PYR_VEC(%d, g%d)" % (reg, reg)
            return GET_FORMS[kind] % reg

        text = RE_GET.sub(getter, RE_SET.sub(setter, text))
        if "GPR_" in text or "ctx->r[" in text:
            raise Unsupported("unhandled register access")
        if re.search(r"\bctx\b(?!->)", RE_CTX_OK.sub("", text)):
            raise Unsupported("context passed to unknown code")
        return text

    def push(self, kind):
        self.stack.append((kind, set(self.dirty), self.pending, set(self.valid)))

    def pop(self):
        if not self.stack:
            raise Unsupported("unbalanced braces")
        kind, dirty, pending, valid = self.stack.pop()
        if kind == "plain":
            return
        if self.terminated:
            self.dirty = dirty
            self.pending = pending
            self.valid = valid
            self.terminated = False
        else:
            self.dirty |= dirty
            self.valid &= valid
            if self.pending != pending:
                self.pending = None

    def expectReturnBlock(self, index):
        if self.body[index + 1].strip() != "return;" or self.body[index + 2].strip() != "}":
            raise Unsupported("call without the usual return block")

    def run(self):
        body = self.body
        index = 0
        while index < len(body):
            raw = body[index]
            text = raw.strip()
            indent = raw[: len(raw) - len(raw.lstrip())]
            index += 1
            if text == "" or text.startswith("//"):
                self.out.append(raw)
                continue
            if text == "switch (ctx->pc) {":
                guarded = "entry" in STEPS or self.locals
                if guarded:
                    self.emit(indent, "if (__builtin_expect(ctx->pc != 0x%xu, 0))" % self.start)
                    self.emit(indent, "{")
                    for reg in sorted(self.used):
                        self.emit(indent, "g%d = PYR_G_LOAD(%d);" % (reg, reg))
                self.out.append(raw)
                while body[index].strip() != "}":
                    self.out.append(body[index])
                    index += 1
                self.out.append(body[index])
                if guarded:
                    self.emit(indent, "}")
                index += 1
                continue
            match = RE_PC_CONST.match(text)
            if match:
                if self.dropPc:
                    self.pending = int(match.group(1), 16)
                else:
                    self.out.append(raw)
                continue
            if text == "ctx->pc = jumpTarget;":
                self.out.append(raw)
                self.pending = "live"
                continue
            if text in ("ctx->in_delay_slot = true;", "ctx->in_delay_slot = false;") or text.startswith("ctx->branch_pc = "):
                if not self.dropPc:
                    self.out.append(raw)
                continue
            if RE_LABEL.match(text):
                if not self.terminated:
                    self.edge(text[:-1], index - 1.5, "    ")
                if self.locals:
                    self.valid = set(self.labelIn[text[:-1]])
                    self.dirty = set(self.dirtyIn[text[:-1]])
                self.out.append(raw)
                self.pending = None
                self.terminated = False
                continue
            if text == "{":
                self.push("plain")
                self.out.append(raw)
                continue
            if text == "}":
                self.pop()
                self.out.append(raw)
                continue
            match = RE_DIRECT.match(text)
            if match:
                self.expectReturnBlock(index - 1)
                index += 2
                target, fallthrough = int(match.group(1), 16), int(match.group(3), 16)
                self.flush(indent)
                self.dirty.clear()
                if "calls" in STEPS and target in NAMES and target not in KEPT:
                    self.emit(indent, "PYR_CALL_DIRECT(%s, 0x%xu, 0x%xu);" % (NAMES[target], target, fallthrough))
                    self.directCalls += 1
                else:
                    self.emit(indent, text)
                    self.emit(indent, "    return;")
                    self.emit(indent, "}")
                    self.keptCalls += 1
                self.reload(indent)
                self.pending = "live"
                self.terminated = False
                continue
            if RE_INDIRECT.match(text):
                self.expectReturnBlock(index - 1)
                index += 2
                self.flush(indent)
                self.dirty.clear()
                self.emit(indent, text)
                self.emit(indent, "    return;")
                self.emit(indent, "}")
                self.reload(indent)
                self.pending = "live"
                self.terminated = False
                continue
            if text == "if (runtime->eeCheckpointDue()) {":
                self.emitPc(indent)
                self.push("cond")
                self.out.append(raw)
                continue
            if re.match(r"^if \(branch_taken_0x[0-9a-f]+\) \{$", text):
                self.push("cond")
                self.out.append(raw)
                continue
            if text == "switch (jumpTarget) {":
                self.push("cond")
                self.out.append(raw)
                continue
            if RE_CASE_GOTO.match(text):
                before = len(self.out)
                self.edge(text.split("goto ")[1][:-1], index - 1, indent + "    ")
                if len(self.out) > before:
                    self.out.insert(before, indent + text.split(" goto ")[0] + " {")
                    self.emit(indent, "    goto " + text.split("goto ")[1])
                    self.emit(indent, "}")
                else:
                    self.out.append(raw)
                continue
            if text == "default: break;":
                self.out.append(raw)
                continue
            if text.endswith("{"):
                raise Unsupported("block: " + re.sub(r"0x[0-9A-Fa-f]+u?|\d+", "N", text)[:40])
            if RE_GOTO.match(text):
                self.edge(RE_GOTO.match(text).group(1), index - 1, indent)
                self.out.append(raw)
                self.terminated = True
                continue
            if text == "return;":
                self.emitPc(indent)
                self.flush(indent)
                self.out.append(raw)
                self.terminated = True
                continue
            if text == "runtime->handleBreak(rdram, ctx);":
                self.emitPc(indent)
                self.flush(indent)
                self.dirty.clear()
                self.out.append(raw)
                self.reload(indent)
                self.terminated = False
                continue
            if RE_TAIL.match(text):
                self.emitPc(indent)
                self.flush(indent)
                self.out.append(raw)
                self.terminated = True
                continue
            if not (text.endswith(";") or text.endswith("}")) or text.count("{") != text.count("}"):
                raise Unsupported("statement shape")
            if re.search(r"ctx->pc|\bgoto\b|\breturn\b|dispatchGuestBranch|\bthrow\b", text):
                raise Unsupported("control flow inside a statement")
            if "runtime->" in text and not re.search(r"runtime->(Load|Store)\d+\(|runtime->SignalException\(", text):
                raise Unsupported("runtime call: " + text[:40])
            if "SignalException" in text:
                self.emitPc(indent)
                self.flush(indent)
                self.dirty.clear()
            rewritten = self.rewriteRegisters(text, indent)
            if args.stack_base or args.assume_ram:
                rewritten = RE_ACCESS.sub(
                    lambda m: "PYR_STACK_%s%s%s(%s" % (m.group(1), m.group(2), m.group(3) or "", m.group(4)), rewritten)
            self.emit(indent, rewritten)
            self.terminated = False
        if self.stack:
            raise Unsupported("unbalanced braces")
        if not self.terminated:
            self.emitPc("    ", required=False)
            self.flush("    ")
        header = ["    uint64_t g%d;" % reg for reg in sorted(self.used)]
        return header + self.out


def rewriteFunction(name, lines):
    body = resolvePreprocessor(lines)
    labelIn = None
    dirtyIn = None
    for attempt in range(80):
        rewriter = FunctionRewriter(name, body, labelIn, dirtyIn)
        out = rewriter.run()
        if not rewriter.locals:
            return rewriter, out
        solved, dirtySolved = rewriter.solveLabels()
        if solved == rewriter.labelIn and dirtySolved == rewriter.dirtyIn:
            return rewriter, out
        labelIn, dirtyIn = solved, dirtySolved
    raise Unsupported("label analysis did not converge")


def rewriteFile(text, stats):
    lines = text.split("\n")
    result = []
    index = 0
    changed = False
    while index < len(lines):
        match = RE_FUNC.match(lines[index])
        if not match:
            result.append(lines[index])
            index += 1
            continue
        end = index + 1
        while lines[end] != "}":
            end += 1
        try:
            if not STEPS - {"vu0"}:
                raise Unsupported("no steps requested")
            rewriter, body = rewriteFunction(match.group(1), lines[index + 1:end])
            stats["direct calls"] += rewriter.directCalls
            stats["dispatched calls"] += rewriter.keptCalls
            stats["functions rewritten"] += 1
            changed = True
        except Unsupported as reason:
            stats["kept: " + str(reason)] += 1
            body = lines[index + 1:end]
        result.append(lines[index])
        result.extend(body)
        result.append("}")
        index = end + 1
    prefix = []
    suffix = []
    if changed:
        prefix.append('#include "runtime/fast_regs.h"')
        if "memory" in STEPS:
            prefix.append('#include "runtime/fast_memory_begin.h"')
            suffix = ['#include "runtime/fast_memory_end.h"']
    if args.optimize:
        prefix = ["#pragma GCC push_options", '#pragma GCC optimize("%s")' % args.optimize] + prefix
        suffix.append("#pragma GCC pop_options")
    if prefix:
        position = next(i for i, line in enumerate(result) if RE_FUNC.match(line))
        result = result[:position] + prefix + result[position:] + suffix + [""]
    return "\n".join(result)


VU0_REG = r"ctx->vu0_(?:vf\[\d+\]|acc)"
VU0_SET = r"_mm_set_epi32\((-1|0), (-1|0), (-1|0), (-1|0)\)"
VU0_TAIL = (r"(?:__m128i mask = (?P<set1>%s); )?(?P<dest>%s) = (?:_mm_blendv_ps|PS2_VBLEND)\((?P=dest), res, "
            r"_mm_castsi128_ps\((?:mask|(?P<set2>%s))\)\); \}" % (VU0_SET, VU0_REG, VU0_SET))
VU0_B = r"(?:(?P<b>%s)|_mm_shuffle_ps\((?P<x>%s), (?P=x), _MM_SHUFFLE\((?P<lane>\d),(?P=lane),(?P=lane),(?P=lane)\)\))" % (VU0_REG, VU0_REG)
RE_VU0_OP = re.compile(r"\{ __m128 res = PS2_V(?P<op>ADD|SUB|MUL)\((?P<a>%s), %s\); %s" % (VU0_REG, VU0_B, VU0_TAIL))
RE_VU0_MADD = re.compile(
    r"\{ __m128 mul_res = PS2_VMUL\((?P<a>%s), %s\); __m128 res = PS2_V(?P<op>ADD|SUB)\(ctx->vu0_acc, mul_res\); %s"
    % (VU0_REG, VU0_B, VU0_TAIL))
RE_VU0_ANY = re.compile(r"PS2_V(?:ADD|SUB|MUL)\(")
VU0_OPS = {"ADD": "Ps2VecOp::Add", "SUB": "Ps2VecOp::Sub", "MUL": "Ps2VecOp::Mul"}


def rewriteVu0(text, stats):
    def emit(match, fused):
        mask = re.search(VU0_SET, match.group("set1") or match.group("set2")).groups()
        bits = sum(1 << (3 - i) for i, value in enumerate(mask) if value == "-1")
        lane = match.group("lane")
        name = ("pyrVu0Madd" if fused else "pyrVu0Op") + ("Lane" if lane else "")
        parameters = "%s, %du" % (VU0_OPS[match.group("op")], bits) + (", %su" % lane if lane else "")
        operands = [match.group("dest")] + (["ctx->vu0_acc"] if fused else []) + [match.group("a"), match.group("x") or match.group("b")]
        stats["vu0: one call"] += 1
        return "%s<%s>(%s);" % (name, parameters, ", ".join(operands))

    text = RE_VU0_MADD.sub(lambda m: emit(m, True), text)
    text = RE_VU0_OP.sub(lambda m: emit(m, False), text)
    stats["vu0: left as generated"] += len(RE_VU0_ANY.findall(text))
    position = text.index("#include")
    return text[:position] + '#include "runtime/lean_vector.h"\n' + text[position:]


RE_INSN_COMMENT = re.compile(r"^([ \t]*)// (0x[0-9a-f]+): 0x[0-9a-f]+ .*$", re.M)


def writeIfChanged(path, text):
    if path.is_file() and not path.is_symlink() and path.stat().st_nlink == 1 and path.read_text() == text:
        return
    if path.exists():
        path.unlink()
    path.write_text(text)


def sameFile(a, b):
    return b.exists() and os.path.samefile(a, b)


def main():
    hot = []
    with open(args.list, newline="") as handle:
        for row in csv.DictReader(handle):
            hot.append("%s_%s.cpp" % (row["name"], row["start"]))
    if args.top:
        hot = hot[: args.top]
    hot = [name for name in hot if (SRC / name).is_file()]
    hotSet = set(hot)
    cold = Path(args.cold_src) if args.cold_src else SRC

    OUT.mkdir(parents=True, exist_ok=True)
    expected = set()
    for entry in sorted(os.listdir(cold)):
        if entry in hotSet or not (cold / entry).is_file():
            continue
        expected.add(entry)
        if sameFile(cold / entry, OUT / entry):
            continue
        if (OUT / entry).exists():
            (OUT / entry).unlink()
        try:
            os.link(cold / entry, OUT / entry)
        except OSError:
            shutil.copy2(cold / entry, OUT / entry)

    stats = Counter()
    for rank, name in enumerate(hot):
        text = (SRC / name).read_text()
        if STEPS - {"vu0"} or args.optimize:
            text = rewriteFile(text, stats)
        if "vu0" in STEPS:
            text = rewriteVu0(text, stats)
        if args.count_hooks:
            text = RE_INSN_COMMENT.sub(lambda m: "%s\n%sPYR_COUNT(%su);" % (m.group(0), m.group(1), m.group(2)), text)
        target = "00hot_%04d_%s" % (rank, name)
        expected.add(target)
        writeIfChanged(OUT / target, text)
    for entry in os.listdir(OUT):
        if entry not in expected:
            (OUT / entry).unlink()
    print("hot files: %d, steps: %s -> %s" % (len(hot), ",".join(sorted(STEPS)) or "none", OUT))
    for key, value in sorted(stats.items()):
        print("  %-48s %d" % (key, value))


main()
