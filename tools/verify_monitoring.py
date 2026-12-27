"""Compare the compiled DataLab kernels with qcc in R, SciPy and ruptures.

Use an isolated reference directory. See docs/research/monitoring-validation.md.
This is an opt-in network benchmark. CTest never downloads reference software.
"""

import argparse
import hashlib
import io
import itertools
import json
import math
from pathlib import Path
import subprocess
import sys
import time
import urllib.request
import zipfile

import numpy as np
import ruptures as rpt
import scipy
from scipy.stats import f, norm

HERE = Path(__file__).resolve().parent
QCC = "https://raw.githubusercontent.com/cran/qcc/ed4429abb50490e8db6c9de708dc2649a1a03b23/"
SOURCES = {
    "boiler.txt.gz": (QCC + "data/boiler.txt.gz",
                      "a7755a853c1b934a05877c5531fdd2731e4c5468511444190a4274a58408198a"),
    "mqcc.R": (QCC + "R/mqcc.R",
               "b62bb1ce03fadb1d2dfa3f7d07fcf4c9132c4448577df886ed68cc02ebebd397"),
    "Nile.csv": ("https://raw.githubusercontent.com/vincentarelbundock/Rdatasets/master/csv/datasets/Nile.csv",
                 "d0452bea38c61e796a4eeb950bf91d20fb5c7f13d5822eadf5990fe54f9c8d07"),
    "winequality.zip": ("https://archive.ics.uci.edu/static/public/186/wine+quality.zip",
                        "3ed56667f4b828242bd732d7d1dd7f2861e54432239d7fa63877014cbb0304d4"),
}


def prepare(folder):
    folder.mkdir(exist_ok=True, parents=True)
    for name, (url, digest) in SOURCES.items():
        path = folder / name
        if path.exists():
            data = path.read_bytes()
        else:
            with urllib.request.urlopen(url, timeout=60) as stream:
                data = stream.read(2_000_000)
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Reference changed: {name}")
        if not path.exists():
            path.write_bytes(data)
    with zipfile.ZipFile(folder / "winequality.zip") as archive:
        wine = np.loadtxt(io.BytesIO(archive.read("winequality-red.csv")), delimiter=";", skiprows=1)
    boiler = np.loadtxt(folder / "boiler.txt.gz", skiprows=1)
    nile = np.loadtxt(folder / "Nile.csv", delimiter=",", skiprows=1)[:, 1:]
    assert wine.shape == (1599, 12) and boiler.shape == (25, 8) and nile.shape == (100, 2)
    # The UI test imports these scratch fixtures to export real DataLab PDFs.
    np.savetxt(folder / "boiler.tsv", boiler, fmt="%.17g", delimiter="\t")
    np.savetxt(folder / "nile.tsv", nile, fmt="%.17g", delimiter="\t")
    return boiler, wine[:, :11], nile


def probe(binary, requests):
    data = "\n".join(requests) + "\n"
    response = subprocess.check_output([str(binary)], input=data, text=True, timeout=300)
    lines = response.splitlines()
    if len(lines) != len(requests):
        raise ValueError("Incomplete probe output")
    return lines


def numeric(values):
    return " ".join(format(x, ".17g") for x in np.asarray(values).flat)


def t2_request(data, count, alpha):
    return f"t2 {count} {len(data) - count} {data.shape[1]} {alpha} " + numeric(data)


def shift_request(data, minimum, penalty):
    return f"pelt {len(data)} {minimum} {penalty} " + numeric(data)


def qcc(folder, cases):
    args = ["node"]
    if sys.platform == "win32":
        args += ["--import", (HERE / "monitoring_webr_windows.mjs").as_uri()]
    args.append(str(HERE / "monitoring_qcc.mjs"))
    payload = {name: {"rows": data.tolist(), "count": count, "alpha": alpha}
               for name, (data, count, alpha) in cases.items()}
    output = subprocess.check_output(args, cwd=folder, input=json.dumps(payload),
                                     text=True, timeout=180)
    return json.loads(output)


def scipy_reference(data, count, alpha):
    center = data[:count].mean(axis=0)
    p = data.shape[1]
    # Independent QR solve avoids constructing or inverting the covariance.
    r = np.linalg.qr(data[:count] - center, mode="r")
    z = np.linalg.solve(r.T, (data[count:] - center).T)
    scores = (count - 1) * (z * z).sum(axis=0)
    scale = p * (count + 1) * (count - 1) / (count * (count - p))
    return np.r_[scale * f.isf(alpha, p, count - p), scores]


def peak_components(binary, args, scores):
    data, count, _ = args
    row = int(np.argmax(scores))
    delta = data[count + row] - data[:count].mean(axis=0)
    expected = delta * np.linalg.solve(np.cov(data[:count].T, ddof=1), delta)
    request = t2_request(*args).replace("t2 ", "parts ", 1)
    terms = np.array(probe(binary, [request])[0].split()[2:], dtype=float)
    np.testing.assert_allclose(terms, expected, rtol=1e-10, atol=1e-10)
    np.testing.assert_allclose(sum(terms), scores[row], rtol=1e-12)
    return {"row": count + row + 1, "terms": terms.tolist(),
            "max_abs": float(abs(terms - expected).max()), "sum_error": abs(sum(terms) - scores[row])}


def historical(binary, folder, boiler, wine):
    cases = {"boiler": (boiler, 18, 0.01), "wine": (wine, 1000, 0.01)}
    reference = qcc(folder, cases)
    checks = {"R": reference["runtime"]}
    for name, args in cases.items():
        result = np.array(probe(binary, [t2_request(*args)])[0].split(), dtype=float)
        values = np.delete(result, 1)
        item = {"ucl": values[0], "n": len(values) - 1, "alarms": int(result[1])}
        for provider, expected in (("qcc", np.array(reference["cases"][name])),
                                   ("scipy", scipy_reference(*args))):
            np.testing.assert_allclose(values, expected, rtol=1e-10, atol=1e-10)
            np.testing.assert_array_equal(values[1:] > values[0], expected[1:] > expected[0])
            assert result[1] == np.count_nonzero(expected[1:] > expected[0])
            item[provider] = {"ucl_abs": abs(values[0] - expected[0]),
                              "score_max_abs": abs(values[1:] - expected[1:]).max()}
        item["peak_components"] = peak_components(binary, args, values[1:])
        checks[name] = item
    return checks


def simulate(binary):
    rng = np.random.default_rng(20261227)
    cases = []
    for _ in range(200):
        train, current = rng.normal(size=(2, 120, 2))
        for x in (current, current + [3, -2]):
            cases.append((np.vstack([train, x]), len(train), 0.01))
    responses = probe(binary, [t2_request(*case) for case in cases])
    alarms = np.zeros(2, dtype=int)
    maximum = 0.0
    for i, (case, line) in enumerate(zip(cases, responses)):
        result = np.array(line.split(), dtype=float)
        expected = scipy_reference(*case)
        values = np.delete(result, 1)
        np.testing.assert_allclose(values, expected, rtol=1e-10, atol=1e-10)
        np.testing.assert_array_equal(values[1:] > values[0], expected[1:] > expected[0])
        maximum = max(maximum, abs(values - expected).max())
        alarms[i % 2] += int(result[1])
    return {"points_per_condition": 24000, "stable": int(alarms[0]), "shifted": int(alarms[1]),
            "max_abs_including_limits": maximum}


def cost(x, breaks, penalty):
    parts = np.split(x, breaks[:-1])
    return sum(((t - t.mean()) ** 2).sum() for t in parts) + (len(parts) - 1) * penalty


def compare_shifts(binary, nile, skchange):
    rng = np.random.default_rng(444)
    noise = rng.normal(0, 0.25, 600)
    step = noise + np.repeat([0.0, 1.5, -0.5], [180, 230, 190])
    spike = noise.copy()
    spike[400] += 12
    cases = [("Nile_auto", nile[:, 1], 10, 0), ("Nile_manual", nile[:, 1], 10, 50000),
             ("two_shifts", step, 30, 12), ("stable", noise, 30, 12), ("spike", spike, 30, 12)]
    commands = [shift_request(x, l, p) for _, x, l, p in cases]
    checks = {}
    for (name, x, minimum, _), line in zip(cases, probe(binary, commands)):
        result = np.array(line.split(), dtype=float)
        penalty, sse, objective = result[:3]
        stops = result[4::3].astype(int).tolist()
        other = rpt.Pelt(model="l2", min_size=minimum, jump=1).fit_predict(x, pen=penalty)
        parts = np.split(x, stops[:-1])
        assert stops[-1] == len(x) and min(map(len, parts)) >= minimum
        np.testing.assert_allclose([t.mean() for t in parts], result[5::3], rtol=1e-12, atol=1e-12)
        np.testing.assert_allclose([t.std(ddof=1) for t in parts], result[6::3], rtol=1e-12)
        np.testing.assert_allclose(sse, cost(x, stops, 0), rtol=1e-12)
        np.testing.assert_allclose(objective, cost(x, stops, penalty), rtol=1e-12)
        item = {"after": stops[:-1], "penalty": penalty, "sse": sse, "objective": objective,
                "ruptures_pelt_after": [int(v) for v in other[:-1]],
                "ruptures_pelt_cost": cost(x, other, penalty), "means": result[5::3].tolist()}
        if name.startswith("Nile"):
            dp = rpt.Dynp(model="l2", min_size=minimum, jump=1).fit(x)
            # Enumerate all feasible counts, not just the count returned by PELT.
            choices = [dp.predict(n_bkps=k) for k in range(len(x) // minimum)]
            best = min(choices, key=lambda b: cost(x, b, penalty))
            assert stops == best == [28, 100]
            item["dynp_after"] = [int(v) for v in best[:-1]]
            item["last_year_before_shift"] = int(nile[best[0] - 1, 0])
            assert objective <= cost(x, other, penalty) + 1e-8
        else:
            assert stops == other == ([180, 410, 600] if name == "two_shifts" else [600])
        if skchange:
            from skchange.detectors import PELT
            for prune in (True, False):
                model = PELT(min_segment_length=int(minimum), penalty=float(penalty),
                             prune=prune, step_size=1)
                boundaries = model.fit_predict(x[:, None]).tolist()
                assert boundaries == stops[:-1], (name, prune, boundaries)
                item["skchange_pruned" if prune else "skchange_unpruned"] = boundaries
        checks[name] = item
    return checks


def reference_penalty(x):
    gaps = abs(np.diff(x))
    if not gaps.any():
        return 0.0
    sigma = np.median(gaps) / norm.ppf(0.75, scale=math.sqrt(2.0))
    if sigma == 0:
        sigma = gaps[gaps > 0].min() / math.sqrt(12.0)
    return 2.0 * math.log(len(x)) * sigma**2


def penalty_check(binary, nile):
    rng = np.random.default_rng(7726)
    samples = [nile[:, 1], np.ones(30), np.repeat([10., 11., 10.], 20)]
    for n in (29, 30, 99, 100, 257):
        for scale in (1e-6, 1., 1e6):
            samples.extend([rng.normal(31., scale, n), rng.poisson(.1, n).astype(float)])
    replies = probe(binary, [shift_request(x, 5, 0) for x in samples])
    expected = np.array([reference_penalty(x) for x in samples])
    actual = np.array([float(reply.split()[0]) for reply in replies])
    np.testing.assert_allclose(actual, expected, rtol=2e-13, atol=0)
    positive = expected > 0
    error = np.max(abs(actual[positive] / expected[positive] - 1))
    return {"cases": len(samples), "max_relative": float(error), "nile": float(expected[0])}


def sensitivity(binary, nile):
    x = nile[:, 1]
    base = reference_penalty(x)
    factors = [0.25, 0.5, 1, 2, 4, 8]
    boundaries = {}
    maximum = 0.0
    for length in (5, 10, 15, 20, 25, 30):
        dp = rpt.Dynp(model="l2", min_size=length, jump=1).fit(x)
        candidates = [dp.predict(n_bkps=k) for k in range(len(x) // length)]
        penalties = [float(factor * base) for factor in factors]
        replies = probe(binary, [shift_request(x, length, penalty) for penalty in penalties])
        row = []
        for penalty, reply in zip(penalties, replies):
            stops = list(map(int, reply.split()[4::3]))
            best = min(candidates, key=lambda b: cost(x, b, penalty))
            optimum = cost(x, best, penalty)
            assert stops == best, (length, penalty, stops, best)
            assert abs(cost(x, stops, penalty) - optimum) < 1e-7
            maximum = max(maximum, abs(float(reply.split()[2]) - optimum))
            row.append(stops[:-1])
        boundaries[str(length)] = row
    assert maximum < 1e-7
    return {"factors": factors, "after_by_minimum": boundaries, "max_cost_error": float(maximum)}


def full_search(x, minimum, penalty):
    n = len(x)
    prefix = np.cumsum(np.r_[0.0, x])
    squares = np.cumsum(np.r_[0.0, x * x])
    dp = np.full(n + 1, np.inf)
    dp[0] = 0
    for j in range(minimum, n + 1):
        i = np.arange(j - minimum + 1)
        errors = squares[j] - squares[i] - (prefix[j] - prefix[i]) ** 2 / (j - i)
        dp[j] = (dp[i] + errors + penalty * (i > 0)).min()
    return dp[-1]


def random_check(binary):
    rng = np.random.default_rng(9458)
    cases = []
    for _ in range(6000):
        n = rng.integers(5, 67)
        minimum = rng.integers(2, n // 2 + 1)
        x = rng.integers(-3, 4, n).astype(float)
        penalty = rng.choice([0.01, 0.5, 2.0, 3.0, 5.0, 10.0, 21.0])
        cases.append((x, minimum, penalty))
    out = probe(binary, [shift_request(*case) for case in cases])
    maximum = 0.0
    for case, response in zip(cases, out):
        objective = float(response.split()[2])
        maximum = max(maximum, abs(objective - full_search(*case)))
    assert maximum <= 1e-8
    return {"count": len(cases), "max_abs_cost": maximum}


def t2_grid(binary):
    rng = np.random.default_rng(27939)
    cases = []
    for p in (2, 3, 4, 5, 8, 16, 21, 32):
        for m in (p + 1, p + 2, p + 3, 2*p + 31, 2*p + 32, 2*p + 33, 128, 1001):
            for alpha in (1e-6, 2e-6, .001, .0027, .05, .311, .5):
                cases.append((rng.normal(size=(m + 4, p)), m, alpha))
    results = probe(binary, [t2_request(*case) for case in cases])
    limits, scores = [], []
    for case, line in zip(cases, results):
        actual = np.delete(np.array(line.split(), dtype=float), 1)
        expected = scipy_reference(*case)
        relative = np.abs(actual - expected) / np.maximum(1.0, expected)
        limits.append(relative[0])
        scores.append(relative[1:].max())
        np.testing.assert_array_equal(actual[1:] > actual[0], expected[1:] > expected[0])
    assert max(limits) < 1e-8 and max(scores) < 1e-8
    return {"configurations": len(cases), "points": len(cases) * 4,
            "ucl_max_scaled": max(limits), "scores_max_scaled": max(scores), "alarm_mismatches": 0}


def high_precision_limits(binary):
    import mpmath as mp
    grid = [(m, p, alpha) for p in (2, 3, 4, 5, 7, 8, 11, 16, 21, 31, 32)
            for m in (p+1, p+2, 2*p+32, 2*p+33, 1000, min(4000000//p, 1000000))
            for alpha in (1e-6, .0001, .0027, .01, .05, .5)]
    limits = probe(binary, [f"limit {m} {p} {alpha}" for m, p, alpha in grid])
    errors = []
    with mp.workdps(60):
        for (m, p, alpha), value in zip(grid, limits):
            odds = mp.mpf(float(value)) * m / (m*m - 1)
            prob = mp.betainc(mp.mpf(m-p)/2, mp.mpf(p)/2, 0, 1 / (1 + odds), regularized=True)
            errors.append(float(abs(prob / alpha - 1)))
    assert max(errors) < 1e-8
    return {"mpmath": mp.__version__, "configurations": len(grid), "max_relative_tail_error": max(errors)}


def integer_optimum(x, minimum, penalty, unit):
    # Every possible segment length divides unit, so SSE comparisons are exact.
    n = len(x)
    best = [(0, 0)] + [None] * n
    for j in range(minimum, n + 1):
        for i in range(j - minimum + 1):
            if best[i] is None:
                continue
            part = x[i:j]
            sse = sum(t * t for t in part) * unit - sum(part) ** 2 * (unit // len(part))
            candidate = (best[i][0] + sse + (penalty if i else 0), best[i][1] + 1)
            if best[j] is None or candidate < best[j]:
                best[j] = candidate
    return best[n]


def exhaustive(binary):
    unit = math.lcm(*range(1, 9))
    xs = list(itertools.product(range(3), repeat=8))
    total = 0
    for length in (2, 3, 4):
        for penalty in (0.25, 0.5, 1, 2):
            replies = probe(binary, [shift_request(x, length, penalty) for x in xs])
            for x, reply in zip(xs, replies):
                fields = reply.split()
                cost_units, segments = integer_optimum(x, length, int(penalty * unit), unit)
                assert abs(float(fields[2]) * unit - cost_units) < 1e-8, (x, reply)
                assert len(fields[4::3]) == segments
                total += 1
    return {"count": total, "cost_or_count_mismatches": 0}


def stress(binary):
    rng = np.random.default_rng(29209)
    samples = {}
    for n in (10000, 25000, 100000, 250000):
        noise = rng.normal(size=n)
        samples[f"stable_{n}"] = (noise, 10, [])
        signal = noise + np.repeat([-3.0, 2.0, 1.0, 7.0], n // 4)
        samples[f"four_levels_{n}"] = (signal, 10, [n // 4, n // 2, 3 * n // 4])
    samples["dense"] = (np.tile(np.repeat([1., 2.], 25), 5000), 10, list(range(25, 250000, 25)))
    samples["minimum"] = (np.repeat([1., 2., 1.], 80000), 80000, [80000, 160000])
    out = {}
    for name, (x, length, expected) in samples.items():
        request = shift_request(x, length, 0)
        start = time.perf_counter()
        fields = probe(binary, [request])[0].split()
        elapsed = time.perf_counter() - start
        ends = list(map(int, fields[4::3]))
        assert ends[-1] == len(x) and len(ends) == len(expected) + 1
        error = max((abs(a - b) for a, b in zip(ends[:-1], expected)), default=0)
        assert error <= (5 if name.startswith("four_levels") else 0)
        np.testing.assert_allclose(float(fields[2]), cost(x, ends, float(fields[0])), rtol=1e-10)
        out[name] = {"n": len(x), "changes": len(ends) - 1, "max_boundary_error": error,
                     "candidate_updates": int(fields[3]), "cli_seconds": round(elapsed, 3)}
    train = rng.normal(size=(100000, 3))
    test = rng.normal(size=(100000, 3))
    test[50000:] += [1, -2, 3]
    case = (np.vstack([train, test]), len(train), 0.01)
    request = t2_request(*case)
    start = time.perf_counter()
    result = np.array(probe(binary, [request])[0].split(), dtype=float)
    elapsed = time.perf_counter() - start
    expected = scipy_reference(*case)
    np.testing.assert_allclose(np.delete(result, 1), expected, rtol=1e-10, atol=1e-10)
    np.testing.assert_array_equal(result[2:] > result[0], expected[1:] > expected[0])
    out["t2"] = {"history": len(train), "new": len(test), "alarms": int(result[1]),
                 "score_max_abs": abs(expected[1:] - result[2:]).max(), "cli_seconds": round(elapsed, 3)}
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("probe", type=Path)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--extended", action="store_true", help="Run exact integer DP and F/QR sweeps")
    parser.add_argument("--skchange", action="store_true", help="Compare with skchange PELT with and without pruning")
    parser.add_argument("--stress", action="store_true", help="Include long sequences and 100k monitored rows")
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError("Enable Python assertions")
    boiler, wine, nile = prepare(args.folder)
    result = {"numpy": np.__version__, "scipy": scipy.__version__, "ruptures": rpt.__version__,
              "historical": historical(args.probe, args.folder, boiler, wine),
              "simulation": simulate(args.probe), "changes": compare_shifts(args.probe, nile, args.skchange),
              "full_search": random_check(args.probe)}
    if args.skchange:
        from importlib.metadata import version
        result["skchange"] = version("skchange")
    if args.extended:
        result["automatic_penalty"] = penalty_check(args.probe, nile)
        result["nile_sensitivity"] = sensitivity(args.probe, nile)
        result["grid"] = t2_grid(args.probe)
        result["high_precision"] = high_precision_limits(args.probe)
        result["exhaustive"] = exhaustive(args.probe)
    if args.stress:
        result["stress"] = stress(args.probe)
    text = json.dumps(result, indent=2, allow_nan=False)
    (args.folder / "monitoring-results.json").write_text(text + "\n", encoding="utf-8")
    print(text)


if __name__ == "__main__":
    main()
