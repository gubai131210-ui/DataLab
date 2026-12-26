"""Offline reference experiments for the DataLab non-MES algorithm roadmap.

Only seeded synthetic data is used. These are proposed validation cases, not
desktop algorithms or production acceptance thresholds.
"""
import argparse
import json
from pathlib import Path
import subprocess

import numpy as np
import ruptures as rpt
from scipy.stats import f
from sklearn.linear_model import Ridge
from sklearn.metrics import mean_absolute_error
from sklearn.model_selection import TimeSeriesSplit


def score(rows, baseline):
    residual = rows - baseline.mean(axis=0)
    covariance = np.cov(baseline, rowvar=False, ddof=1)
    return np.sum(residual * np.linalg.solve(covariance, residual.T).T, axis=1)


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
        data = str(n) + "\n" + "\n".join(f"{a:.17g} {b:.17g}" for a, b in shifted) + "\n"
        raw = subprocess.run([str(probe.resolve())], check=True, text=True, input=data,
                             capture_output=True, timeout=30)
        values = np.fromstring(raw.stdout, sep=" ")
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
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError("Use Python without -O to enable test assertions.")
    result = hotelling(args.probe)
    print(json.dumps(dict(hotelling=result, repeats=monitoring_repeats(result["limit"]),
                          forward=forward_validation(),
                          changes=change_points(), conformal=split_conformal()), indent=2))
