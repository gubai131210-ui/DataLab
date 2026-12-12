"""Offline numerical comparisons for one-way ANOVA, GR&R and regression."""
import argparse
import csv
import math
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

import numpy as np
import scipy
from scipy import stats

from verify_quality_numeric import make_probe, ROOT

UNITS = ("descriptive_statistics", "normal_distribution", "hypothesis_tests",
         "normality_test", "normal_probability", "variance_tests", "anderson_darling",
         "special_functions", "regression", "gage_rr", "inference_extensions",
         "studentized_range")
NAN = float("nan")
# NIST StRD, SiRstv (columns are groups) and Norris (response, predictor).
# https://www.itl.nist.gov/div898/strd/anova/SiRstvt.dat
SIRSTV = np.array([
    [196.3052, 196.3042, 196.1303, 196.2795, 196.2119],
    [196.124, 196.3825, 196.2005, 196.1748, 196.1051],
    [196.189, 196.1669, 196.2889, 196.1494, 196.185],
    [196.2569, 196.3257, 196.0343, 196.1485, 196.0052],
    [196.3403, 196.0422, 196.1811, 195.9885, 196.209],
]).T
# https://www.itl.nist.gov/div898/strd/lls/data/LINKS/DATA/Norris.dat
NORRIS = np.array([
    [0.1, 0.2], [338.8, 337.4], [118.1, 118.2], [888, 884.6],
    [9.2, 10.1], [228.1, 226.5], [668.5, 666.3], [998.5, 996.3],
    [449.1, 448.6], [778.9, 777], [559.2, 558.2], [0.3, 0.4],
    [0.1, 0.6], [778.1, 775.5], [668.8, 666.9], [339.3, 338],
    [448.9, 447.5], [10.8, 11.6], [557.7, 556], [228.3, 228.1],
    [998, 995.8], [888.8, 887.6], [119.6, 120.2], [0.3, 0.3],
    [0.6, 0.3], [557.6, 556.8], [339.3, 339.1], [888, 887.2],
    [998.5, 999], [778.9, 779], [10.2, 11.1], [117.6, 118.3],
    [228.9, 229.2], [668.4, 669.1], [449.2, 448.9], [0.2, 0.5],
])


def squared(value, unit):
    """DataLab marks a nonzero unrepresentable square as unavailable."""
    x = float(value) * unit * unit
    return x if math.isfinite(x) and (x or not value) else NAN


def groups_payload(groups):
    return [v for group in groups for v in (len(group), *group)]


def one_way_cases(tukey):
    yield "anova", "NIST_SiRstv", 5, groups_payload(SIRSTV), dict(
        between=0.0511462616, sse=0.21663656, f=1.18046237440255)
    rng = np.random.default_rng(37251)
    datasets = [[[-3, 0, 1, 4, 7], [1, 4, 8, 2, 5, 8], [4, 6, 9, 12]],
                [[2, 1, 4, 7], [3, -1, 8, 6, -4, 3]]]
    for i in range(8):
        datasets.append([rng.integers(-20, 22, size=5+j) + 2*j for j in range(2+i % 4)])
    for i, data in enumerate(datasets):
        groups = [np.array(g, dtype=float) for g in data]
        f, p = stats.f_oneway(*groups)
        levene = stats.levene(*groups, center="median").pvalue
        means = [np.mean(g) for g in groups]
        df = sum(len(g)-1 for g in groups)
        sse = sum(np.sum((g-m)**2) for g, m in zip(groups, means))
        grand = np.mean(np.concatenate(groups))
        between = sum(len(g)*(m-grand)**2 for g, m in zip(groups, means))
        if i == 0:
            diff = means[0] - means[1]
            se = math.sqrt(sse / df * (1/len(groups[0]) + 1/len(groups[1])))
            q = abs(diff) * math.sqrt(2) / se
            if tukey:
                p_adj = stats.studentized_range.sf(q, len(groups), df)
                half = stats.studentized_range.ppf(.95, len(groups), df) * se / math.sqrt(2)
            else:
                # Legacy family approximation, with SE of the difference.
                pairs = len(groups)*(len(groups)-1)//2
                p_adj = min(1., 2*pairs*stats.t.sf(abs(diff)/se, df))
                half = stats.t.isf(.025/pairs, df)*se
        for shift, power in [(0, 0), (1e15, 0), (-1e15, 0), (0, -600), (0, 600)]:
            unit = 2.0**power
            name = f"groups{i}_offset{shift:g}_exp{power}"
            payload = groups_payload([shift + unit*g for g in groups])
            ref = dict(f=f, p=p, levene=levene, sd=np.std(groups[0], ddof=1)*unit,
                       residual=(groups[0][0]-means[0])*unit, between=squared(between, unit),
                       sse=squared(sse, unit), sst=squared(sse+between, unit))
            if len(groups) == 2:
                ratio = np.var(groups[0], ddof=1)/np.var(groups[1], ddof=1)
                ref.update(lev_mean=stats.levene(*groups, center="mean").pvalue,
                           ratio_lower=ratio/stats.f.isf(.025, *(len(g)-1 for g in groups)))
            yield "anova", name, len(groups), payload, ref
            if i == 0:
                yield "tukey", name, len(groups), payload, dict(
                    diff=diff*unit, se=se*unit, q=q, p=p_adj, lower=(diff-half)*unit)
    yield "tukey", "zero_error", 2, [2, 1, 1, 2, 3, 3], dict(pairs=0)
    # The two-group comparison is exactly a two-sided t test. The original
    # units overflow the SE but not the difference or studentized range.
    t = stats.ttest_ind([-17., 17.], [-17., 15.])
    yield "tukey", "overflow_se", 2, [2, -1.7e308, 1.7e308, 2, -1.7e308, 1.5e308], dict(
        se=NAN, p=t.pvalue, q=abs(t.statistic)*math.sqrt(2), significant=0)
    yield "anova", "zero_error", 2, [2, 1, 1, 2, 3, 3], dict(p=NAN, zero_error_variance=1)
    yield "anova", "invalid", 2, [2, NAN, 2, 2, 4, 5], dict(p=NAN, non_finite_group=1)
    yield "anova", "empty", 2, [0, 2, 4, 5], dict(p=NAN, empty_group=1)


def crossed(data, pool, unit):
    """Independent balanced random effects reference using NumPy projections."""
    a, b, r = data.shape
    grand = data.mean()
    part = data.mean(axis=(1, 2), keepdims=True)
    operator = data.mean(axis=(0, 2), keepdims=True)
    cells = data.mean(axis=2, keepdims=True)
    ss = np.array([b*r*np.sum((part-grand)**2), a*r*np.sum((operator-grand)**2),
                   r*np.sum((cells-part-operator+grand)**2), np.sum((data-cells)**2)])
    df = np.array([a-1, b-1, (a-1)*(b-1), a*b*(r-1)])
    ms = ss/df
    p = stats.f.sf(ms[2]/ms[3], df[2], df[3])
    reduced = pool and p > .25
    error = np.sum(ss[2:])/np.sum(df[2:]) if reduced else ms[2]
    repeat = error if reduced else ms[3]
    op = (ms[1]-error)/(a*r)
    interaction = 0 if reduced else (ms[2]-repeat)/r
    parts = (ms[0]-error)/(b*r)
    repro = max(0, op)+max(0, interaction)
    grr = repeat+repro
    total = grr+max(0, parts)
    ref = dict(p=p, retained=int(not reduced), balanced=1,
               ndc=max(1, math.floor(1.41*math.sqrt(max(0, parts)/grr))))
    for i in range(4):
        ref[f"ss{i}"] = squared(ss[i], unit)
        ref[f"ms{i}"] = squared(ms[i], unit)
    if ms[2] > 1e-22:
        ref.update(f0=ms[0]/ms[2], f1=ms[1]/ms[2], f2=ms[2]/ms[3])
    for i, raw in enumerate((repeat, op, interaction, repro, grr, parts, total)):
        sd = math.sqrt(max(0, raw))
        ref[f"raw{i}"] = squared(raw, unit)
        ref[f"sd{i}"] = sd*unit
        ref[f"share{i}"] = 100*sd**2/total
        ref[f"study{i}"] = 100*sd/math.sqrt(total)
        ref[f"tol{i}"] = 600*sd/40
    return ref


def gage_cases(pool):
    rng = np.random.default_rng(7171)
    designs = [np.array([[[8*i+2*j+i*j+k for k in (0, 1, 3)]
                          for j in range(2)] for i in range(4)], dtype=float)]
    for i in range(7):
        n = i+3
        cube = rng.normal(size=(n, 3, 4))
        cube += 5*np.arange(n)[:, None, None] + rng.normal(size=(n, 3, 1))*(i % 3)
        designs.append(np.round(cube*8)/8)
    for i, data in enumerate(designs):
        indices = list(np.ndindex(data.shape))
        for shift, power in [(0, 0), (1e15, 0), (-1e15, 0), (0, 600), (0, -600)]:
            unit = 2.0**power
            rng.shuffle(indices)
            payload = [40*unit, *(x for a, b, r in indices
                                 for x in (a, b, shift + data[a, b, r]*unit))]
            yield "gage", f"cube{i}_offset{shift:g}_exp{power}", len(indices), payload, crossed(
                data, pool, unit)
    yield "gage", "sparse", 100, [0, *(v for i in range(100) for v in (i, i, i))], dict(
        balanced=0, ndc=NAN, p=NAN)
    yield "gage", "constant", 8, [0, *(v for i in range(8)
                                    for v in (i//4, i % 2, 6))], dict(ndc=NAN, p=NAN)


def regression_ref(x, y, offsets, scales, unit):
    """Solve in the known input coordinates via SVD, then change units analytically."""
    n, k = x.shape
    a = np.column_stack((np.ones(n), x))
    df = n-k-1
    beta = np.linalg.lstsq(a, y, rcond=None)[0]
    residuals = y-a@beta
    sse = residuals@residuals
    sst = np.sum((y-y.mean())**2)
    s = math.sqrt(sse/df)
    inv = np.linalg.inv(a.T@a)
    hat = np.diag(a@inv@a.T)
    std = residuals[0]/(s*math.sqrt(1-hat[0]))
    cook = std**2*hat[0]/((k+1)*(1-hat[0]))
    f = ((sst-sse)/k)/(sse/df)
    ref = dict(count=k+1, sse=squared(sse, unit), ssr=squared(sst-sse, unit), s=s*unit,
               r2=1-sse/sst, press=squared(np.sum((residuals/(1-hat))**2), unit),
               dw=np.sum(np.diff(residuals)**2)/sse, f=f, p=stats.f.sf(f, k, df),
               residual=residuals[0]*unit, plot=residuals[0]*unit, standard=std, cook=cook,
               leverage=hat[0])
    transform = np.diag(np.r_[1., 1/scales])
    transform[0, 1:] = -offsets/scales
    raw = transform@beta
    covariance = transform@inv@transform.T
    critical = stats.t.isf(.025, df)
    prev = sst
    for j, b in enumerate(raw):
        se = s*math.sqrt(covariance[j, j])
        ref.update({f"b{j}": b*unit, f"se{j}": se*unit,
                    f"prob{j}": 2*stats.t.sf(abs(b/se), df),
                    f"lower{j}": (b-critical*se)*unit, f"diag{j}": covariance[j, j],
                    f"inv{j}": covariance[0, j]})
        if j:
            ref[f"vif{j}"] = inv[j, j]*np.sum((a[:, j]-a[:, j].mean())**2)
            sub = a[:, :j+1]
            rss = np.sum((y-sub@np.linalg.lstsq(sub, y, rcond=None)[0])**2)
            ref[f"seq{j-1}"] = squared(prev-rss, unit)
            ref[f"adj{j-1}"] = squared(beta[j]**2/inv[j, j], unit)
            prev = rss
    if k == 1:
        for i, z in enumerate(np.linspace(x.min(), x.max(), 3)):
            point = np.array([1, z])
            lev = point@inv@point
            pred = s*math.sqrt(1+lev)
            ref.update({f"fit{i}": (point@beta)*unit, f"mean_se{i}": s*math.sqrt(lev)*unit,
                        f"pred_se{i}": pred*unit, f"lpi{i}": (point@beta-critical*pred)*unit})
    return ref


def regression_cases():
    yield "reg", "NIST_Norris", 36, [1, *NORRIS.flat], dict(
        b0=-.262323073774029, b1=1.00211681802045, se0=.232818234301152,
        se1=.000429796848199937, s=.884796396144373, r2=.999993745883712,
        ssr=4255954.13232369, sse=26.6173985294224, f=5436385.54079785)
    rng = np.random.default_rng(28170)
    simple = (np.arange(8.)[:, None], np.array([1., 4, 4, 6, 10, 11, 16, 15]))
    datasets = [simple]
    for k in [1, 2, 3, 4, 5]:
        x = rng.integers(-14, 17, size=(29, k)).astype(float)
        y = 4+x@np.arange(1, k+1)+rng.integers(-11, 15, size=len(x))
        datasets.append((x, y))
    for i, (x, y) in enumerate(datasets):
        for shift, xp, yp in [(0, 0, 0), (1e15, 0, 0), (-1e15, 0, 0),
                              (0, -80, 0), (0, 80, 0), (0, 0, -600), (0, 0, 600)]:
            offsets = shift*np.ones(x.shape[1])
            scales = np.array([2.0**(xp*(-1)**j) for j in range(x.shape[1])])
            unit = 2.0**yp
            ref = regression_ref(x, y, offsets, scales, unit)
            payload = [x.shape[1], *np.column_stack((y*unit, x*scales+offsets)).flat]
            yield "reg", f"fit{i}_offset{shift:g}_x{xp}_y{yp}", len(y), payload, ref
    yield "reg", "rank_deficient", 4, [2, 1, 1, 2, 2, 2, 4, 4, 3, 6, 7, 4, 8], dict(count=0)
    yield "reg", "constant_x", 3, [1, 1, 8, 2, 8, 4, 8], dict(count=0)
    yield "reg", "constant_y", 3, [1, 7, 0, 7, 1, 7, 2], dict(
        count=2, p=NAN, prob1=NAN, lower1=NAN)
    yield "reg", "near_collinear", 5, [
        2, 1001, 1, 1, 1004, 2, 2, 1004, 3, 3.00000001, 1007, 4, 4, 1010, 5, 5], dict(partial=0)
    yield "reg", "no_error_df", 2, [1, 1, 0, 3, 1], dict(count=2, p=NAN, prob1=NAN)


def cases(pool, tukey):
    yield from one_way_cases(tukey)
    yield from gage_cases(pool)
    yield from regression_cases()
    for value in (0., 1e-26, 1e-18, 1e-13, 1., 1e20, 1e100):
        p = 1. if not value else 2/math.pi*math.atan(1/math.sqrt(value))
        yield "tail", f"F_1_1_{value:g}", 1, [1, value], dict(p=p)
    for a, b, value in [(1, 1000, 100), (4, 28, 50), (3, 1, 1e308)]:
        # For the last case use the reciprocal F law to avoid a*b overflow.
        p = stats.f.cdf(1/value, b, a) if value > 1e300 else stats.f.sf(value, a, b)
        yield "tail", f"F_{a}_{b}_{value:g}", a, [b, value], dict(p=p)


def matches(kind, field, value, expected):
    if math.isnan(expected):
        return math.isnan(value)
    if not math.isfinite(value):
        return False
    if kind == "tail" and expected > .5:
        return abs(expected-value) <= 4*math.ulp(1.)
    if kind == "tukey" and field in ("p", "lower"):
        return math.isclose(value, expected, rel_tol=1e-7)
    if kind == "reg" and field in ("inv1", "inv2", "inv3", "inv4", "inv5") and expected == 0:
        return abs(value) <= 1e-15
    return math.isclose(value, expected, rel_tol=2e-9)


def check(exe, options):
    sources = ROOT / "src/domain/statistics"
    pool = options.grr == "pool" if options.grr else (
        "interaction_removal_alpha" in (sources/"gage_rr.h").read_text(encoding="utf-8"))
    tukey = options.family == "tukey" if options.family else (
        "studentized_range_quantile" in (sources/"inference_extensions.cpp").read_text(encoding="utf-8"))
    tests = list(cases(pool, tukey))
    payload = "".join(f"{kind} {n} " + " ".join(map(str, values)) + "\n"
                      for kind, _, n, values, _ in tests)
    result = subprocess.run([str(exe)], cwd=exe.parent, input=payload, text=True,
                            stdout=subprocess.PIPE, check=True, timeout=120)
    counts, failures = Counter(), Counter()
    rows = []
    for (kind, name, _, _, expected), line in zip(tests, result.stdout.splitlines(), strict=True):
        actual = dict(token.split("=") for token in line.split())
        for field, ref in expected.items():
            got = float(actual.get(field, "nan"))
            ok = field in actual and matches(kind, field, got, ref)
            rows.append((kind, name, field, got, ref, "PASS" if ok else "FAIL"))
            counts[kind] += 1
            failures[kind] += int(not ok)
    if options.csv:
        with options.csv.open("w", encoding="utf-8", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["method", "case", "field", "actual", "reference", "status"])
            writer.writerows(rows)
    print(f"SciPy {scipy.__version__}, NumPy {np.__version__}, {len(tests)} cases")
    print("GR&R:", "pool" if pool else "full", "family:", "Tukey" if tukey else "Bonferroni")
    for kind in counts:
        print(f"{kind}: {counts[kind]-failures[kind]}/{counts[kind]}")
    print(f"{sum(failures.values())} failures in {len(rows)} comparisons")
    failed = [row for row in rows if row[-1] == "FAIL"]
    for row in failed[:10]:
        print(*row)
    return int(bool(failed))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--temp-root", type=Path, help="Existing ASCII temporary parent")
    parser.add_argument("--probe", type=Path, help="Reuse an isolated probe executable")
    parser.add_argument("--csv", type=Path)
    parser.add_argument("--grr", choices=["pool", "full"], help="Override source default")
    parser.add_argument("--family", choices=["tukey", "bonferroni"], help="Override source default")
    options = parser.parse_args()
    if options.probe:
        return check(options.probe.resolve(), options)
    with tempfile.TemporaryDirectory(dir=options.temp_root, prefix="datalab-model-") as tmp:
        return check(make_probe(Path(tmp).resolve(), "model_numeric_probe.cpp", UNITS), options)


if __name__ == "__main__":
    raise SystemExit(main())
