#!/usr/bin/env python3
"""Run the Lab6 priority user program under Stride/CFS and validate CPU shares.

The program forks five children with priorities 1..5. Under Stride and the
simplified CFS their accumulated loop counts should be ordered and roughly
proportional to their priorities, rather than nearly equal as under Round
Robin.
"""

import argparse
import math
import re
import subprocess
import sys
from pathlib import Path


CHILD_RE = re.compile(r"child pid (\d+), acc (\d+), time (\d+)")
CLASS_RE = re.compile(r"sched class: (\S+)")


def run_priority(code_dir: Path, scheduler: str, timeout: int) -> str:
    if scheduler == "cfs":
        select = ["USE_CFS_SCHED=1"]
    elif scheduler == "rr":
        select = ["USE_CFS_SCHED=0", "USE_STRIDE_SCHED=0"]
    else:
        select = ["USE_CFS_SCHED=0", "USE_STRIDE_SCHED=1"]

    subprocess.run(["make", "clean"], cwd=code_dir, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(["make", "-j4", *select], cwd=code_dir, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    try:
        proc = subprocess.run(
            ["timeout", str(timeout), "make", "qemu", *select],
            cwd=code_dir,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )
        return proc.stdout
    except subprocess.TimeoutExpired as exc:
        return exc.stdout or ""


def pearson(xs, ys):
    n = len(xs)
    mx = sum(xs) / n
    my = sum(ys) / n
    num = sum((x - mx) * (y - my) for x, y in zip(xs, ys))
    dx = math.sqrt(sum((x - mx) ** 2 for x in xs))
    dy = math.sqrt(sum((y - my) ** 2 for y in ys))
    return num / (dx * dy) if dx and dy else 0.0


def validate(output: str, expected_class: str, check_priority: bool) -> bool:
    ok = True

    class_match = CLASS_RE.search(output)
    sched_class = class_match.group(1) if class_match else "<missing>"
    print(f"sched class: {sched_class}")
    if sched_class != expected_class:
        print(f"FAIL: expected {expected_class}")
        ok = False

    children = {}
    for pid_s, acc_s, time_s in CHILD_RE.findall(output):
        children[int(pid_s)] = (int(acc_s), int(time_s))

    if len(children) != 5:
        print(f"FAIL: expected 5 child results, found {len(children)}")
        return False

    # Children are forked in priority order 1..5, so ascending pid maps to
    # ascending priority in priority.c.
    pids = sorted(children)
    priorities = list(range(1, 6))
    accs = [children[pid][0] for pid in pids]

    for pid, prio, acc in zip(pids, priorities, accs):
        print(f"priority {prio} (pid {pid}): acc={acc}, time={children[pid][1]}")

    # Monotonicity is the basic correctness signal for priority scheduling.
    # The Round Robin baseline is intentionally expected to be nearly flat.
    if check_priority:
        for i in range(1, len(accs)):
            if accs[i] < accs[i - 1]:
                print(f"FAIL: acc decreased from priority {i} to {i + 1}")
                ok = False

    total = sum(accs)
    shares = [acc / total for acc in accs]
    expected = [p / sum(priorities) for p in priorities]
    for prio, share, exp in zip(priorities, shares, expected):
        print(f"priority {prio}: share={share:.3f} (ideal {exp:.3f})")

    corr = pearson(priorities, accs)
    ratio = accs[-1] / accs[0] if accs[0] else 0.0
    print(f"priority/acc Pearson correlation: {corr:.3f}")
    print(f"acc(priority 5) / acc(priority 1): {ratio:.2f}")

    if check_priority:
        if corr < 0.95:
            print("FAIL: accumulated work is not strongly correlated with priority")
            ok = False
        if ratio < 2.2:
            print("FAIL: priority-5 work is not sufficiently larger than priority-1")
            ok = False

    return ok


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--rr", action="store_true",
                        help="also run Round Robin as a near-equal baseline")
    parser.add_argument("--cfs", action="store_true",
                        help="also run the simplified CFS scheduler")
    parser.add_argument("--timeout", type=int, default=45)
    parser.add_argument("--log", type=Path, default=None,
                        help="write the Stride QEMU output to this file")
    parser.add_argument("--cfs-log", type=Path, default=None,
                        help="write the CFS QEMU output to this file")
    args = parser.parse_args()

    code_dir = Path(__file__).resolve().parents[2]

    stride_output = run_priority(code_dir, "stride", args.timeout)
    if args.log:
        args.log.parent.mkdir(parents=True, exist_ok=True)
        args.log.write_text(stride_output, encoding="utf-8")

    print("=== Stride scheduler ===")
    ok = validate(stride_output, "stride_scheduler", check_priority=True)

    if args.cfs:
        cfs_output = run_priority(code_dir, "cfs", args.timeout)
        if args.cfs_log:
            args.cfs_log.parent.mkdir(parents=True, exist_ok=True)
            args.cfs_log.write_text(cfs_output, encoding="utf-8")
        print("\n=== Simplified CFS scheduler ===")
        ok = validate(cfs_output, "cfs_scheduler", check_priority=True) and ok

    if args.rr:
        rr_output = run_priority(code_dir, "rr", args.timeout)
        print("\n=== Round Robin baseline ===")
        validate(rr_output, "RR_scheduler", check_priority=False)

    print("\nRESULT:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
