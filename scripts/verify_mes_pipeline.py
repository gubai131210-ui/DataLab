"""Run DataLab's loopback MES benchmark and verify actual exported workbooks."""

import argparse
import csv
import io
import math
import os
import statistics
import subprocess
import tempfile
from pathlib import Path

# mode, SNs, items per SN, concurrency, mock latency (ms), repetitions per process
SMOKE = [(mode, 13, 7, 6, 0, 1) for mode in
         ("direct", "routed", "resolved", "range", "repeat", "failed", "retry", "cross")]
COMPARE = [
    ("direct", 1000, 6, 6, 0, 1), ("direct", 80, 5, 10, 30, 1),
    ("routed", 250, 6, 6, 0, 1), ("resolved", 120, 4, 10, 10, 1),
    ("range", 250, 6, 6, 0, 1), ("repeat", 250, 12, 6, 1, 1),
    ("failed", 4000, 8, 6, 0, 1), ("retry", 50, 8, 2, 4, 1),
    ("cross", 120, 18, 6, 0, 1),
]
STRESS = [
    ("failed", 12500, 80, 6, 0, 2), ("repeat", 1250, 800, 10, 0, 1),
    ("direct", 12500, 8, 6, 0, 10), ("cross", 12, 15, 6, 0, 500),
]
VOLUME = [("direct", 100000, 10, 10, 0, 1)]
ENDURANCE = [
    ("failed", 1, 100000, 6, 0, 3), ("direct", 1, 1, 1, 0, 10000),
    ("resolved", 20, 8, 10, 12, 3000),
]


def run(exe, *args, timeout):
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_LOGGING_RULES="default.warning=false")
    result = subprocess.run([str(exe), *map(str, args)], env=env, check=True, stdout=subprocess.PIPE,
                            text=True, timeout=timeout)
    return list(csv.DictReader(io.StringIO(result.stdout)))


def validate(case, records, baseline):
    mode, sns, items, concurrency, delay, repeats = case
    target = sns * items
    if mode in ("routed", "range", "cross"):
        target += sns
    elif mode == "resolved":
        target += 2 * sns
    elif mode == "failed":
        target = sns
    elif mode == "retry":
        target += 2
    elif mode == "repeat" and not baseline:
        target = sns * math.ceil(items / 4)
    repeats_expected = 2 if mode == "retry" else 0
    if mode == "repeat" and baseline:
        repeats_expected = target - sns * math.ceil(items / 4)
    if len(records) != repeats:
        raise ValueError(f"Expected {repeats} rounds, received {len(records)}")
    for index, row in enumerate(records, 1):
        duplicates = int(row["duplicates"])
        # The historical cross-station runner can issue concurrent lookups of
        # the same route. All extra requests must be observed duplicate keys.
        extra = duplicates if mode == "cross" and baseline else 0
        if (row["valid"] != "1" or int(row["round"]) != index
                or not 0 < int(row["peak"]) <= concurrency or int(row["requests"]) != target + extra
                or not 0 <= extra <= sns * (items - 1)
                or duplicates != repeats_expected + extra
                or row["mode"] != mode or int(row["sns"]) != sns or int(row["items"]) != items
                or int(row["concurrency"]) != concurrency or int(row["delay_ms"]) != delay):
            raise ValueError(f"Unexpected response in {case}: {row}")


def verify_xlsx(path, count):
    import openpyxl
    from zipfile import ZipFile
    with ZipFile(path) as archive, archive.open("xl/worksheets/sheet1.xml") as sheet_xml:
        encoded = "_x005F_x000D_/_x005F_x005F_/_xGGGG_"
        if encoded.encode("ascii") not in sheet_xml.read(4096):
            raise ValueError("Literal ST_Xstring tokens were not protected")
    book = openpyxl.load_workbook(path, read_only=True, data_only=False)
    try:
        sheet = book.active
        if (sheet.max_row, sheet.max_column) != (count + 1, 8):
            raise ValueError("Worksheet dimensions do not match")
        rows = iter(sheet.rows)
        header = next(rows)
        if header[0].value != "SN" or not header[0].font.bold:
            raise ValueError("Missing or unstyled header")
        checked = 0
        for i, row in enumerate(rows):
            high = i % 19 == 0
            expected = [f"{i:021d}", f"G{i % 7}", "12.5" if high else "1.5", "10", "1",
                        "超限" if high else "正常", " A<&>\n测量 ", "=2+2"]
            if i == 0:
                # openpyxl returns the XML form of inline strings in read-only mode.
                expected[6] = encoded if row[6].value == encoded else "_x000D_/_x005F_/_xGGGG_"
            if [cell.value for cell in row] != expected or row[7].data_type != "s":
                raise ValueError(f"Incorrect text or numeric field in row {i + 2}")
            red = row[2].fill.fgColor.rgb == "FFFFD6D6"
            if red != high or row[1].fill.fgColor.rgb == "FFFFD6D6":
                raise ValueError(f"Incorrect out-of-range formatting in row {i + 2}")
            checked += 1
        if checked != count:
            raise ValueError(f"Expected {count} rows, read {checked}")
    finally:
        book.close()


def measure_local(args, programs, passes):
    """Time the parser and exporter separately from network and openpyxl verification."""
    measurements = []
    with tempfile.TemporaryDirectory(dir=args.temp_root) as tmp:
        for p in range(passes):
            for version, executable in programs if p % 2 == 0 else reversed(programs):
                if args.profile == "compare":
                    decoded = run(executable, "decode", 10000, timeout=120)
                    if len(decoded) != 1 or int(decoded[0]["histories"]) != 10000:
                        raise RuntimeError("Invalid route decoder report")
                    measurements.append([version, p + 1, "decode", 10000,
                                         int(decoded[0]["wall_ms"]), 0, 0])
                if not args.xlsx_rows:
                    continue
                path = Path(tmp) / f"{version}.xlsx"
                records = run(executable, "xlsx", path, args.xlsx_rows, timeout=1200)
                if len(records) != 1 or int(records[0]["rows"]) != args.xlsx_rows:
                    raise RuntimeError("Export probe did not report the requested dimensions")
                measurements.append([version, p + 1, "xlsx", args.xlsx_rows, int(records[0]["wall_ms"]),
                                     int(records[0]["peak_working_kib"]), path.stat().st_size])
        if args.xlsx_rows:
            verify_xlsx(Path(tmp) / "current.xlsx", args.xlsx_rows)
            print(f"openpyxl checked all {args.xlsx_rows} rows", flush=True)
    for version, scenario in sorted({(row[0], row[2]) for row in measurements}):
        rows = [r for r in measurements if r[0] == version and r[2] == scenario]
        print(version, scenario, "median ms", statistics.median(r[4] for r in rows),
              "max peak KiB", max(r[5] for r in rows), "bytes", rows[-1][6], flush=True)
    if args.csv:
        path = args.csv.with_name(args.csv.stem + "-local.csv")
        with path.open("w", encoding="utf-8", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["version", "pass", "scenario", "n", "wall_ms", "peak_kib", "bytes"])
            writer.writerows(measurements)


def measure(args, output):
    programs = [("current", args.exe)]
    if args.baseline:
        programs.insert(0, ("baseline", args.baseline))
    writer = None
    cases = {"smoke": SMOKE, "compare": COMPARE, "stress": STRESS, "endurance": ENDURANCE,
             "volume": VOLUME, "xlsx": []}[args.profile]
    passes = args.passes if args.profile == "compare" else 1
    for case in cases:
        for version, executable in programs:
            if args.profile == "compare":
                warmup = ("direct", 25, 4, 6, 0, 1)
                validate(warmup, run(executable, *warmup, timeout=60), version == "baseline")
        times = {version: [] for version, _ in programs}
        for p in range(passes):
            for version, executable in programs if p % 2 == 0 else reversed(programs):
                timeout = 3660 if case[1] * case[2] >= 500000 else 660
                records = run(executable, *case, timeout=timeout * min(10, case[-1]))
                validate(case, records, version == "baseline")
                if not writer:
                    writer = csv.DictWriter(output, fieldnames=["version", "pass", *records[0]])
                    writer.writeheader()
                for record in records:
                    writer.writerow({"version": version, "pass": p + 1, **record})
                    times[version].append(int(record["wall_ms"]))
                output.flush()
        print(case, {k: statistics.median(v) for k, v in times.items()}, "ms", flush=True)
    if args.xlsx_rows or args.profile == "compare":
        measure_local(args, programs, passes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True, help="Mes_For_Q_Benchmark executable")
    parser.add_argument("--baseline", type=Path, help="Same scenarios built against previous mes_core")
    parser.add_argument("--profile", choices=("smoke", "compare", "stress", "endurance", "volume", "xlsx"),
                        default="smoke")
    parser.add_argument("--csv", type=Path, help="Output for loopback measurements")
    parser.add_argument("--passes", type=int, default=5)
    parser.add_argument("--xlsx-rows", type=int, default=0)
    parser.add_argument("--temp-root", type=Path)
    args = parser.parse_args()
    if args.passes < 1 or args.xlsx_rows < 0 or args.xlsx_rows > 1000000:
        parser.error("Use positive passes and 0 to 1000000 export rows")
    if args.profile == "xlsx" and args.xlsx_rows == 0:
        parser.error("Supply --xlsx-rows")
    if args.csv:
        with args.csv.open("w", encoding="utf-8", newline="") as output:
            measure(args, output)
    else:
        measure(args, io.StringIO())


if __name__ == "__main__":
    main()
