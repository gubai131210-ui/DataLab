"""Repeat both Qt worksheet-to-PDF fixtures in one Windows process.

Install psutil and the dependencies of verify_monitoring_pdf.py. Pass a fresh
output directory. Raw samples and the Qt log stay there for local inspection.
No timing or memory measurement is treated as a leak verdict.
"""

import argparse
import csv
import json
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time

import psutil


def observe(process, start, seconds, samples):
    watched = psutil.Process(process.pid)
    deadline = start + seconds
    while process.poll() is None:
        elapsed = time.monotonic() - start
        if elapsed >= seconds:
            raise TimeoutError(f"Qt run exceeded {seconds} seconds")
        try:
            mem = watched.memory_info()
            samples.append((round(elapsed, 3), mem.peak_wset, mem.private, watched.num_handles()))
        except psutil.NoSuchProcess:
            break
        try:
            process.wait(timeout=max(0, min(0.1, deadline - time.monotonic())))
        except subprocess.TimeoutExpired:
            pass
    code = process.wait(timeout=max(0, deadline - time.monotonic()))
    elapsed = time.monotonic() - start
    if elapsed > seconds:
        raise TimeoutError(f"Qt run exceeded {seconds} seconds")
    if code:
        raise RuntimeError("Qt test failed. See monitoring.qtlog")
    if len(samples) < 4:
        raise RuntimeError("Too few samples to measure four intervals")
    return round(elapsed, 2)


def run_qt(binary, folder, rounds, seconds):
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", DATALAB_MONITORING_STRESS="1",
               DATALAB_MONITORING_EVIDENCE=str(folder))
    # QtTest also counts qInfo timings against its default 2,000-message cap.
    # Each round emits at least four timings and two offscreen plugin messages.
    budget = max(2000, 16 * rounds)
    args = [str(binary), *(["largeWorksheetToReport"] * rounds),
            "-maxwarnings", str(budget), "-o", "monitoring.qtlog,txt"]
    samples = []
    with (folder / "console.log").open("wb") as log:
        start = time.monotonic()
        process = subprocess.Popen(args, cwd=folder, env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            elapsed = observe(process, start, seconds, samples)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
            with (folder / "samples.csv").open("w", newline="", encoding="utf-8") as raw:
                writer = csv.writer(raw)
                writer.writerow(("seconds", "peak_working_set_bytes", "private_bytes", "handles"))
                writer.writerows(samples)
    return elapsed, samples


def resources(samples):
    n = len(samples)
    quarters = [samples[n * i // 4:n * (i + 1) // 4] for i in range(4)]
    return {
        "sample_count": n,
        "peak_working_set_mib": round(max(s[1] for s in samples) / 2**20, 2),
        "max_sampled_private_mib": round(max(s[2] for s in samples) / 2**20, 2),
        "private_mib_medians_by_quarter": [
            round(statistics.median(s[2] for s in q) / 2**20, 2) for q in quarters],
        "handle_medians_by_quarter": [statistics.median(s[3] for s in q) for q in quarters],
    }


def timings(log, rounds):
    if "Maximum amount of warnings exceeded" in log:
        raise ValueError("QtTest truncated the timing log. The run cannot be certified.")
    if len(re.findall(r"PASS\s*:\s*MonitoringInteractionTest::largeWorksheetToReport\(\)", log)) != rounds:
        raise ValueError("Unexpected number of completed rounds")
    result = {}
    for name, size in (("historical_t2", 100000), ("mean_shift_pelt", 250000)):
        events = re.findall(rf"{name} \d+ rows, times \(ms\): analysis (\d+) workspace (\d+) six PDFs (\d+)", log)
        links = re.findall(rf"\b{size} select / redraw \(ms\) (\d+) read back, clear / redraw \(ms\) (\d+)", log)
        if len(events) != rounds or len(links) != rounds:
            raise ValueError(f"Incomplete {name} timings. Check monitoring.qtlog")
        columns = ("analysis", "workspace", "six_pdfs", "selection", "readback_clear")
        rows = [a + b for a, b in zip(events, links)]
        result[name] = {}
        for key, values in zip(columns, zip(*rows)):
            v = [int(x) for x in values]
            result[name][key] = {"min": min(v), "median": statistics.median(v), "max": max(v)}
    return result


def readback(folder):
    # The verifier prints the file and the exact failure before returning a nonzero exit code.
    verify = Path(__file__).with_name("verify_monitoring_pdf.py")
    result = subprocess.run([sys.executable, str(verify), str(folder), "--stress"],
                            stdout=subprocess.PIPE, timeout=180)
    (folder / "pdf-readback.json").write_bytes(result.stdout)
    if result.returncode:
        sys.stderr.write(result.stdout.decode("utf-8", errors="replace"))
        raise SystemExit(result.returncode)
    return json.loads(result.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="Compiled monitoring_interaction_test.exe")
    parser.add_argument("folder", type=Path, help="A new output directory")
    parser.add_argument("--rounds", type=int, default=20)
    parser.add_argument("--timeout", type=int, default=1800, help="Qt process timeout in seconds")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This sampler uses Windows process counters")
    if not args.binary.is_file() or not 1 <= args.rounds <= 1000 or args.timeout < 1:
        parser.error("Provide an existing binary, 1 to 1000 rounds and a positive timeout")
    folder = args.folder.resolve()
    if folder.exists():
        parser.error("Choose a new output directory to preserve existing results")
    folder.mkdir(parents=True)
    elapsed, samples = run_qt(args.binary.resolve(), folder, args.rounds, args.timeout)
    log = (folder / "monitoring.qtlog").read_text("utf-8", errors="replace")
    timing = timings(log, args.rounds)
    # Qt overwrites each template on every round. Only the final set is present.
    result = {
        "rounds": args.rounds, "qt_seconds": elapsed, "pdf_writes": 12 * args.rounds,
        "last_set_pdf_readback": readback(folder),
        "process": resources(samples), "timing_ms": timing,
    }
    text = json.dumps(result, indent=2) + "\n"
    (folder / "monitoring-desktop.json").write_text(text, encoding="utf-8")
    print(text, end="")


if __name__ == "__main__":
    main()
