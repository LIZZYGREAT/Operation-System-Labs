#!/usr/bin/env python3
"""Build six kernels, run three fresh QEMU boots each, or replay a saved log."""
import argparse
import csv
import os
import re
import subprocess
import tempfile
from datetime import datetime
from pathlib import Path
from statistics import mean
from zoneinfo import ZoneInfo

CODE = Path(__file__).resolve().parents[2]
POLICIES = ("fifo", "sjf", "mlfq", "rr", "stride", "cfs")
WORK = {"equal": [24] * 5, "mixed": [60, 16, 4, 12, 8],
        "interactive": [40, 40, 10, 10, 10], "stream": [120] + [4] * 8}
FIELDS = "pid hint arrival first finish wait max_wait cpu window runs switches".split()
QEMU = ["qemu-system-riscv64", "-machine", "virt", "-nographic", "-bios", "default",
        "-device", "loader,file=bin/ucore.img,addr=0x80200000"]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def boot():
    # initproc deliberately panics after the final memory check. Stop there.
    with tempfile.TemporaryFile() as output:
        proc = subprocess.Popen(QEMU, cwd=CODE, stdout=output, stderr=subprocess.STDOUT)
        try:
            for _ in range(150):
                try:
                    proc.wait(timeout=0.1)
                    break
                except subprocess.TimeoutExpired:
                    if b"initproc exit." in os.pread(output.fileno(), 4096, max(0, output.tell() - 4096)):
                        break
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
        output.seek(0)
        return output.read().decode(errors="replace").replace("\r", "")


def run(log):
    with log.open("w") as out:
        for policy in POLICIES:
            subprocess.run(["make", "clean"], cwd=CODE, check=True, stdout=subprocess.DEVNULL)
            build = ["make", "-j4", "BENCH=1", f"SCHED={policy}"]
            subprocess.run(build, cwd=CODE, check=True, stdout=subprocess.DEVNULL)
            for repeat in range(1, 4):
                stamp = datetime.now(ZoneInfo("Asia/Shanghai")).isoformat(timespec="seconds")
                print(f"=== {policy} {repeat} {stamp} ===", file=out)
                if repeat == 1:
                    print("$ make clean &&", *build, file=out)
                print("$", *QEMU, file=out)
                raw = boot()
                print(raw.rstrip(), file=out, flush=True)
                parse(policy, repeat, stamp, raw)
                print(stamp, policy, repeat, "PASS", flush=True)


def parse(policy, repeat, stamp, raw):
    expected = ("RR" if policy == "rr" else policy) + "_scheduler"
    require(f"sched class: {expected}\n" in raw, "wrong policy")
    require("all user-mode processes have quit." in raw and "user panic" not in raw
            and raw.count("kernel panic") == 1 and re.search(
                r"init check memory pass\.\s+kernel panic at kern/process/proc.c:\d+:\s+initproc exit\.", raw),
            "incomplete run or unexpected panic")
    cases = re.findall(r"^BEGIN (\w+)\n(.*?)^END \1$", raw, re.M | re.S)
    require([name for name, _ in cases] == list(WORK), "missing or duplicate scenario")
    rows = []
    for name, block in cases:
        jobs = []
        for line in block.splitlines():
            tokens = line.split()
            require(len(tokens) == len(FIELDS) + 1 and tokens[0] == "JOB", line)
            jobs.append(dict(zip(FIELDS, map(int, tokens[1:]))))
        jobs.sort(key=lambda j: j["pid"])
        if name == "stream":
            require(jobs.pop(0)["hint"] == 1, "missing producer")
        require([j["hint"] for j in jobs] == WORK[name], "bad workload")
        require(len({j["pid"] for j in jobs}) == len(jobs), "duplicate pid")
        if name == "equal":
            require(sum(j["window"] for j in jobs) == 25, "incomplete fairness window")
        if policy in ("fifo", "sjf") and name in ("mixed", "equal"):
            order = sorted(jobs, key=lambda j: (j["first"], j["finish"]))
            key = (lambda j: j["pid"]) if policy == "fifo" else (lambda j: (j["hint"], j["pid"]))
            require(order == sorted(jobs, key=key), "bad non-preemptive order")
        for j in jobs:
            response = j["first"] - j["arrival"]
            turnaround = j["finish"] - j["arrival"]
            require(0 <= response <= j["max_wait"] <= j["wait"] <= turnaround
                    and j["cpu"] + j["wait"] == turnaround
                    and 1 <= j["switches"] <= j["runs"], f"inconsistent counters {j}")
            rows.append(dict(started=stamp, policy=policy, repeat=repeat, scenario=name,
                             **j, response_ms=response * 10, turnaround_ms=turnaround * 10))
    return rows


def metrics(jobs):
    duration = max(j["finish"] for j in jobs) - min(j["arrival"] for j in jobs)
    result = dict(response_ms=mean(j["response_ms"] for j in jobs),
                  turnaround_ms=mean(j["turnaround_ms"] for j in jobs),
                  wait_ms=mean(j["wait"] * 10 for j in jobs),
                  max_wait_ms=max(j["max_wait"] for j in jobs) * 10,
                  jobs_per_s=len(jobs) * 100 / duration,
                  runs=sum(j["runs"] for j in jobs),
                  switches=sum(j["switches"] for j in jobs))
    if jobs[0]["scenario"] == "equal":
        shares = [j["window"] for j in jobs]
        result["jain"] = sum(shares)**2 / (len(jobs) * sum(x*x for x in shares))
    return result


def save_csv(path, rows):
    with path.open("w", newline="") as out:
        writer = csv.DictWriter(out, fieldnames=rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def summarize(log, directory):
    runs = re.split(r"^=== (\w+) (\d+) (\S+) ===\n", log.read_text(), flags=re.M)
    require(len(runs) == 1 + 4 * len(POLICIES) * 3, "incomplete log")
    rows, groups = [], {}
    for i in range(1, len(runs), 4):
        policy, repeat, stamp, raw = runs[i:i+4]
        batch = parse(policy, int(repeat), stamp, raw)
        rows.extend(batch)
        for scenario in WORK:
            groups[policy, scenario, int(repeat)] = metrics(
                [j for j in batch if j["scenario"] == scenario])
    summary = []
    for policy in POLICIES:
        for name in WORK:
            samples = [groups[policy, name, i] for i in range(1, 4)]
            row = dict(policy=policy, scenario=name)
            for key in dict.fromkeys([*samples[0], "jain"]):
                values = [s[key] for s in samples if key in s]
                for fn in (mean, min, max):
                    row[f"{key}_{fn.__name__}"] = round(fn(values), 4) if values else ""
            summary.append(row)
    save_csv(directory / "challenge1-results.csv", rows)
    save_csv(directory / "challenge1-summary.csv", summary)
    print(f"{len(groups)} scenarios, {len(rows)} workers, {len(summary)} comparisons PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, help="output directory (default: new temporary directory)")
    parser.add_argument("--replay", type=Path, help="read an existing QEMU log without building")
    args = parser.parse_args()
    if args.out is None:
        args.out = Path(tempfile.mkdtemp(prefix="lab6-challenge1-"))
    args.out.mkdir(parents=True, exist_ok=True)
    print("Results:", args.out)
    log = args.replay or args.out / "challenge1-qemu.log"
    if not args.replay:
        try:
            run(log)
        finally:
            subprocess.run(["make", "clean"], cwd=CODE, check=True, stdout=subprocess.DEVNULL)
    summarize(log, args.out)
