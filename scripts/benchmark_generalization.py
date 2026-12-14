"""Benchmark a compiled generalization_probe and sample a long-lived process."""
import argparse
import csv
import math
import statistics
import subprocess
import threading
import time
from pathlib import Path

import psutil


def run(exe, jobs, filename, seconds=0, timeout=180):
    # Each process owns the datasets it generates. Do not measure Python's heap.
    with subprocess.Popen([str(exe.resolve())], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True, bufsize=1) as child, filename.open("w", newline="") as stream:
        process = psutil.Process(child.pid)
        stop = threading.Event()
        peak = [0]
        timed_out = threading.Event()
        deadline = float("inf")
        started = time.monotonic()

        def sample():
            while not stop.wait(.05):
                try:
                    peak[0] = max(peak[0], process.memory_info().rss)
                    if time.monotonic() > deadline and child.poll() is None:
                        timed_out.set()
                        child.kill()
                        return
                except psutil.NoSuchProcess:
                    return

        sampler = threading.Thread(target=sample, daemon=True)
        sampler.start()
        writer = csv.writer(stream)
        writer.writerow(("cycle", "kind", "n", "p", "fit_ms", "elapsed_s", "rss_after_mib",
                         "private_after_mib", "peak_rss_mib", "handles", "status"))
        cycle = 0
        history = []
        try:
            while True:
                cycle += 1
                for kind, n, p in jobs:
                    deadline = time.monotonic() + timeout
                    child.stdin.write(f"{kind} {n} {p}\n")
                    child.stdin.flush()
                    reply = child.stdout.readline().split()
                    deadline = float("inf")
                    if timed_out.is_set():
                        raise TimeoutError(f"Cycle {cycle}, {kind} {n}x{p} timed out after {timeout}s")
                    if len(reply) != 2:
                        raise RuntimeError(f"Probe stopped or invalid reply {reply}")
                    ms, status = reply
                    mem = process.memory_info()
                    private = getattr(mem, "private", mem.vms) / 2**20
                    handles = (process.num_handles() if hasattr(process, "num_handles")
                               else process.num_fds())
                    high_water = max(peak[0], getattr(mem, "peak_wset", mem.rss)) / 2**20
                    elapsed = time.monotonic() - started
                    writer.writerow((cycle, kind, n, p, ms, round(elapsed, 3), mem.rss / 2**20,
                                     private, high_water, handles, status))
                    stream.flush()
                    if not math.isfinite(float(ms)) or status != "PASS":
                        raise RuntimeError(f"Incorrect result for {kind} {n}x{p}")
                history.append(private)
                if seconds == 0 or cycle % 50 == 0:
                    print(filename.name, cycle, round(elapsed, 2), round(float(ms), 2),
                          round(private, 1), round(high_water, 1), handles, flush=True)
                if elapsed >= seconds:
                    break
        finally:
            stop.set()
            sampler.join()
            child.stdin.close()
            try:
                code = child.wait(timeout=30)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
                raise
            if code != 0 and not timed_out.is_set():
                raise RuntimeError(f"Probe exited with code {code}")
        if seconds:
            width = max(1, min(50, len(history) // 4))
            print("Cycles", cycle, "elapsed", elapsed, "private MiB, first/last median",
                  statistics.median(history[:width]), statistics.median(history[-width:]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--seconds", type=int, default=0, help="Run alternating loads for this duration")
    parser.add_argument("--baseline", action="store_true", help="Only run the shared regression jobs")
    parser.add_argument("--timeout", type=float, default=180, help="Time limit per load in seconds")
    args = parser.parse_args()
    if not math.isfinite(args.timeout) or args.timeout <= 0 or args.seconds < 0:
        parser.error("Timeout must be positive and duration cannot be negative")
    if args.baseline and args.seconds:
        parser.error("A baseline probe cannot run nested K selection")
    args.output.mkdir(parents=True, exist_ok=True)
    if args.seconds > 0:
        run(args.probe, [("load", 65536, 8), ("classload", 4096, 4), ("load", 131072, 8)],
            args.output / "soak.csv", args.seconds, args.timeout)
    else:
        for n, p in [(32768, 8), (32768, 16), (131072, 8)]:
            run(args.probe, [("load", n, p)] * 3, args.output / f"reg-{n}-{p}.csv", timeout=args.timeout)
        if not args.baseline:
            run(args.probe, [("load", 1048576, 12)], args.output / "million.csv", timeout=args.timeout)
            run(args.probe, [("classload", 65536, 4)], args.output / "nested.csv", timeout=args.timeout)


if __name__ == "__main__":
    main()
