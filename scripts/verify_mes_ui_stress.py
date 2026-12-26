"""Run large offline Qt table tests separately so their process peaks remain comparable."""
import argparse
import csv
import os
from pathlib import Path
import subprocess
import tempfile
import time

import psutil

CASES = {
    "long_and_wide_views_preserve_all_measurement_positions": 1000000,
    "long_diagnostics_and_labels_share_storage": 1000000,
    "profile_roundtrip_and_merge_are_linear_in_task_count": 100000,
}


def check_program(program, name, log):
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", DATALAB_MES_STRESS_ROWS="1000000")
    command = [str(program), "--suite=ui", name, "-o", f"{log},txt"]
    start = time.monotonic()
    peak = 0
    with subprocess.Popen(command, env=env) as process:
        try:
            observer = psutil.Process(process.pid)
            while process.poll() is None:
                if time.monotonic() - start > 300:
                    raise TimeoutError(f"Timeout in {name}")
                try:
                    info = observer.memory_info()
                    peak = max(peak, getattr(info, "peak_wset", info.rss))
                except psutil.NoSuchProcess:
                    break
                try:
                    process.wait(timeout=0.05)
                except subprocess.TimeoutExpired:
                    pass
            process.wait(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    report = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
    if process.returncode or f"PASS   : UiPagesTest::{name}()" not in report:
        raise RuntimeError(f"{name} failed (exit {process.returncode})\n{report[-2000:]}")
    elapsed = round(1000 * (time.monotonic() - start))
    print(name, elapsed, "ms", peak // 1024, "KiB peak", flush=True)
    for line in report.splitlines():
        if line.startswith("QINFO"):
            print(line, flush=True)
    return elapsed, peak // 1024


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path, help="Mes_For_Q_Tests executable")
    parser.add_argument("--csv", required=True, type=Path)
    parser.add_argument("--temp-root", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.temp_root) as temp:
        with args.csv.open("w", encoding="utf-8", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["test", "records", "wall_ms", "peak_working_kib"])
            for name, count in CASES.items():
                measured = check_program(args.exe.resolve(), name, Path(temp) / f"{name}.txt")
                writer.writerow([name, count, *measured])
                output.flush()


if __name__ == "__main__":
    main()
