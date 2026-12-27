"""Check point vs. batch alarms and mean splits under independent and AR(1) noise.

Run with the same Python environment and monitoring_probe as verify_monitoring.py.
These paired simulations illustrate sensitivity, not a guarantee for production data.
"""

import argparse
import json
import math
from pathlib import Path

import numpy as np
from scipy.stats import f, norm

from verify_monitoring import probe, shift_request, t2_request


BATCHES = 2000
SEED = 12272026
LENGTH = 120
MINIMUM = 15


def paired_scores(data, m):
    """Closed form for two variables, independent of the production factorization."""
    mean = data[:, :m].mean(axis=1, keepdims=True)
    centered = data[:, :m] - mean
    cov = centered.transpose(0, 2, 1) @ centered / (m - 1)
    a, b, d = cov[:, 0, 0], cov[:, 0, 1], cov[:, 1, 1]
    u, v = (data[:, m:] - mean).transpose(2, 1, 0)
    return ((d * u**2 - 2 * b * u * v + a * v**2) / (a * d - b**2)).T


def check_alarms(binary, data, m, alpha, scores):
    upper = f.isf(alpha, 2, m - 2) * 2 * (m + 1) * (m - 1) / (m * (m - 2))
    results = []
    for i in range(0, len(data), 200):
        queries = [t2_request(x, m, alpha) for x in data[i:i + 200]]
        results.extend(probe(binary, queries))
    actual = np.array([line.split() for line in results], dtype=float)
    if actual.shape != (len(data), 2 + data.shape[1] - m) or not np.isfinite(actual).all():
        raise ValueError("Malformed historical monitoring output")
    np.testing.assert_allclose(actual[:, 0], upper, rtol=1e-10)
    np.testing.assert_allclose(actual[:, 2:], scores, rtol=1e-10, atol=1e-10)
    flags = actual[:, 2:] > actual[:, 0, None]
    np.testing.assert_array_equal(flags, scores > upper)
    np.testing.assert_array_equal(flags.sum(axis=1), actual[:, 1])
    return flags


def batch_summary(flags, m, alpha):
    # New observations within a batch share the estimated baseline.
    # Estimate sampling error from the independent batch means.
    rate = flags.mean(axis=1)
    se = rate.std(ddof=1) / math.sqrt(len(flags))
    hits = flags.any(axis=1)
    p = hits.mean()
    return {
        "history": m, "alpha": alpha, "observations_per_batch": flags.shape[1],
        "alarm_points": int(flags.sum()), "point_rate": float(flags.mean()),
        "point_rate_se": float(se), "batches_with_alarm": int(hits.sum()),
        "batch_rate": float(p), "batch_rate_se": math.sqrt(p * (1 - p) / len(flags)),
    }


def false_alarms(binary):
    rng = np.random.default_rng(SEED)
    data = rng.normal(size=(BATCHES, 220, 2))
    results = []
    for m in (30, 120):
        # Both histories end before row 121 and use exactly the same new data.
        view = data[:, 120 - m:]
        scores = paired_scores(view, m)
        previous = None
        for alpha in (0.01, 0.001):
            flags = check_alarms(binary, view, m, alpha, scores)
            if previous is not None and (flags & ~previous).any():
                raise ValueError("A smaller alpha added alarms")
            previous = flags
            results.extend(batch_summary(flags[:, :n], m, alpha) for n in (20, 100))
    return results


def all_endpoints(data, penalty):
    """Exhaustive DP maximizing explained sum of squares minus internal penalties."""
    count, n = data.shape
    sums = np.zeros((count, n + 1))
    np.cumsum(data, axis=1, out=sums[:, 1:])
    best = np.full_like(sums, -np.inf)
    best[:, 0] = penalty
    prev = np.full((count, n + 1), -1, dtype=int)
    for j in range(MINIMUM, n + 1):
        valid = j - MINIMUM + 1
        gain = (sums[:, j:j + 1] - sums[:, :valid])**2 / np.arange(j, MINIMUM - 1, -1)
        scores = best[:, :valid] + gain
        prev[:, j] = scores.argmax(axis=1)
        best[:, j] = scores.max(axis=1) - penalty
    return prev, (data * data).sum(axis=1) - best[:, -1]


def reconstruct(row):
    ends = []
    j = len(row) - 1
    while j > 0:
        ends.append(j)
        if not 0 <= row[j] <= j - MINIMUM:
            raise ValueError("Illegal predecessor")
        j = row[j]
    return list(reversed(ends))


def parse_segments(line, length):
    fields = np.array(line.split(), dtype=float)
    if len(fields) < 7 or (len(fields) - 4) % 3 or not np.isfinite(fields).all():
        raise ValueError("Incomplete or non-finite segment output")
    ends = fields[4::3]
    if (ends != np.floor(ends)).any() or ends[-1] != length or (np.diff(np.r_[0, ends]) < MINIMUM).any():
        raise ValueError("Invalid segment endpoints")
    return fields[:3], ends.astype(int).tolist()


def check_minimum_length(binary):
    pair = np.repeat([0.0, 1.0], MINIMUM)
    line, = probe(binary, [shift_request(pair, MINIMUM, 1)])
    metrics, ends = parse_segments(line, len(pair))
    np.testing.assert_array_equal(ends, [MINIMUM, 2 * MINIMUM])
    np.testing.assert_allclose(metrics, [1, 0, 1], atol=1e-12)


def verify_changes(binary, data):
    increments = np.median(abs(np.diff(data, axis=1)), axis=1)
    sigma = increments / norm.ppf(0.75, scale=math.sqrt(2))
    beta = 2 * math.log(LENGTH) * sigma**2
    prev, objective = all_endpoints(data, beta)
    results = []
    for i in range(0, len(data), 400):
        queries = [shift_request(x, MINIMUM, 0) for x in data[i:i + 400]]
        results.extend(probe(binary, queries))
    values, ends = zip(*(parse_segments(line, LENGTH) for line in results))
    ends = list(ends)
    if ends != [reconstruct(row) for row in prev]:
        raise ValueError("Endpoint disagreement with independent full search")
    actual = np.array(values)
    np.testing.assert_allclose(actual[:, 0], beta, rtol=1e-12)
    np.testing.assert_allclose(actual[:, 2], objective, rtol=1e-12, atol=1e-11)
    changes = [v[:-1] for v in ends]
    expected = actual[:, 1] + beta * np.array([len(cuts) for cuts in changes])
    np.testing.assert_allclose(actual[:, 2], expected, rtol=1e-12)
    return changes, float(np.max(abs(actual[:, 2] - objective)))


def change_summary(cuts, rho, jump, error):
    counts = np.array([len(v) for v in cuts])
    detected = int((counts > 0).sum())
    p = detected / len(cuts)
    result = {
        "rho": rho, "step_in_sd": jump, "split_series": detected,
        "split_rate": p, "split_rate_se": math.sqrt(p * (1 - p) / len(cuts)),
        "multiple_splits": int((counts > 1).sum()), "max_objective_abs": error,
    }
    if jump:
        center = LENGTH // 2
        result.update({
            "new_first_row": center + 1,
            "single_exact": sum(v == [center] for v in cuts),
            "single_within_5": sum(len(v) == 1 and abs(v[0] - center) <= 5 for v in cuts),
        })
    return result


def split_sensitivity(binary):
    rng = np.random.default_rng(SEED + 1)
    noise = rng.normal(size=(BATCHES, LENGTH))
    ar = noise.copy()
    # Starting with N(0, 1) and scaling the innovations keeps marginal variance 1.
    for i in range(1, LENGTH):
        ar[:, i] = 0.6 * ar[:, i - 1] + 0.8 * noise[:, i]
    results = []
    for rho, jump in ((0, 0), (0.6, 0), (0, 0.5), (0, 1), (0, 2)):
        data = (ar if rho else noise).copy()
        data[:, LENGTH // 2:] += jump
        cuts, error = verify_changes(binary, data)
        results.append(change_summary(cuts, rho, jump, error))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    args = parser.parse_args()
    binary = args.probe.resolve(strict=True)
    check_minimum_length(binary)
    report = {
        "batches_per_scenario": BATCHES, "numpy": np.__version__,
        "history": {"seed": SEED, "p": 2, "results": false_alarms(binary)},
        "mean_shift": {"seed": SEED + 1, "length": LENGTH, "minimum_length": MINIMUM,
                       "automatic_penalty": True, "results": split_sensitivity(binary)},
    }
    print(json.dumps(report, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
