"""Reproduce public ANOVA, inference and censored-lifetime checks with SciPy >= 1.16."""
import argparse
import csv
import hashlib
import math
import subprocess
import tempfile
from collections import Counter, defaultdict
from decimal import Decimal
from itertools import permutations
from pathlib import Path
from urllib.request import Request, urlopen

import numpy as np
import scipy
from scipy import optimize, stats

from verify_quality_numeric import make_probe

UNITS = ("descriptive_statistics", "normal_distribution", "hypothesis_tests",
         "normality_test", "normal_probability", "variance_tests", "anderson_darling", "special_functions",
         "reliability", "inference_extensions", "studentized_range")
NIST = "https://www.itl.nist.gov/div898/strd/anova/"
RDATA = "https://vincentarelbundock.github.io/Rdatasets/csv/"
SHA256 = {
    "AtmWtAg.dat": "5a1083c9062d3966f244bffa376fc9b033244abf86a0d0dd016af39cd71fb8a7",
    "cancer.csv": "4045e3fee76936bb8bd9312243d7b81b36ed224a12800fcef12e8a361883cfb6",
    "PlantGrowth.csv": "d1738e182d566ed045ce9a492671fc8f793ea33f42aaaa5b499b18e9438ee7fc",
    "SiRstv.dat": "5a4f02d7f256e18c30dcad1b81e0260bb810b5ac113f6107e06dee168d07663e",
    "SmLs01.dat": "ad28cac0d4fb79ffea2522b55349083bdea10f12a6f8c46cfbabcccdb4d6b896",
    "SmLs02.dat": "708e32eaf36769abe7533e7dcd1b6dc67091b60df938dd37c4f0e65660ef7b0b",
    "SmLs03.dat": "e18404d0628b78670580b230a3a3b6cd997d959d00f92a2883a4da942b19377a",
    "SmLs04.dat": "1308eb1581f28ce6c9de4ca9520fcc729f916c34f1f9dee10fb6e6581e5b4ce7",
    "SmLs05.dat": "7b1333e6e56ced74145096df774cfb1f6305213cb28f9a8222c418ca85d0c296",
    "SmLs06.dat": "0c0f09a2df05f2e9db5324a6aaeed85647651e874e9f5c3892b8f29fc4a200f7",
    "SmLs07.dat": "fd95c510aa8b3ce7f67ddd32846ccead7d9abae441790336c6fb0fcb0ae3558f",
    "SmLs08.dat": "87dd38dfffeb65d39dbe3e8ba73bd16644fc396c1aad03fc0295225f3ba6aef9",
    "SmLs09.dat": "f4688c5a0d5690fc86fa27e0c5a265eef0b24641e74af27aa72d9615084dd13f",
    "veteran.csv": "3fba5cb9b15a10ab94d54e28b54d2c39d95c27b0fcff1c57aee0eb7edfd93950",
}


def datasets(folder, download):
    folder.mkdir(parents=True, exist_ok=True)
    for filename, checksum in SHA256.items():
        path = folder / filename
        if filename.endswith(".dat"):
            url = NIST + filename
        else:
            url = RDATA + ("datasets/" if filename == "PlantGrowth.csv" else "survival/") + filename
        if path.exists():
            data = path.read_bytes()
        elif download:
            request = Request(url, headers={"User-Agent": "DataLab-Validation/1.0 (+https://github.com/gubai131210-ui/DataLab)"})
            with urlopen(request, timeout=45) as response:
                data = response.read()
        else:
            raise SystemExit(f"Missing {path}. Supply --download to fetch public data.")
        if hashlib.sha256(data).hexdigest() != checksum:
            raise SystemExit(f"Unexpected SHA256: {path}. Verify the source before using it.")
        if not path.exists():
            path.write_bytes(data)


def pack(values):
    return f"{len(values)} " + " ".join(map(str, values))


def anova_case(name, groups, certified=None):
    # Center the *binary inputs* before calling SciPy, preserving small within-group gaps.
    origin = groups[0][0]
    centered = [np.asarray(g) - origin for g in groups]
    result = stats.f_oneway(*centered)
    grand = np.mean(np.concatenate(centered))
    between = sum(len(g) * (np.mean(g) - grand)**2 for g in centered)
    within = sum(np.sum((g - np.mean(g))**2) for g in centered)
    f = result.statistic
    if certified is not None:
        between, within, f = certified
    expected = dict(between=between, within=within, F=f, p=result.pvalue,
                    levene=stats.levene(*centered, center="median").pvalue)
    return name, f"anova {len(groups)} " + " ".join(map(pack, groups)), expected


def nist_cases(folder):
    for filename in SHA256:
        if not filename.endswith(".dat"):
            continue
        lines = (folder / filename).read_text(encoding="ascii").splitlines()
        between = next(line.split() for line in lines if line.startswith("Between"))
        within = next(line.split() for line in lines if line.startswith("Within"))
        certified = float(between[-3]), float(within[-2]), float(between[-1])
        groups = defaultdict(list)
        for row in lines[60:]:
            if row.strip():
                group, value = row.split()
                groups[group].append(Decimal(value))
        assert sum(map(len, groups.values())) == int(between[-4]) + int(within[-3]) + 1
        # Separately quantify input rounding and the numerical method. Preserve
        # all source decimal differences before converting the shifted copy.
        origin = min(min(g) for g in groups.values())
        shifted = [[float(x - origin) for x in g] for g in groups.values()]
        raw = [list(map(float, g)) for g in groups.values()]
        yield anova_case(filename + ".certified", shifted, certified)
        yield anova_case(filename + ".raw", raw)


def inference_cases(folder):
    with (folder / "PlantGrowth.csv").open(newline="") as stream:
        groups = defaultdict(list)
        for row in csv.DictReader(stream):
            groups[row["group"]].append(float(row["weight"]))
    yield anova_case("PlantGrowth", list(groups.values()))
    cases = [
        ("PlantGrowth", groups["ctrl"], groups["trt2"], 5.0, 0.7),
        ("offset", [0., 2., 4., 6.], [2., 6., 8., 10., 14.], 2., 2.),
        ("nearzero", [-1., 0., 1., 1e-8], [-2., 0., 2., 3e-8], 0., 1.),
    ]
    for name, x, y, mu, sigma in cases:
        variants = [(0., 1.)]
        if name == "offset":
            variants += [(2.**53, 1.), (0., 2.**-600), (0., 2.**600),
                         (0., 2.**-300), (0., 2.**300)]
        x, y = np.asarray(x), np.asarray(y)
        for side, alternative in enumerate(("two-sided", "less", "greater")):
            for cl in (.95, .99):
                t = stats.ttest_1samp(x - mu, 0., alternative=alternative)
                ci = t.confidence_interval(cl)
                z_se = sigma / math.sqrt(len(x))
                diff = np.mean(x - mu)
                z = diff / z_se
                p = [2 * stats.norm.sf(abs(z)), stats.norm.cdf(z), stats.norm.sf(z)][side]
                width = stats.norm.isf((1 - cl) / (1 if side else 2)) * z_se
                for i, (offset, unit) in enumerate(variants):
                    args = f"{side} {cl} {offset + mu*unit} {sigma*unit} {pack(offset + unit*x)}"
                    label = f"{name}.{i}.{alternative}.{cl}"
                    yield label, "one " + args, dict(
                        diff=diff*unit, sd=x.std(ddof=1)*unit, t=t.statistic, tp=t.pvalue,
                        tlo=ci.low*unit, thi=ci.high*unit, zdiff=diff*unit, z=z, zp=p,
                        zlo=(diff-width)*unit if side != 1 else -math.inf,
                        zhi=(diff+width)*unit if side != 2 else math.inf)
                    if name == "offset":
                        paired_y = y[:len(x)]
                        paired = stats.ttest_rel(x, paired_y, alternative=alternative)
                        bounds = paired.confidence_interval(cl)
                        yield label, f"paired {args} {pack(offset + unit*paired_y)}", dict(
                            diff=(x - paired_y).mean()*unit, se=stats.sem(x - paired_y)*unit,
                            df=paired.df, t=paired.statistic, p=paired.pvalue,
                            lo=bounds.low*unit, hi=bounds.high*unit)
                    for kind in ("pooled", "welch"):
                        q = stats.ttest_ind(x, y, equal_var=kind == "pooled", alternative=alternative)
                        interval = q.confidence_interval(cl)
                        delta = x.mean()-y.mean()
                        se = delta / q.statistic
                        yield label, f"{kind} {args} {pack(offset + unit*y)}", dict(
                            diff=delta*unit, se=se*unit, df=q.df, t=q.statistic, p=q.pvalue,
                            lo=interval.low*unit, hi=interval.high*unit)


def life_case(name, time, events, group, cl, unit=1.):
    x = np.array(time, dtype=float)
    event = np.array(events, dtype=bool)
    g = np.array(group, dtype=int)
    data = stats.CensoredData.right_censored(x, ~event)
    sf = stats.ecdf(data).sf
    with np.errstate(divide="ignore", invalid="ignore"):
        bounds = sf.confidence_interval(cl, method="log-log")
    rank = stats.logrank(*(stats.CensoredData.right_censored(x[g == i], ~event[g == i])
                           for i in range(2)))
    def optimizer(func, start, args=(), disp=0):
        result = optimize.minimize(func, start, args=args, method="Nelder-Mead",
                                   options={"xatol": 1e-10, "fatol": 1e-11, "maxiter": 2000})
        if not result.success:
            raise RuntimeError(result.message)
        return result.x

    shape, _, scale = stats.weibull_min.fit(data, floc=0, optimizer=optimizer)
    log_sd, _, exp_mu = stats.lognorm.fit(data, floc=0, optimizer=optimizer)
    ln = stats.lognorm(log_sd, scale=exp_mu)
    log_ll = (ln.logpdf(x[event]).sum() + ln.logsf(x[~event]).sum()
              - event.sum()*math.log(unit))
    model = stats.weibull_min(shape, scale=scale)
    ll = (model.logpdf(x[event]).sum() + model.logsf(x[~event]).sum()
          - event.sum()*math.log(unit))
    levels = np.unique(x)
    survival = sf.evaluate(levels)
    median = levels[survival <= .5]
    ref = dict(f0=sum(event & (g == 0)), f1=sum(event & (g == 1)),
               c0=sum(~event & (g == 0)), c1=sum(~event & (g == 1)),
               chi2=rank.statistic**2, p=rank.pvalue, multi_chi2=rank.statistic**2,
               multi_p=rank.pvalue, shape=shape, scale=scale*unit, ll=ll,
               aic=4-2*ll, log_mu=math.log(exp_mu)+math.log(unit), log_sd=log_sd,
               log_ll=log_ll, log_aic=4-2*log_ll, median=median[0]*unit if len(median) else math.nan)
    greenwood = 0.
    for i, (t, s) in enumerate(zip(levels, survival)):
        n = (x >= t).sum()
        d = ((x == t) & event).sum()
        c = ((x == t) & ~event).sum()
        if n > d:
            greenwood += d / (n * (n - d))
        lo, hi = (s, s) if s in (0., 1.) else (bounds.low.evaluate(t), bounds.high.evaluate(t))
        fields = dict(time=t*unit, risk=n, fail=d, cens=c, survival=s,
                      se=s*math.sqrt(greenwood), lower=lo, upper=hi)
        ref.update({f"{k}.{i}": v for k, v in fields.items()})
    pairs = " ".join(f"{int(e)} {a}" for e, a in zip(event, g))
    return name, f"life {cl} {pack(x*unit)} {pairs}", ref


def lifetime_cases(folder):
    # NIST/SEMATECH 8.4.1.3. Alternating groups are artificial for log-rank only.
    time = [54, 187, 216, 240, 244, 335, 361, 373, 375, 386] + [500]*10
    for i, unit in enumerate((1., 2.**600, 2.**-600)):
        yield life_case(f"NIST.Weibull.{i}", time, [1]*10 + [0]*10, [0, 1]*10, .99, unit)
    for cl in (.9, .95, .99):
        yield life_case(f"terminal.{cl}", [1, 2, 3, 4, 5, 6],
                        [1, 1, 0, 1, 1, 1], [0, 0, 1, 1, 0, 1], cl)
        yield life_case(f"ties.{cl}", [1, 1, 2, 3, 3, 3, 5, 6, 6],
                        [1, 0, 1, 1, 0, 1, 0, 1, 0], [0, 1, 0, 1, 1, 0, 0, 1, 0], cl)
        for name, code, col in (("cancer", "2", "sex"), ("veteran", "1", "trt")):
            with (folder / (name + ".csv")).open(newline="") as stream:
                rows = list(csv.DictReader(stream))
            yield life_case(f"{name}.{cl}", [float(r["time"]) for r in rows],
                            [r["status"] == code for r in rows], [int(r[col])-1 for r in rows], cl)


def multigroup_cases(folder):
    import lifelines
    from lifelines.statistics import multivariate_logrank_test

    print("lifelines", lifelines.__version__)
    examples = [("three.tied", [1, 1, 2, 2, 3, 3], [1]*6, [0, 0, 1, 1, 2, 2])]
    for name, code, column in (("veteran", "1", "celltype"), ("cancer", "2", "ph.ecog")):
        with (folder / (name + ".csv")).open(newline="") as stream:
            rows = [r for r in csv.DictReader(stream) if r[column] not in ("", "NA")]
        examples.append((name, [float(r["time"]) for r in rows],
                         [int(r["status"] == code) for r in rows], [r[column] for r in rows]))
    for name, times, observed, labels in examples:
        levels, group = np.unique(labels, return_inverse=True)
        k = len(levels)
        # The reference is fixed while DataLab rotates the omitted group.
        result = multivariate_logrank_test(times, group, observed)
        expected = dict(df=k-1, chi2=result.test_statistic, p=result.p_value)
        for order in permutations(range(k)):
            pairs = " ".join(f"{e} {order[g]}" for e, g in zip(observed, group, strict=True))
            tag = name + "." + "".join(map(str, order))
            yield tag, f"multi 0.95 {pack(times)} {pairs}", expected


def check(probe, folder, output, with_lifelines):
    tests = [*nist_cases(folder), *inference_cases(folder), *lifetime_cases(folder)]
    if with_lifelines:
        tests.extend(multigroup_cases(folder))
    payload = "".join(line + "\n" for _, line, _ in tests)
    result = subprocess.run([str(probe)], input=payload, text=True, capture_output=True, check=True)
    rows = []
    for (name, line, ref), answer in zip(tests, result.stdout.splitlines(), strict=True):
        kind = line.split()[0]
        for (field, expected), value in zip(ref.items(), map(float, answer.split()), strict=True):
            # SciPy's iterative Weibull fit has a looser stopping criterion than closed forms.
            rel = 1e-6 if field in ("shape", "scale", "log_mu", "log_sd") else 2e-9
            absolute = 0. if field in ("diff", "zdiff", "se", "sd", "scale", "time",
                                        "tlo", "thi", "zlo", "zhi", "lo", "hi") else 2e-12
            if field.startswith(("time.", "risk.", "fail.", "cens.")) or field == "median":
                rel = absolute = 0.
            if not math.isfinite(expected):
                ok = math.isnan(value)
            else:
                ok = math.isclose(value, expected, rel_tol=rel, abs_tol=absolute)
            rows.append((kind, name, field, value, expected, "PASS" if ok else "FAIL"))
    if output:
        with output.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(("kind", "sample", "field", "actual", "reference", "status"))
            writer.writerows(rows)
    failures = [row for row in rows if row[-1] == "FAIL"]
    print(f"SciPy {scipy.__version__}, NumPy {np.__version__}, {len(tests)} cases")
    print("Fields:", Counter(row[0] for row in rows))
    print("Failures:", Counter(row[0] for row in failures))
    print(f"{len(failures)} failures in {len(rows)} comparisons")
    for row in failures[:10]:
        print(*row)
    return int(bool(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data-dir", type=Path, required=True)
    parser.add_argument("--download", action="store_true", help="Fetch only absent public files")
    parser.add_argument("--lifelines", action="store_true",
                        help="Also compare three- and four-group log-rank tests with lifelines")
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--temp-root", type=Path)
    parser.add_argument("--csv", type=Path)
    args = parser.parse_args()
    datasets(args.data_dir, args.download)
    if args.probe:
        return check(args.probe.resolve(), args.data_dir, args.csv, args.lifelines)
    with tempfile.TemporaryDirectory(dir=args.temp_root, prefix="datalab-infer-") as tmp:
        exe = make_probe(Path(tmp).resolve(), "inference_numeric_probe.cpp", UNITS)
        return check(exe, args.data_dir, args.csv, args.lifelines)


if __name__ == "__main__":
    raise SystemExit(main())
