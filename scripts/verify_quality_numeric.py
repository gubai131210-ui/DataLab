"""Compare the C++ numerical kernels against independent references.

Requires Python 3.10+, SciPy, NumPy and a C++17 g++ toolchain with LTO.
No Qt, CMake, network access or changes to the project's build directories.
"""
import argparse
import csv
import math
import os
import random
import shutil
import statistics
import subprocess
import tempfile
from collections import Counter
from decimal import Decimal, localcontext
from pathlib import Path

import numpy as np
import scipy
from scipy import special, stats

ROOT = Path(__file__).resolve().parents[1]
MISSING = float("nan")
COLUMNS = {
    "desc": "mean sample_sd skew excess",
    "ci": "cp_lo cp_hi cpk_lo cpk_hi pp_lo pp_hi ppk_lo ppk_hi",
    "triple": "within between combined first_value center",
    "pearson": "r cov p",
    "spearman": "r cov p",
    "imr": "sigma center lcl ucl",
    "mssd": "sigma center lcl ucl",
    "split": "sigma center lcl ucl",
    "omit": "sigma center lcl ucl",
    "historical": "sigma center lcl ucl",
    "xbar": "sigma center lcl ucl s_bar s_lcl s_ucl within",
}
for kind in ("cap", "observed", "between", "ring"):
    COLUMNS[kind] = ("cp cpk pp ppk cpm zbench predicted_ppm observed_ppm "
                     "within overall between df cp_lo cp_hi")


QUALITY_UNITS = ("descriptive_statistics", "normal_distribution", "correlation",
                 "hypothesis_tests", "process_capability", "control_charts",
                 "special_cause_rule_catalog", "spc_constants", "special_functions")


def make_probe(folder, adapter="quality_numeric_probe.cpp", units=QUALITY_UNITS):
    """Use a private copy of the domain layer, including any local edits."""
    if os.name == "nt" and not str(folder).isascii():
        raise SystemExit("Use --temp-root with an ASCII path for MinGW LTO.")
    shutil.copytree(ROOT / "src/domain", folder / "src/domain")
    shutil.copyfile(ROOT / "tests/numeric" / adapter, folder / "probe.cpp")
    sources = ["probe.cpp", "src/domain/quality_diagnostics.cpp"]
    for unit in units:
        path = "src/domain/statistics/" + unit + ".cpp"
        if (folder / path).is_file():
            sources.append(path)
    exe = folder / ("probe.exe" if os.name == "nt" else "probe")
    env = dict(os.environ, TMP=str(folder), TEMP=str(folder), TMPDIR=str(folder))
    subprocess.run(["g++", "-std=c++17", "-O1", "-flto", "-Isrc", "-finput-charset=UTF-8",
                    "-fexec-charset=UTF-8", *sources, "-o", exe.name], cwd=folder, env=env,
                   check=True)
    return exe


def c4(n):
    # Gamma ratio at (n-1)/2, evaluated by an independent special function.
    x = (n - 1) / 2
    return special.poch(x, 0.5) / math.sqrt(x)


def capability(mean, within, overall, lo, hi, target, data=None):
    """Decimal distances and RMS. Use the smaller tail to invert the normal law."""
    with localcontext() as ctx:
        ctx.prec = 70
        l, h, t, w, s = map(Decimal, (lo or 0., hi or 0., target, within, overall))
        m = Decimal(mean)
        if data:
            m = sum(map(Decimal, data)) / len(data)
        bounds = [b for b in (m - l if lo is not None else None,
                              h - m if hi is not None else None) if b is not None]
        width = h - l
        bilateral = lo is not None and hi is not None
        ans = dict(cp=float(width / (6*w)) if bilateral else MISSING,
                   pp=float(width / (6*s)) if bilateral else MISSING,
                   cpk=float(min(bounds) / (3*w)), ppk=float(min(bounds) / (3*s)),
                   within=within, overall=overall)
        rms = ((sum((Decimal(x)-t)**2 for x in data) / len(data)).sqrt() if data
               else (s*s + (m-t)**2).sqrt())
        distance = min([t-l] * int(lo is not None) + [h-t] * int(hi is not None))
        ans["cpm"] = float(distance / (3*rms))
        if data:
            count = sum((lo is not None and x < lo) or (hi is not None and x > hi) for x in data)
            ans["observed_ppm"] = 1e6 * count / len(data)
        z = [float(b/s) for b in bounds]
    # Multiply by one million in log units before casting back to a probability.
    ans["predicted_ppm"] = math.fsum(math.exp(stats.norm.logsf(v) + math.log(1e6))
                                      for v in z)
    if not bilateral:
        ans["zbench"] = z[0]
    elif min(z) >= 0:
        if max(z) < 0.01:
            inside = sum(special.erf(v/math.sqrt(2)) for v in z)/2
            ans["zbench"] = special.ndtri(inside)
        else:
            log_tail = np.logaddexp(*special.log_ndtr(-np.array(z)))
            ans["zbench"] = -special.ndtri_exp(log_tail)
    else:
        ans["zbench"] = special.ndtri(stats.norm.sf(-min(z)) - stats.norm.sf(max(z)))
    return ans


def frozen_cases():
    fixtures = ROOT / "tests/fixtures/minitab"
    for kind, filename, label, field, limits in (
        ("ring", "PistonRingDiameter", "capability", "Diameter", [73.95, 74.05, 74.]),
        ("between", "cap_between_within", "between_within_capability", "厚度_um", [95., 105., 100.])
    ):
        with (fixtures / "converted" / (filename + ".csv")).open(encoding="utf-8-sig") as stream:
            data = list(csv.DictReader(stream))
        if len(data) % 5 or not data:
            raise ValueError("Expected complete groups of five in " + filename)
        if kind == "between" and any(int(row["子组"]) != i//5+1 for i, row in enumerate(data)):
            raise ValueError("Unexpected subgroup order")
        x = [float(row[field]) for row in data]
        rows = (fixtures / "expected" / (label+"_ref_golden.tsv")).read_text(encoding="utf-8")
        frozen = {}
        for row in csv.reader(rows.splitlines(), delimiter="\t"):
            if len(row) == 2 and row[0] != "Key" and not row[0].startswith("#"):
                frozen[row[0]] = float(row[1])
        ref = {k.lower(): frozen[k] for k in ("Cp", "Cpk", "Pp", "Ppk")}
        if kind == "ring":
            ref.update(within=frozen["within_sigma"], overall=frozen["overall_sigma"])
        else:
            ref.update(within=frozen["sigma_bw"], between=frozen["sigma_between"])
            yield "triple", filename, 5, [len(x)//5]+x, dict(
                within=frozen["sigma_within"], between=frozen["sigma_between"],
                combined=frozen["sigma_bw"])
        yield kind, filename, 5, [len(x)//5]+x+limits, ref


def cases():
    yield from frozen_cases()
    # Two independent differences (no shared observation) have two chi degrees of freedom.
    for command, readings in (("split", [0., 2., 100., 104.]),
                              ("omit", [0., 2., -90., 100., 104.])):
        sigma = math.sqrt(5.) / c4(3)
        yield command, "disjoint", len(readings), readings, dict(
            sigma=sigma, center=51.5, lcl=51.5-3*sigma, ucl=51.5+3*sigma)
    yield "historical", "supplied", 5, [1., 2., 3., 4., 5.], dict(
        sigma=1.5, center=3., lcl=-1.5, ucl=7.5)
    base = 2.**53
    shifted = [base, base+2, base+6, base+8]
    within, between, combined = [math.sqrt(v)/1.128 for v in (4, 34, 38)]
    yield "triple", "shifted", 2, [2]+shifted, dict(
        within=within, between=between, combined=combined, first_value=base, center=base+4)
    yield "between", "shifted", 2, [2]+shifted+[base-4, base+12, base+4], dict(
        within=combined, between=between, cp=16/(6*combined))
    # Raw integer MSB=15.638888..., MSE=1.5, m=3, dfB=3 and dfE=8.
    for scale in (1., 1e-200, 1e200):
        data = [v*scale for v in (1, 2, 3, 2, 4, 5, 6, 7, 9, 3, 3, 4)]
        nu = 4.203368363399855
        w = 2.25/1.693
        mr = ((5/3 + 11/3 + 4)/3)/1.128
        cp = 20/(6*math.sqrt(mr**2 + 2*w**2/3))
        yield "between", f"df_{scale}", 3, [4]+data+[-5*scale, 15*scale, 5*scale], dict(
            df=nu, cp=cp, cp_lo=cp*math.sqrt(stats.chi2.ppf(.025, nu)/nu),
            cp_hi=cp*math.sqrt(stats.chi2.isf(.025, nu)/nu))
    quotient = float(Decimal(1e308) / Decimal("1.5"))
    yield "cap", "intermediate_overflow", 0, [3, 0, .5, .5, -1e308, 1e308, 0], dict(
        cp=quotient, cpk=quotient, pp=quotient, ppk=quotient, cpm=quotient, zbench=MISSING)
    for n in (2, 3, 10, 16, 125, 1000):
        for level in (0.95, 0.99, 0.9999):
            cp, cpk = 1.6, 1.15
            tail = (1-level)/2
            lo = cp*math.sqrt(stats.chi2.ppf(tail, n-1)/(n-1))
            hi = cp*math.sqrt(stats.chi2.isf(tail, n-1)/(n-1))
            half = stats.norm.isf(tail)*math.sqrt(1/(9*n)+cpk**2/(2*(n-1)))
            yield "ci", f"{n}_{level}", n, [cp, cpk, level], dict(
                cp_lo=lo, cp_hi=hi, cpk_lo=cpk-half, cpk_hi=cpk+half,
                pp_lo=lo, pp_hi=hi, ppk_lo=cpk-half, ppk_hi=cpk+half)
    yield "ci", "invalid_after_valid", 15, [1.6, 1.15, 1.], dict.fromkeys(
        COLUMNS["ci"].split(), MISSING)
    for case, args in (("reversed", [3, 0, 1, 1, 2, -2, 0]),
                       ("missing_specs", [0, 0, 1, 1, 0, 0, 0])):
        yield "observed", case, 4, args+[-1, 0, 0, 1], dict.fromkeys(
            ("cp", "cpk", "pp", "ppk", "cpm", "observed_ppm"), MISSING)
    yield "cap", "unrepresentable", 0, [3, 0, 1e-200, 1e-200, -1e200, 1e200, 0], (
        dict.fromkeys(("cp", "cpk", "pp", "ppk", "cpm", "zbench"), MISSING))
    yield "observed", "on_limits", 5, [3, 0, 1, 1, -1, 1, 0, -2, -1, 0, 1, 2], {
        "observed_ppm": 400000.}

    rng = random.Random(20261212)
    # NIST StRD NumAcc4, 1001 decimal readings, certified mean and sample SD.
    yield "desc", "NIST_NumAcc4", 1001, [10000000.2] + [10000000.1, 10000000.3]*500, {
        "mean": 10000000.2, "sample_sd": 0.1}
    for i in range(36):
        n = 8 + i
        x = [rng.gauss(0, 1) for _ in range(n)]
        y = [0.45*a + rng.gauss(0, 1) for a in x]
        yield "desc", str(i), n, x, dict(mean=statistics.mean(x), sample_sd=statistics.stdev(x),
            skew=stats.skew(x, bias=False), excess=stats.kurtosis(x, bias=False))
        for kind in ("pearson", "spearman"):
            a, b = x, y
            if kind == "spearman":
                a, b = [round(v, 0) for v in x], [round(v, 0) for v in y]
                r, p = stats.spearmanr(a, b)
                cov = np.cov(stats.rankdata(a), stats.rankdata(b))[0, 1]
            else:
                r, p = stats.pearsonr(a, b)
                cov = np.cov(a, b)[0, 1]
            yield kind, str(i), n, a+b, dict(r=r, cov=cov, p=p)
        v = rng.uniform(0.05, 1.6)
        args = [rng.uniform(-1, 1), v, v*1.3, -2.0, 2.0, 0.4]
        yield "cap", str(i), 0, [3]+args, capability(*args)

    yield "pearson", "mixed", 4, [1e200, -1e200, 1e-200, -1e-200, 0, 0, 1e200, -1e200], {
        "r": MISSING, "cov": 2/3, "p": MISSING}
    yield "pearson", "constant", 4, [1, 1, 1, 1, 1, 3, 2, 4], {
        "r": MISSING, "cov": 0., "p": MISSING}
    # Minitab I-MR published c4' values for complete sequences.
    for n, correction in [(2, .797850), (3, .871530), (5, .925222), (10, .962793),
                          (20, .981305), (50, .992427), (100, .996145)]:
        for scale in (1., 1e-200, 1e200):
            x = [scale*i for i in range(1, n+1)]
            sigma = math.dist(x[1:], x[:-1]) / math.sqrt(2*(n-1)) / correction
            center = statistics.mean(x)
            yield "mssd", f"{n}_{scale}", n, x, dict(
                sigma=sigma, center=center, lcl=center-3*sigma, ucl=center+3*sigma)
    for scale in (1., 1e-200, 1e200):
        x = [a*scale for a in (1, 2, 4, 5, 3, 4, 6)]
        center = statistics.mean(x)
        sigma = statistics.mean(abs(a-b) for a, b in zip(x, x[1:])) / 1.128
        yield "imr", str(scale), len(x), x, dict(
            sigma=sigma, center=center, lcl=center-3*sigma, ucl=center+3*sigma)
    for n in (4, 10, 25, 344, 1000):
        for scale, offset in [(1., 0.), (1e-200, 0.), (1e200, 0.), (2., 2.**53)]:
            groups = [[offset + scale * ((j*7+i*3) % 11) for j in range(n)] for i in range(4)]
            all_x = sum(groups, [])
            center = statistics.mean(all_x)
            sb = statistics.mean(statistics.stdev(g) for g in groups)
            sigma = sb/c4(n)
            radius = 3*sigma/math.sqrt(n)
            sr = 3*sigma*math.sqrt(1-c4(n)**2)
            within = (sigma if n > 8 else statistics.mean(max(g)-min(g) for g in groups)/2.059)
            yield "xbar", f"{n}_{scale}_{offset}", n, [4]+all_x, dict(
                sigma=sigma, center=center, lcl=center-radius, ucl=center+radius,
                s_bar=sb, s_lcl=max(0., sb-sr), s_ucl=sb+sr, within=within)
    for z in (1., 3., 6., 10., 20., 38., 40.):
        args = [0., 1., 1., -z, z, 0.]
        yield "cap", f"tail_{z}", 0, [3]+args, capability(*args)
    for i, limits in enumerate(((9., 10.), (-12., -9.), (-1e-7, 2e-7), (-8., 0.25))):
        args = [0., 1., 1., *limits, statistics.mean(limits)]
        yield "cap", f"outside_{i}", 0, [3]+args, capability(*args)
    for scale in (1., 1e-200, 1e200, 1e308):
        args = [0., scale, scale, -scale, scale, 0.25*scale]
        yield "cap", f"scale_{scale}", 0, [3]+args, capability(*args)
    for scale in (1., 1e-200, 1e200):
        groups = [[scale*(a + shift) for a in (1, 2, 4, 5)] for shift in (0, 3, 9, 11)]
        x = sum(groups, [])
        m, s = statistics.mean(x), statistics.stdev(x)
        for sides in (1, 2, 3):
            args = [m, scale*1.5, s, -scale, scale*15, scale*6]
            reference = args.copy()
            if sides == 1:
                reference[4] = None
            if sides == 2:
                reference[3] = None
            yield "observed", f"{sides}_{scale}", len(x), [sides]+args+x, capability(*reference, x)
        means = list(map(statistics.mean, groups))
        mr = statistics.mean(abs(a-b) for a, b in zip(means, means[1:]))/1.128
        w = statistics.mean(max(g)-min(g) for g in groups)/2.059
        b = math.sqrt(max(0., (mr/scale)**2 - (w/scale)**2/4))*scale
        limits = [-scale, scale*15, scale*6]
        ref = capability(m, math.hypot(w, b), s, *limits, x)
        ref["between"] = b
        yield "between", str(scale), 4, [4]+x+limits, ref
        yield "triple", str(scale), 4, [4]+x, dict(within=w, between=b, combined=math.hypot(w, b))
    offset = 2.**53
    x = [offset+a for a in (0, 2, 4, 6)]
    args = [statistics.mean(x), 2., statistics.stdev(x), offset-2, offset+8, offset+2]
    yield "observed", "offset", len(x), [3]+args+x, capability(*args, x)


def matches(kind, name, field, got, ref):
    if math.isnan(ref):
        return math.isnan(got)
    if not math.isfinite(got):
        return False
    if name == "NIST_NumAcc4":
        return abs(got-ref) <= (3e-9 if field == "mean" else 1e-9)
    if field in ("mean", "center", "lcl", "ucl", "first_value"):
        # A relative tolerance scaled by the offset could hide a shift of many units.
        if kind == "triple" and name == "shifted":
            return got == ref
        if kind == "xbar" and name.endswith("_9007199254740992.0"):
            return abs(got-ref) <= 2*math.ulp(ref)
        return math.isclose(got, ref, rel_tol=2e-12)
    # Absolute tolerance is appropriate for dimensionless near-zero coefficients only.
    floor = 2e-13 if field in ("r", "skew", "excess", "zbench") else 0.
    return math.isclose(got, ref, abs_tol=floor, rel_tol=2e-10)


def check(exe, output):
    tests = list(cases())
    payload = "".join(f"{kind} {n} " + " ".join(map(str, values)) + "\n"
                      for kind, _, n, values, _ in tests)
    result = subprocess.run([str(exe)], cwd=exe.parent, input=payload, text=True,
                            stdout=subprocess.PIPE, check=True, timeout=120)
    lines = result.stdout.splitlines()
    counts, failures = Counter(), Counter()
    rows = []
    for (kind, name, _, _, expected), line in zip(tests, lines, strict=True):
        actual = dict(zip(COLUMNS[kind].split(), map(float, line.split()), strict=True))
        for field, ref in expected.items():
            got = actual[field]
            ok = matches(kind, name, field, got, ref)
            rows.append((kind, name, field, got, ref, "PASS" if ok else "FAIL"))
            counts[kind] += 1
            failures[kind] += int(not ok)
    if output:
        with output.open("w", encoding="utf-8", newline="") as target:
            writer = csv.writer(target)
            writer.writerow(["method", "case", "field", "actual", "reference", "status"])
            writer.writerows(rows)
    print(f"SciPy {scipy.__version__}, NumPy {np.__version__}, {len(tests)} cases")
    for kind in counts:
        print(f"{kind}: {counts[kind]-failures[kind]}/{counts[kind]}")
    print(f"{sum(failures.values())} failures in {len(rows)} comparisons")
    failed = [row for row in rows if row[-1] == "FAIL"]
    for row in failed[:8]:
        print(*row)
    return int(bool(failed))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--temp-root", type=Path, help="Existing ASCII temporary parent")
    parser.add_argument("--probe", type=Path, help="Reuse an isolated numerical probe executable")
    parser.add_argument("--csv", type=Path, help="Write all field comparisons to this file")
    options = parser.parse_args()
    if options.probe:
        return check(options.probe.resolve(), options.csv)
    with tempfile.TemporaryDirectory(dir=options.temp_root, prefix="datalab-numeric-") as tmp:
        return check(make_probe(Path(tmp).resolve()), options.csv)


if __name__ == "__main__":
    raise SystemExit(main())
