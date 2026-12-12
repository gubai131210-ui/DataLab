"""Offline Welch ANOVA and Games-Howell comparisons (SciPy >= 1.16)."""
import argparse
import csv
import itertools
import math
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

import numpy as np
import scipy
from scipy import stats

from verify_quality_numeric import ROOT, make_probe

UNITS = ("hypothesis_tests", "welch_anova", "welch_range")


def payload(groups, cl, pairs=True):
    data = [v for group in groups for v in (len(group), *group)]
    return f"{'pairs' if pairs else 'overall'} {len(groups)} {cl} " + " ".join(map(str, data))


def reference(groups, cl, pairs):
    f, p = stats.f_oneway(*groups, equal_var=False)
    k = len(groups)
    n = np.array([len(g) for g in groups])
    means = np.array([np.mean(g) for g in groups])
    sd = np.array([np.std(g, ddof=1) for g in groups])
    v = sd**2/n
    weights = (1/v)/np.sum(1/v)
    df = (k**2-1)/(3*np.sum((1-weights)**2/(n-1)))
    ref = dict(F=f, P=p, df1=k-1, df2=df, pairs=k*(k-1)//2 if pairs else 0)
    for i in range(k):
        se = np.sqrt(v[i])
        lo, hi = stats.t.interval(cl, n[i]-1, loc=means[i], scale=se)
        for key, val in zip(("mean", "sd", "weight", "se", "lower", "upper"),
                            (means[i], sd[i], weights[i], se, lo, hi)):
            ref[f"group{i}.{key}"] = val
    if not pairs:
        return ref
    gh = stats.tukey_hsd(*groups, equal_var=False)
    ci = gh.confidence_interval(cl)
    for i, j in itertools.combinations(range(k), 2):
        t = stats.ttest_ind(groups[i], groups[j], equal_var=False)
        diff = gh.statistic[i, j]
        lower, upper = ci.low[i, j], ci.high[i, j]
        values = (i, j, diff, math.sqrt(v[i]+v[j]), t.df, abs(t.statistic)*math.sqrt(2),
                  gh.pvalue[i, j], lower, upper, int(lower > 0 or upper < 0))
        for key, val in zip(("i", "j", "diff", "se", "df", "q", "p", "lower", "upper", "sig"),
                            values):
            ref[f"pair{i}-{j}.{key}"] = val
    return ref


def transform(ref, offset, unit):
    for key, value in ref.items():
        field = key.split(".")[-1]
        if field in {"mean", "sd", "se", "diff", "lower", "upper"}:
            value *= unit
        if key.startswith("group") and field in {"mean", "lower", "upper"}:
            value += offset
        yield key, value


def cases():
    rng = np.random.default_rng(20261212)
    # Exact dyadic measurements permit large translations without changing the inputs.
    base = [[1, 2, 3], [6, 3, 7], [4, 1, 4]]
    readings = {}
    sample = ROOT / "samples/statistical_inference/welch_machines.csv"
    with sample.open(encoding="utf-8-sig", newline="") as source:
        for row in csv.DictReader(source):
            readings.setdefault(row["Machine"], []).append(float(row["Measurement"]))
    fixtures = [
        ("machines", list(readings.values()), .95),
        ("balanced", base, .95),
        ("two_groups", [[1, 2, 4, 8, 16], [1, 3, 4, -9, 1, 1, 1]], .90),
        ("equal_means", [[-2, 0, 2], [-8, -3, 3, 8], [-4, 4]], .95),
        ("low_df", [[1, 41], [1, 1, 2], [1, 2, 3, 0, 7, -3]], .99),
        ("mixed", [[0, 1, 2, 0, -2], [2, 4, 2], [-3, 0, 10, 4], [1, 3, 8, 6, 3]], .90),
        ("permuted", [list(reversed(g)) for g in reversed(base)], .95),
    ]
    for name, data, cl in fixtures:
        groups = list(map(lambda g: np.asarray(g, dtype=float), data))
        ref = reference(groups, cl, True)
        transforms = [(0, 0)]
        if name in ("balanced", "mixed", "two_groups", "low_df"):
            transforms += [(1e15, 0), (-1e15, 0), (0, -600), (0, 600)]
        for offset, power in transforms:
            unit = 2.0**power
            values = [offset + unit*x for x in groups]
            yield "full", f"{name}_{offset:g}_{power}", payload(values, cl), dict(
                transform(ref, offset, unit))
    # A and B are one ULP apart near 1e15. Adding C spanning [0, 2e15]
    # must preserve A-B = -1/24 and q = 1. Use exact centered inputs for SciPy.
    mixed = [np.array(x) for x in [[0., 0., .125], [0., .125, .125], [-1e15, 1e15]]]
    expected = reference(mixed, .95, True)
    assert math.isclose(expected["F"], 4/21) and math.isclose(expected["pair0-1.q"], 1.)
    yield "mixed", "third_group_1e+15", payload([g+1e15 for g in mixed], .95), dict(
        transform(expected, 1e15, 1.))
    # Force exact cancellation first in the reference. NumPy's uncentered
    # input mean can lose the unit term in other permutations.
    opposite = [1e30, -1e30, 1.]
    small = [0., 1., -1.]
    canonical = reference([np.array(opposite), np.array(small)], .95, True)
    assert canonical["pair0-1.diff"] == 1/3
    for i, values in enumerate(itertools.permutations(opposite)):
        yield "cancellation", f"opposite_{i}", payload([values, small], .95), canonical
    # Avoid overflowing a reference variance of 1e400. The tiny reading
    # shifts the mean by 1e-120/3. Its contribution to the variance and F
    # rounds to zero in binary64. Compute q without squaring either scale.
    unit_group = np.array([1., 0., -1.])
    extreme = dict(transform(reference([unit_group, unit_group], .95, True), 0., 1e200))
    extreme["group0.mean"] = extreme["pair0-1.diff"] = 1e-120/3
    extreme["pair0-1.q"] = (1e-120 / math.sqrt(3)) / 1e200
    data = [[1e200, 1e-120, -1e200], [1e200, 0., -1e200]]
    yield "cancellation", "tiny_residual", payload(data, .95), extreme
    for i in range(32):
        groups = [rng.normal(0.25*j, 0.4 + (j % 4), size=4+2*j+i % 9)
                  for j in range(2+i % 9)]
        yield "overall", f"random_{i}", payload(groups, .95, False), reference(groups, .95, False)
    for k in (2, 3, 8, 20, 50):
        for df, q in [(1.01, 9), (1.5, 4), (2.75, 7), (4.5, 1), (10.35, 4),
                      (62, 2.8), (600, 4.25), (10000, 3.5)]:
            yield "range", f"k{k}_df{df}", f"range {k} .95 {q} {df}", dict(
                p=stats.studentized_range.sf(q, k, df),
                critical=stats.studentized_range.ppf(.95, k, df))
    for name, data, cl, code in [
        ("one_group", [[1, 2]], .95, "invalid_welch_groups"),
        ("empty", [[], [1, 3]], .95, "insufficient_welch_group"),
        ("singleton", [[1, 3], [1]], .95, "insufficient_welch_group"),
        ("constant", [[1, 2], [4, 4, 4]], .95, "zero_welch_variance"),
        ("nan", [[1, 3], [4, math.nan]], .95, "non_finite_group"),
        ("bad_level", base, 1., "invalid_confidence_level")]:
        yield "invalid", name, payload(data, cl), {"diagnostic": code}


def matches(case, key, actual, expected):
    if key == "diagnostic":
        return actual == expected
    value = float(actual)
    if not math.isfinite(value):
        return False
    if key.rsplit(".", 1)[-1] in {"i", "j", "sig", "pairs", "df1"}:
        return value == expected
    if case == "tiny_residual" and key == "pair0-1.q":
        return abs(value-expected) <= 2*math.ulp(expected)
    if case.startswith("opposite_") and key in {"F", "pair0-1.q"}:
        return math.isclose(value, expected, rel_tol=2e-11)
    if key.endswith((".p", ".q")) or key in {"P", "F", "p", "critical"}:
        return math.isclose(value, expected, rel_tol=2e-9, abs_tol=2e-11)
    if "1e+15" in case and key.startswith("group") and key.endswith((".lower", ".upper", ".mean")):
        # A large shared offset must not mask errors in the last few digits.
        return abs(value-expected) <= 2*math.ulp(expected)
    return math.isclose(value, expected, rel_tol=2e-11)


def check(exe, output):
    tests = list(cases())
    inputs = "".join(line+"\n" for _, _, line, _ in tests)
    process = subprocess.run([str(exe)], input=inputs, cwd=exe.parent, text=True,
                             stdout=subprocess.PIPE, check=True, timeout=120)
    rows = []
    originals = {}
    counts, failures = Counter(), Counter()
    for (method, case, _, expected), line in zip(tests, process.stdout.splitlines(), strict=True):
        for (key, ref), actual in zip(expected.items(), line.split(), strict=True):
            ok = matches(case, key, actual, ref)
            if method == "full":
                name, shift, exponent = case.rsplit("_", 2)
                if shift == "0" and exponent == "0":
                    originals[name, key] = float(actual)
                elif exponent != "0":
                    # Binary unit changes are exact. Require bit-for-bit
                    # equivalence even for fields close to zero.
                    power = int(exponent) if key.split(".")[-1] in {
                        "mean", "sd", "se", "diff", "lower", "upper"} else 0
                    rescaled = math.ldexp(originals[name, key], power)
                    same = float(actual) == rescaled
                    counts["unit"] += 1
                    failures["unit"] += int(not same)
                    rows.append(("unit", case, key, actual, rescaled, "PASS" if same else "FAIL"))
            counts[method] += 1
            failures[method] += int(not ok)
            rows.append((method, case, key, actual, ref, "PASS" if ok else "FAIL"))
    if output:
        with output.open("w", newline="", encoding="utf-8-sig") as target:
            writer = csv.writer(target)
            writer.writerow(["method", "case", "field", "actual", "reference", "status"])
            writer.writerows(rows)
    print(f"SciPy {scipy.__version__}, NumPy {np.__version__}, {len(tests)} cases")
    for kind, n in counts.items():
        print(f"{kind}: {n-failures[kind]}/{n}")
    print(f"{sum(failures.values())} failures in {len(rows)} comparisons")
    failed = [row for row in rows if row[-1] == "FAIL"]
    for row in failed[:12]:
        print(*row)
    return int(bool(failed))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--temp-root", type=Path)
    parser.add_argument("--csv", type=Path)
    options = parser.parse_args()
    if options.probe:
        return check(options.probe.resolve(), options.csv)
    with tempfile.TemporaryDirectory(dir=options.temp_root, prefix="datalab-welch-") as tmp:
        exe = make_probe(Path(tmp).resolve(), "welch_numeric_probe.cpp", UNITS)
        return check(exe, options.csv)


if __name__ == "__main__":
    raise SystemExit(main())
