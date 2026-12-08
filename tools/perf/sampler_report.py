#!/usr/bin/env python3
"""Reports on a tools/perf/sampler.c profile.

    tools/perf/sampler_report.py PROF BINARY [--thread NAME|TID] [--top N] [--callers FUNCTION]
                                 [--from S] [--to S] [--timeline] [--libs DIR]
    tools/perf/sampler_report.py TRACE BINARY --stacks [--top N] [--libs DIR]

PROF is the SAMPLER_OUT the run used (PROF.samples, PROF.maps, PROF.threads).
BINARY is the unstripped executable of the build that ran (the staged one is
stripped), e.g. build/portmaster/build/bin/SpartaNative.

Prints the threads by samples, then for the busiest thread (or the one asked
for) the functions by samples: the generated game code is grouped as
"recompiled unit NNNN", library code by library. --callers FUNCTION shows, on
arm64, which functions the samples inside FUNCTION return to (the link
register), a first idea of where a leaf function is called from.
--from and --to keep the samples between those seconds from start-up.
--libs DIR names functions in shared libraries copied from the machine that
ran into DIR (by file name): a stripped library has only its exported
symbols, so a name there is "the nearest export before", shown with +offset.
--stacks reports a tools/perf/ioctl_trace.c trace (TRACE.stacks and
TRACE.maps) instead: its call stacks by total time, named.
--timeline prints, for every two seconds, the samples of the thread and the
share of them in the renderer (portablekit::gpu) and in recompiled code, to
find a phase of the run before reporting on it.
Needs llvm-nm (any version) on the PATH, or LLVM_NM.
"""
import bisect
import collections
import os
import re
import struct
import subprocess
import sys


def load_samples(prof):
    with open(prof + ".samples", "rb") as f:
        magic, count = struct.unpack("<II", f.read(8))
        if magic != 0x31504D53:
            sys.exit("not a sampler profile")
        data = f.read(count * 24)
    return [struct.unpack_from("<QQII", data, i * 24) for i in range(count)]


def load_maps(prof):
    maps = []
    for line in open(prof + ".maps"):
        parts = line.split()
        if len(parts) < 6 or "x" not in parts[1]:
            continue
        lo, hi = (int(x, 16) for x in parts[0].split("-"))
        maps.append((lo, hi, int(parts[2], 16), parts[5]))
    return sorted(maps)


def load_threads(prof):
    names = {}
    if os.path.exists(prof + ".threads"):
        for line in open(prof + ".threads"):
            tid, _, name = line.strip().partition(" ")
            if tid.isdigit():
                names[int(tid)] = name
    return names


def elf_segments(path):
    """(p_offset, p_vaddr, p_filesz) of the executable LOAD segments."""
    with open(path, "rb") as f:
        head = f.read(64)
        phoff = struct.unpack_from("<Q", head, 32)[0]
        phentsize, phnum = struct.unpack_from("<HH", head, 54)
        f.seek(phoff)
        table = f.read(phentsize * phnum)
    segs = []
    for i in range(phnum):
        p_type, p_flags, p_offset, p_vaddr, _, p_filesz = struct.unpack_from("<IIQQQQ", table, i * phentsize)
        if p_type == 1 and p_flags & 1:
            segs.append((p_offset, p_vaddr, p_filesz))
    return segs


def symbols(path, dynamic=False):
    nm = os.environ.get("LLVM_NM", "llvm-nm")
    flags = ["-D"] if dynamic else []
    out = subprocess.run([nm, "-C", "--defined-only", "-n", *flags, path], capture_output=True, text=True,
                         check=True).stdout
    addrs, names = [], []
    for line in out.splitlines():
        parts = line.split(" ", 2)
        if len(parts) == 3 and parts[1] in "tTwW":
            addrs.append(int(parts[0], 16))
            names.append(parts[2])
    return addrs, names


UNIT = re.compile(r"recomp_unit_(\d+)")


def group(name):
    m = UNIT.search(name)
    if m:
        return f"recompiled unit {m.group(1)}"
    name = name.replace("(anonymous namespace)", "{anon}")
    name = re.sub(r"\(.*", "", name)  # drop the parameter list
    return name


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        sys.exit(__doc__)
    prof, binary = args[0], args[1]
    want_thread, top, callers = None, 40, None
    t_from, t_to, timeline, libs, stacks = 0.0, 1e9, False, None, False
    i = 2
    while i < len(args):
        if args[i] == "--thread":
            want_thread = args[i + 1]; i += 2
        elif args[i] == "--top":
            top = int(args[i + 1]); i += 2
        elif args[i] == "--callers":
            callers = args[i + 1]; i += 2
        elif args[i] == "--from":
            t_from = float(args[i + 1]); i += 2
        elif args[i] == "--to":
            t_to = float(args[i + 1]); i += 2
        elif args[i] == "--stacks":
            stacks = True; i += 1
        elif args[i] == "--libs":
            libs = args[i + 1]; i += 2
        elif args[i] == "--timeline":
            timeline = True; i += 1
        else:
            sys.exit(f"unknown argument {args[i]}")

    samples = [] if stacks else [s for s in load_samples(prof) if t_from * 1000 <= s[3] < t_to * 1000]
    maps = load_maps(prof)
    names = load_threads(prof)
    starts = [m[0] for m in maps]
    exe = os.path.basename(binary)
    segs = elf_segments(binary)
    addrs, syms = symbols(binary)

    lib_info = {}

    def library(base):
        if base not in lib_info:
            path = os.path.join(libs, base) if libs else None
            if path and os.path.exists(path):
                la, ls = symbols(path, dynamic=True)
                lib_info[base] = (elf_segments(path), la, ls)
            else:
                lib_info[base] = None
        return lib_info[base]

    def vaddr_of(file_off, segments):
        for p_offset, p_vaddr, p_filesz in segments:
            if p_offset <= file_off < p_offset + p_filesz:
                return file_off - p_offset + p_vaddr
        return None

    def resolve(pc):
        k = bisect.bisect_right(starts, pc) - 1
        if k < 0 or pc >= maps[k][1]:
            return "[unknown]"
        lo, _, off, path = maps[k]
        base = os.path.basename(path)
        file_off = pc - lo + off
        if base not in (exe, "Sparta", "SpartaNative"):
            info = library(base)
            if info is None:
                return f"[{base}]"
            vaddr = vaddr_of(file_off, info[0])
            j = bisect.bisect_right(info[1], vaddr) - 1 if vaddr is not None else -1
            if j < 0:
                return f"[{base}]"
            return f"[{base}] {info[2][j]}+0x{vaddr - info[1][j]:x}"
        vaddr = vaddr_of(file_off, segs)
        if vaddr is None:
            return "[outside text]"
        j = bisect.bisect_right(addrs, vaddr) - 1
        return group(syms[j]) if j >= 0 else "[no symbol]"

    if stacks:
        rows = []
        for line in open(prof + ".stacks"):
            parts = line.split()
            calls, us, request, w0, w1 = int(parts[0]), int(parts[1]), parts[2], parts[3], parts[4]
            # Return addresses point after the call: name the call itself.
            frames = [resolve(int(a, 16) - 1) for a in parts[5:]]
            rows.append((us, calls, request, w0, w1, frames))
        total_us = sum(r[0] for r in rows)
        total_calls = sum(r[1] for r in rows)
        print(f"{total_calls} ioctl calls, {total_us / 1000:.0f} ms in all")
        by_bridge = collections.Counter()
        by_bridge_calls = collections.Counter()
        for us, calls, request, w0, w1, frames in rows:
            by_bridge[(request, w0, w1)] += us
            by_bridge_calls[(request, w0, w1)] += calls
        print("\nby request (and bridge group/function):")
        for key, us in by_bridge.most_common(12):
            print(f"  {us / 1000:8.1f} ms {by_bridge_calls[key]:7d} calls  {key[0]} {key[1]}/{key[2]}")
        # The first frame outside the driver and the C library is the caller.
        print("\nby the first caller outside the driver:")
        by_caller = collections.Counter()
        by_caller_calls = collections.Counter()
        for us, calls, request, w0, w1, frames in rows:
            outside = [f for f in frames if not f.startswith("[")]
            key = " < ".join(outside[:3]) if outside else " < ".join(frames[:3])
            by_caller[key] += us
            by_caller_calls[key] += calls
        for key, us in by_caller.most_common(top):
            print(f"  {us / 1000:8.1f} ms {by_caller_calls[key]:7d} calls  {key[:230]}")
        print("\nwhole stacks, by time:")
        for us, calls, request, w0, w1, frames in sorted(rows, reverse=True)[:8]:
            print(f"  {us / 1000:8.1f} ms {calls:7d} calls  {request} {w0}/{w1}")
            for f in frames:
                print(f"      {f[:150]}")
        return

    by_thread = collections.Counter(s[2] for s in samples)
    total = len(samples)
    print(f"{total} samples")
    for tid, n in by_thread.most_common(8):
        print(f"  {n:7d} {100.0 * n / total:5.1f}%  tid {tid} {names.get(tid, '')}")
    if want_thread is None:
        tid = by_thread.most_common(1)[0][0]
    elif want_thread.isdigit():
        tid = int(want_thread)
    else:
        tid = next(t for t, name in names.items() if want_thread in name)
    mine = [s for s in samples if s[2] == tid]
    print(f"\nthread {tid} {names.get(tid, '')}: {len(mine)} samples")
    cache = {}

    def name_of(pc):
        if pc not in cache:
            cache[pc] = resolve(pc)
        return cache[pc]

    if timeline:
        buckets = collections.defaultdict(list)
        for s in mine:
            buckets[s[3] // 2000].append(name_of(s[0]))
        print("  second  samples  renderer  recompiled  kernel")
        for b in sorted(buckets):
            names_b = buckets[b]
            gpu = sum(1 for n in names_b if "portablekit::gpu" in n or "libVK" in n or "libsrv" in n)
            rec = sum(1 for n in names_b if n.startswith("recompiled unit"))
            ker = sum(1 for n in names_b if "Kernel::" in n or "vdso" in n)
            k = len(names_b)
            print(f"  {b * 2:6d}  {k:7d}  {100 * gpu / k:7.0f}%  {100 * rec / k:9.0f}%  {100 * ker / k:5.0f}%")
        return
    funcs = collections.Counter(name_of(s[0]) for s in mine)
    units = sum(n for f, n in funcs.items() if f.startswith("recompiled unit"))
    print(f"  recompiled game code in all: {100.0 * units / max(1, len(mine)):.1f}%")
    for f, n in funcs.most_common(top):
        print(f"  {n:6d} {100.0 * n / len(mine):5.1f}%  {f[:150]}")
    if callers:
        inside = [s for s in mine if callers in name_of(s[0])]
        back = collections.Counter(name_of(s[1]) for s in inside if s[1])
        print(f"\nreturn addresses of the {len(inside)} samples in '{callers}':")
        for f, n in back.most_common(15):
            print(f"  {n:6d} {100.0 * n / max(1, len(inside)):5.1f}%  {f[:150]}")


if __name__ == "__main__":
    main()
