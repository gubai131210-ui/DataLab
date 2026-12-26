"""Offline reference experiments for the DataLab non-MES algorithm roadmap.

Uses seeded simulations and, optionally, a local copy of qcc's boiler data.
The simulated scenarios illustrate possible extensions for offline evaluation.
"""
import argparse
import json
from pathlib import Path
import subprocess

import numpy as np
import ruptures as rpt
from scipy.stats import beta, f
from sklearn.linear_model import Ridge
from sklearn.metrics import mean_absolute_error
from sklearn.model_selection import TimeSeriesSplit


def score(rows, baseline):
    residual = rows - baseline.mean(axis=0)
    covariance = np.cov(baseline, rowvar=False, ddof=1)
    return np.sum(residual * np.linalg.solve(covariance, residual.T).T, axis=1)


def run_probe(probe, rows, *flags):
    data = str(len(rows)) + "\n" + "\n".join(
        " ".join(f"{value:.17g}" for value in row) for row in rows) + "\n"
    raw = subprocess.run([str(probe.resolve()), *flags], check=True, text=True, input=data,
                         capture_output=True, timeout=30)
    return np.asarray([line.split() for line in raw.stdout.splitlines()], dtype=float)


def boiler_reference(path, probe):
    """Match the qcc mqcc example. Phase II here checks the upper limit only."""
    rows = np.loadtxt(path, skiprows=1)
    if rows.shape != (25, 8):
        raise ValueError("Expected the 25 x 8 qcc boiler temperature table with a header")
    n, p = rows.shape
    means = rows.mean(axis=0)
    np.testing.assert_allclose(means, [525, 513.56, 538.92, 521.68, 503.8, 512.44, 478.72, 477.24])
    # For a centered matrix, T² equals (n-1) times the diagonal of the projection.
    q, _ = np.linalg.qr(rows - means, mode="reduced")
    t2 = (n - 1) * np.sum(q ** 2, axis=1)
    limits = np.array([
        (n - 1)**2 / n * beta.ppf(0.999, p / 2, (n - p - 1) / 2),
        p * (n + 1) * (n - 1) / (n * (n - p)) * f.ppf(0.999, p, n - p)])
    np.testing.assert_array_equal(np.round(limits, 5), [17.41705, 70.02943])
    alarms = (np.flatnonzero(t2 > limits[0]) + 1).tolist()
    assert alarms == [9]
    result = dict(upper_limits=limits.tolist(), phase1_alarms=alarms, ninth_t2=float(t2[8]))
    if probe:
        actual = run_probe(probe, rows, "--boiler")
        expected = np.column_stack((limits, np.tile(t2, (2, 1))))
        np.testing.assert_allclose(actual, expected, atol=1e-10, rtol=0)
        result["cpp_max_limit_error"] = float(np.abs(actual[:, 0] - limits).max())
        result["cpp_max_score_error"] = float(np.abs(actual[:, 1:] - t2).max())
    return result


def hotelling(probe):
    rng = np.random.default_rng(6328)
    n, p, alpha = 120, 2, 0.01
    history = rng.normal(size=(n, p))
    future = rng.normal(size=(n, p))
    shifted = future + np.array([3.0, -2.0])
    limit = p * (n + 1) * (n - 1) / (n * (n - p)) * f.ppf(1 - alpha, p, n - p)
    fitted = score(shifted, shifted)
    fixed = score(shifted, history)
    # Re-fitting after adding a constant vector hides the entire mean shift.
    np.testing.assert_allclose(fitted, score(future, future), atol=1e-12)
    out = dict(limit=float(limit), reference_alarms=int((score(future, history) > limit).sum()),
               refit_alarms=int((fitted > limit).sum()), fixed_alarms=int((fixed > limit).sum()))
    if probe:
        values, = run_probe(probe, shifted)
        np.testing.assert_allclose(values, np.r_[limit, fitted], atol=1e-8, rtol=0)
        out["cpp_max_error"] = float(np.max(np.abs(values - np.r_[limit, fitted])))
    return out


def monitoring_repeats(limit):
    """Repeat the shift study without treating within-batch rows as independent trials."""
    rng = np.random.default_rng(2607)
    rates = []
    for _ in range(200):
        baseline = rng.normal(size=(120, 2))
        future = rng.normal(size=(120, 2))
        shifted = future + np.array([3.0, -2.0])
        values = (score(future, baseline), score(shifted, shifted), score(shifted, baseline))
        rates.append([float((s > limit).mean()) for s in values])
    return dict(zip(("stable_fixed", "shifted_refit", "shifted_fixed"),
                    np.mean(rates, axis=0).tolist()))


def exact_segments(values, minimum=30, penalty=12.0):
    """Independent quadratic dynamic program for the univariate L2 objective."""
    size = len(values)
    sums = np.r_[0.0, np.cumsum(values)]
    squares = np.r_[0.0, np.cumsum(values * values)]
    best = np.full(size + 1, np.inf)
    best[0] = -penalty
    previous = np.zeros(size + 1, dtype=int)
    for stop in range(minimum, size + 1):
        starts = np.arange(stop - minimum + 1)
        error = squares[stop] - squares[starts] - (sums[stop] - sums[starts]) ** 2 / (stop - starts)
        scores = best[starts] + error + penalty
        previous[stop] = np.argmin(scores)
        best[stop] = scores[previous[stop]]
    indices = []
    while previous[size]:
        size = previous[size]
        indices.append(int(size))
    return indices[::-1]


def forward_validation():
    rng = np.random.default_rng(604)
    x = rng.normal(size=(600, 3))
    y = x @ np.array([1.2, 0.7, -0.4]) + rng.normal(0, 0.12, 600)
    y[300:] += 1.5
    y[480:] -= 1.2
    splits = TimeSeriesSplit(n_splits=5, test_size=60, gap=10, max_train_size=240)
    errors = {"mixed": [], "past": []}
    future_rows = []
    for past, test in splits.split(x):
        # Identical test windows, buffer and training sizes. The comparator
        # allows future records, emulating retrospective validation.
        pool = np.r_[np.arange(test.min() - 10), np.arange(test.max() + 11, len(x))]
        mixed = rng.choice(pool, size=len(past), replace=False)
        future_rows.append(int(np.sum(mixed > test.max())))
        assert len(past) == len(mixed) == 240 and past.max() + 10 < test.min()
        for name, train in (("mixed", mixed), ("past", past)):
            assert not np.intersect1d(train, test).size
            model = Ridge(alpha=1.0).fit(x[train], y[train])
            errors[name].append(float(mean_absolute_error(y[test], model.predict(x[test]))))
    stats = {name: dict(folds=values, mean=float(np.mean(values))) for name, values in errors.items()}
    return dict(stats, future_rows_in_mixed=future_rows)


def change_points():
    noise = np.random.default_rng(423).normal(0, 0.25, 600)
    series = noise + np.repeat([0.0, 1.5, -0.5], [180, 230, 190])
    output = {}
    for key, values in (("stationary", noise), ("shifted", series)):
        algo = rpt.Pelt(model="l2", min_size=30, jump=1)
        ends = algo.fit(values).predict(pen=12.0)
        assert ends[-1] == len(series)
        output[key] = ends[:-1]
        assert output[key] == exact_segments(values)
    assert output == {"stationary": [], "shifted": [180, 410]}
    return output


def split_conformal():
    rng = np.random.default_rng(209)
    x = rng.normal(size=(2000, 3))
    y = x @ np.array([1.2, 0.7, -0.4]) + rng.normal(0, 0.5, 2000)
    model = Ridge(alpha=1.0).fit(x[:600], y[:600])
    calibration = np.abs(y[600:1000] - model.predict(x[600:1000]))
    rank = int(np.ceil((len(calibration) + 1) * 0.90))
    radius = np.sort(calibration)[rank - 1]
    residual = y[1000:] - model.predict(x[1000:])
    return dict(rank=rank, width=float(2 * radius),
                stable_coverage=float(np.mean(abs(residual) <= radius)),
                shifted_coverage=float(np.mean(abs(residual + 1) <= radius)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, help="optional compiled DataLab T² reference probe")
    parser.add_argument("--boiler", type=Path, help="local qcc boiler.txt.gz or boiler.txt")
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError("Use Python without -O to enable test assertions.")
    result = hotelling(args.probe)
    report = dict(hotelling=result, repeats=monitoring_repeats(result["limit"]),
                  forward=forward_validation(), changes=change_points(), conformal=split_conformal())
    if args.boiler:
        report["boiler"] = boiler_reference(args.boiler, args.probe)
    print(json.dumps(report, indent=2))
