"""Check every imported value, row identity and type on synthetic MES wide tables."""
import argparse
import csv
import os
from pathlib import Path
import statistics
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def build(root, output, compiler, projection):
    include = root / "src"
    sources = [ROOT / "tests/numeric/mes_import_probe.cpp", include / "domain/column_extract.cpp",
               include / "application/mes/mes_table_adapter.cpp"]
    command = [compiler, "-std=c++17", "-O2", f"-I{include}", *sources, "-o", output]
    if projection:
        command.append("-DDATALAB_PROBE_ROW_READER")
    if os.name == "nt":
        command.append("-lpsapi")
    subprocess.run(command, check=True, cwd=output.parent)
    return output


def measure(programs, writer, count, time_mode, path, passes):
    samples = {name: [] for name, _ in programs}
    for p in range(passes):
        for name, exe in programs if p % 2 == 0 else reversed(programs):
            command = [str(exe), str(count), time_mode, path]
            response = subprocess.check_output(command, text=True, timeout=240).strip().split(",")
            if len(response) != 5 or int(response[0]) != count or int(response[1]) != count * 8:
                raise RuntimeError(f"Incorrect table dimensions: {response}")
            writer.writerow([name, path, time_mode, p + 1, *response])
            samples[name].append((float(response[2]), int(response[4])))
    for name, sample in samples.items():
        print(name, path, time_mode, count, "rows",
              round(statistics.median(time for time, _ in sample), 2), "ms median",
              max(size for _, size in sample), "KiB peak (Windows)", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline-root", type=Path, help="Earlier checkout with mes_table_adapter.cpp")
    parser.add_argument("--compiler", default="g++")
    parser.add_argument("--csv", type=Path, required=True)
    parser.add_argument("--temp-root", type=Path)
    parser.add_argument("--rows", type=int, default=100000)
    parser.add_argument("--project-rows", type=int, default=0, help="Optional on-demand row source")
    parser.add_argument("--passes", type=int, default=5)
    args = parser.parse_args()
    if not 1 <= args.rows <= 250000 or not 0 <= args.project_rows <= 1000000 or args.passes <= 0:
        parser.error("Choose 1..250000 materialized rows, 0..1000000 projected rows and positive passes")
    with tempfile.TemporaryDirectory(dir=args.temp_root) as tmp:
        folder = Path(tmp).resolve()
        current = ("current", build(ROOT, folder / "current.exe", args.compiler, True))
        programs = [current]
        if args.baseline_root:
            old = build(args.baseline_root.resolve(), folder / "baseline.exe", args.compiler, False)
            programs.insert(0, ("baseline", old))
        with args.csv.open("w", newline="", encoding="utf-8") as file:
            writer = csv.writer(file)
            writer.writerow(["version", "path", "timestamp", "pass", "rows", "cells", "ms",
                             "input_peak_kib", "peak_kib"])
            for mode in ("fixed", "vary"):
                measure(programs, writer, args.rows, mode, "materialized", args.passes)
            if args.project_rows:
                measure([current], writer, args.project_rows, "vary", "project", 1)


if __name__ == "__main__":
    main()
