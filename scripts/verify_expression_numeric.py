"""Compare the production worksheet evaluator with Python statistics, NumPy and SciPy."""

import argparse
import csv
import math
import random
import statistics
import subprocess
import tempfile
from decimal import Decimal, localcontext, ROUND_HALF_UP
from pathlib import Path

import numpy as np
from scipy.stats import median_abs_deviation
from statsmodels.datasets import co2

ROOT = Path(__file__).resolve().parents[1]


def build(tmp, compiler):
    probe = tmp / "expression_numeric_probe.exe"
    sources = ["tests/numeric/expression_numeric_probe.cpp", "src/domain/data_ops/expression.cpp",
               "src/domain/column_extract.cpp", "src/domain/statistics/normal_distribution.cpp"]
    subprocess.run([compiler, "-std=c++17", "-O2", "-Isrc", *sources, "-o", str(probe)],
                   cwd=ROOT, check=True)
    return probe


def finite_or_missing(function, sample):
    try:
        value = function(sample)
        return float(value) if math.isfinite(value) else math.nan
    except (OverflowError, statistics.StatisticsError):
        return math.nan


def aggregate_reference(x, excluded):
    sample = x[np.isfinite(x) & ~excluded].tolist()

    def variance(values):
        result = statistics.variance(values)
        if result == 0 and min(values) != max(values):
            return math.nan
        return result

    functions = {"sum": math.fsum, "mean": statistics.mean, "median": statistics.median,
                 "var": variance, "stdev": statistics.stdev, "count": len}
    for name, function in functions.items():
        if name == "median" and len(sample) % 2 == 0 and sample:
            # Half-sum of two extreme values can overflow in statistics.median.
            middle = sorted(sample)[len(sample) // 2 - 1:len(sample) // 2 + 1]
            value = statistics.mean(middle)
        elif sample or name == "count":
            value = finite_or_missing(function, sample)
        else:
            value = math.nan
        yield f"{name}(x)", np.full(x.size, value)


def window_reference(x, excluded, radius, threshold):
    median, flag, filtered = np.full((3, x.size), np.nan)
    reference = np.where(excluded, np.nan, x)
    for i, point in enumerate(x):
        if not np.isfinite(point):
            continue
        window = reference[max(i - radius, 0):i + radius + 1]
        window = window[np.isfinite(window)]
        if not window.size:
            continue
        # Keep a small local origin for high-offset sensors with even windows.
        origin = window[0]
        offsets = window - origin
        center = np.median(offsets)
        # Use the original central values for an independently rounded midpoint.
        middle = sorted(window.tolist())[(window.size - 1) // 2:window.size // 2 + 1]
        median[i] = statistics.mean(middle)
        if window.size < 3:
            continue
        sigma = median_abs_deviation(offsets, scale="normal")
        flag[i] = abs((point - origin) - center) > threshold * sigma
        filtered[i] = median[i] if flag[i] else point
    yield f"movmedian(x,{radius})", median
    yield f"hampel(x,{radius},{threshold})", flag
    yield f"hampelfilter(x,{radius},{threshold})", filtered


def cases():
    rng = np.random.default_rng(20261226)
    weekly = co2.load_pandas().data["co2"].to_numpy(dtype=float)
    yield "co2", weekly, np.zeros(weekly.size, dtype=bool), [(3, 3), (7, 2.5)]
    for i, values in enumerate([[1e16, 1e16 + 2, 1e16 + 4],
                                [1e12 + 0.125, 1e12 + 0.25, 1e12 + 0.375],
                                [2.0, -3.0, -1.0, 1.0, 2.0, 2.0, 0.0]]):
        yield f"precise-{i}", np.asarray(values), np.zeros(len(values), bool), [(1, 3), (3, 3)]
    for i, values in enumerate(([1e16, 1, -1e16], [1e308, 1e308], [-1e-200, 1e-200],
                                [-1e200, 1e200], [1e16, 1e16 + 2], [np.nan, np.nan])):
        yield f"edge-{i}", np.asarray(values), np.zeros(len(values), dtype=bool), []
    for i in range(20):
        n = int(rng.integers(80, 260))
        values = rng.integers(-20, 21, size=n).astype(float)
        if i % 3 == 1:
            values += rng.normal(0.0, 0.1, size=n)
        elif i % 3 == 2:
            values = 1e16 + 2 * values
        values[::23] = np.nan
        yield f"random-{i}", values, rng.random(n) < 0.17, [(1, 1.5), (5, 3), (1024, 2)]


def decimal_reference():
    # Decimal uses the shortest round-trip rendering of the worksheet double.
    # Integer remainder is evaluated independently with Python arbitrary-precision integers.
    rng = np.random.default_rng(12262026)
    values = [0, 1.005, -1.005, 2.675, 9.999, 0.3, -0.31, -250, 250, 1e16, 1e20, -1e20,
              1e308, -1e308, 1e-200, -1e-200, 1e-15, 1.0000000000000002]
    values.extend((rng.integers(-10000, 10000, size=250) * 10 + 5) / 1000)
    values.extend(rng.uniform(-1.0, 1.0, 300) * 10.0 ** rng.integers(-200, 300, size=300))
    x = np.asarray(values, dtype=float)
    tests = []
    with localcontext() as context:
        context.prec = 800
        numbers = [Decimal(str(float(value))) for value in x]
        for places in (-15, -7, -2, -1, 0, 1, 2, 3, 7, 12, 15):
            unit = Decimal(1).scaleb(-places)
            expected = [float(v.quantize(unit, rounding=ROUND_HALF_UP)) for v in numbers]
            tests.append((f"round(x,{places})", np.array(expected)))
        for divisor in (0, 3, -3, 0.1, -0.1, 0.125, 0.3, -4.55, 1e-150, 1e15):
            expected = [reference_mod(float(value), float(divisor)) for value in x]
            tests.append((f"mod(x,{divisor})", np.array(expected)))
    return x, tests


def reference_mod(x, y):
    if not y:
        return math.nan
    if x.is_integer() and y.is_integer():
        return float(int(x) % int(y))
    a, b = Decimal(str(x)), Decimal(str(y))
    remainder = a % b
    if remainder and remainder.is_signed() != b.is_signed():
        remainder += b
    converted = float(remainder)
    # A nonzero result below binary64 range is missing, consistent with var() and literals.
    return math.nan if remainder and not converted else converted


def verify_decimal_pairs(probe, count):
    rng = random.Random(12262026)

    def finite_nonzero():
        while True:
            exp = rng.randrange(-324, 309)
            value = float(f"{rng.uniform(-9, 9)}e{exp}")
            if math.isfinite(value) and value:
                return value

    cases = [(finite_nonzero(), finite_nonzero(), rng.randint(-15, 15)) for _ in range(count)]
    text = "".join(f"{x!r} {y!r} {p}\n" for x, y, p in cases)
    rows = subprocess.run([str(probe), "--decimal-pairs"], input=text, text=True,
                          stdout=subprocess.PIPE, check=True).stdout.splitlines()
    if len(rows) != count:
        raise RuntimeError("Missing decimal-pair results")
    failures, underflows = 0, 0
    with localcontext() as context:
        context.prec = 900
        for row, (x, y, places) in zip(rows, cases):
            rounded = float(Decimal(str(x)).quantize(Decimal(1).scaleb(-places), rounding=ROUND_HALF_UP))
            remainder = reference_mod(x, y)
            underflows += math.isnan(remainder)
            left, right = row.split()
            for cell, reference in ((left, rounded), (right, remainder)):
                if (cell == "NA" and math.isnan(reference)) or (cell != "NA" and float(cell) == reference):
                    continue
                if failures < 5:
                    print("decimal mismatch", x, y, places, cell, reference)
                failures += 1
    print(f"{failures} mismatches in {count * 2} decimal results, {underflows} nonzero underflows")
    return failures


def verify(probe, csv_path):
    lines, expected = [], []

    def append(name, x, excluded, tests):
        lines.append(f"{x.size} {len(tests)}")
        for point, skip in zip(x, excluded):
            cell = "NA" if not np.isfinite(point) else format(point, ".17g")
            lines.append(f"{cell} {int(skip)}")
        for formula, reference in tests:
            lines.append(formula)
            expected.append((name, formula, reference))

    for name, x, excluded, windows in cases():
        tests = list(aggregate_reference(x, excluded))
        for radius, threshold in windows:
            tests.extend(window_reference(x, excluded, radius, threshold))
        append(name, x, excluded, tests)
    x, tests = decimal_reference()
    append("decimal", x, np.zeros(x.size, dtype=bool), tests)
    output = subprocess.run([str(probe)], input="\n".join(lines) + "\n", stdout=subprocess.PIPE,
                            text=True, check=True).stdout.splitlines()
    if len(output) != len(expected):
        raise RuntimeError("Unexpected probe response length")
    records, failures, total = [], 0, 0
    for line, (name, formula, reference) in zip(output, expected):
        actual = np.asarray([math.nan if s == "NA" else float(s) for s in line.split()])
        if actual.shape != reference.shape:
            raise RuntimeError(f"Output shape mismatch in {name} {formula}")
        # Flags, counts, missing cells and windowed samples must match exactly.
        # Large aggregates allow two representable steps, never a percentage of a sensor offset.
        exact = (actual == reference) | (np.isnan(actual) & np.isnan(reference))
        match = exact.copy()
        if not formula.startswith(("movmedian", "hampel", "count", "mod", "round")):
            large = np.isfinite(reference) & (np.abs(reference) >= 1.0e12)
            match[large] |= (np.abs(actual[large] - reference[large])
                             <= 2 * np.abs(np.spacing(reference[large])))
            match[~large] |= np.isclose(actual[~large], reference[~large], rtol=6e-12, atol=0)
        wrong = int((~match).sum())
        if wrong:
            i = np.flatnonzero(~match)[0]
            print(name, formula, "row", i + 1, "got", actual[i], "expected", reference[i])
        failures += wrong
        total += reference.size
        records.append((name, formula, reference.size, int(np.isnan(reference).sum()), wrong))
    if csv_path:
        with csv_path.open("w", newline="", encoding="utf-8") as handle:
            writer = csv.writer(handle)
            writer.writerow(["sample", "formula", "cells", "missing", "mismatch"])
            writer.writerows(records)
    print(f"{failures} mismatches in {total} cells across {len(records)} expressions")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--temp-root", type=Path)
    parser.add_argument("--compiler", default="g++")
    parser.add_argument("--csv", type=Path)
    parser.add_argument("--rows", type=int, default=0, help="Additional synthetic run (10 to 1000000)")
    parser.add_argument("--decimal-pairs", type=int, default=0, help="Random decimal pairs (0 to 1000000)")
    args = parser.parse_args()
    if not 0 <= args.decimal_pairs <= 1000000:
        parser.error("Choose 0 to 1000000 decimal pairs")
    with tempfile.TemporaryDirectory(dir=args.temp_root) as folder:
        probe = build(Path(folder), args.compiler)
        failures = verify(probe, args.csv)
        if args.decimal_pairs:
            failures += verify_decimal_pairs(probe, args.decimal_pairs)
        if args.rows:
            subprocess.run([str(probe), "--rows", str(args.rows)], check=True)
        return int(failures > 0)


if __name__ == "__main__":
    raise SystemExit(main())
