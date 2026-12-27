"""Offline checks for changes of units, translated measurements and large baselines.

Uses the same compiled monitoring_probe as verify_monitoring.py. Input is
synthetic. All expected scores and segment costs are computed independently.
"""

import argparse
import itertools
import json
import math
from pathlib import Path

import numpy as np
from scipy.stats import f

from verify_monitoring import probe, scipy_reference, shift_request, t2_request


SEED = 2026122701


def scaled_error(actual, expected):
    assert np.all(np.isfinite(actual)) and np.all(np.isfinite(expected))
    return float(np.max(abs(actual - expected) / np.maximum(1, abs(expected))))


def batches(rng):
    for p in (2, 3, 5, 8, 16, 24, 32):
        for _ in range(24):
            m = 3 * p + int(rng.integers(8, 110))
            x = rng.integers(-500, 501, size=(m + 50, p))
            x[m + 25:, :2] += int(rng.integers(30, 2600))
            alpha = float(rng.choice([1e-6, .001, .005, .01, .05, .20, .5]))
            order = rng.permutation(p)
            scale = rng.choice([1, -1], p) * np.exp2(rng.integers(-32, 33, p))
            offset = rng.choice([1, -1], p) * 2.0**41
            shifted = (x + offset) * scale
            yield (x, x[:, order], shifted, shifted[:, order]), m, alpha, order


def verify_history(binary, rng):
    models = points = alarms = 0
    qr_error = model_error = component_error = 0.
    limit_error = contribution_error = 0.
    for variants, count, alpha, order in batches(rng):
        limit, *scores = scipy_reference(variants[0], count, alpha)
        scores = np.asarray(scores)
        expected = scores > limit
        history = variants[0][:count]
        delta = variants[0][count + np.argmax(scores)] - history.mean(axis=0)
        reference_parts = delta * np.linalg.solve(np.cov(history.T, ddof=1), delta)
        requests = [t2_request(x, count, alpha) for x in variants]
        pairs = [(r, r.replace("t2 ", "parts ", 1)) for r in requests]
        lines = probe(binary, list(itertools.chain.from_iterable(pairs)))
        for i in range(len(variants)):
            result = np.array(lines[2 * i].split(), dtype=float)
            terms = np.array(lines[2 * i + 1].split(), dtype=float)
            assert result.shape == (len(scores) + 2,) and terms.shape == (len(order) + 2,)
            assert np.all(np.isfinite(result)) and np.all(np.isfinite(terms))
            assert np.array_equal(result[:2], terms[:2])
            parts = terms[2:] if i % 2 == 0 else terms[2:][np.argsort(order)]
            if i == 0:
                original, original_parts = result, parts
            assert result[1] == expected.sum() and np.array_equal(result[2:] > result[0], expected)
            limit_error = max(limit_error, scaled_error(result[0], limit))
            qr_error = max(qr_error, scaled_error(result[2:], scores))
            model_error = max(model_error, scaled_error(result, original))
            peak = max(1., float(scores.max()))
            component_error = max(component_error, float(np.max(abs(parts - original_parts))) / peak)
            contribution_error = max(contribution_error, scaled_error(parts, reference_parts))
            assert abs(parts.sum() - scores.max()) <= 1e-10 * peak
            points += len(scores)
            alarms += int(expected.sum())
            models += 1
    assert max(qr_error, model_error, component_error, contribution_error) < 1e-10
    assert limit_error < 1e-8 and models == 672
    return dict(independent_data_sets=models // 4, models=models, points=points, alarms=alarms,
                alarm_disagreements=0, max_error_vs_QR=qr_error, max_error_vs_original=model_error,
                max_scaled_limit_error=limit_error, max_scaled_contribution_error=contribution_error,
                max_component_error_scaled_by_peak=component_error)


def integer_reference(values, minimum, penalty):
    # All candidate SSEs and penalties are integers in this unit, even after ties.
    n = len(values)
    unit = math.lcm(*range(1, n + 1), 64)
    fee = (unit // 64) * round(penalty * 64)
    sums = list(itertools.accumulate(values, initial=0))
    squares = list(itertools.accumulate((x * x for x in values), initial=0))
    weights = [unit // length for length in range(1, n + 1)]

    def cost(a, b):
        return (squares[b] - squares[a]) * unit - (sums[b] - sums[a])**2 * weights[b - a - 1]

    best = [None] * (n + 1)
    for end in range(minimum, n + 1):
        best[end] = (cost(0, end), 1)
        for split in range(minimum, end - minimum + 1):
            total, count = best[split]
            best[end] = min(best[end], (total + cost(split, end) + fee, count + 1))

    def verify(ends):
        assert ends and ends[-1] == n
        assert all(b - a >= minimum for a, b in zip([0] + ends, ends))
        sse = sum(cost(a, b) for a, b in zip([0] + ends, ends))
        total = sse + fee * (len(ends) - 1)
        assert (total, len(ends)) == best[-1], (n, minimum, penalty, ends)
        return total / unit, sse / unit

    return verify


def sample(rng, kind):
    n = int(rng.integers(67, 228))
    minimum = int(rng.choice([2, 4, 5, 9, 11, 15, n // 2, n // 3, n // 3 + 1]))
    width = int(rng.integers(1, 15))
    i = np.arange(n)
    variants = (rng.integers(-2, 3, n), rng.integers(-50, 51, n), rng.poisson(.15, n),
                (i // width) % 2 * 3, i // width - n // (2 * width), (i % 3 == 0) * 5,
                rng.integers(-1, 2, n) + (i > n // 3) * 7 - (i > 2 * n // 3) * 2,
                np.repeat(rng.integers(0, 8, n // width + 1), width)[:n])
    penalty = float(rng.choice([1 / 64, .25, .5, 1., 2., 5., 16., 64., 512., 8192.]))
    scale = math.ldexp(float(rng.choice([1, -1])), int(rng.integers(-30, 31)))
    return variants[kind], minimum, penalty, scale


def segment_summary_errors(values, ends, fields, offset, scale):
    # Use integer moments and divide only at the end. A large translation
    # increases the representable step of the mean, but must not alter the SD.
    mean_steps = sd_error = 0.
    assert len(fields) == 4 + 3 * len(ends)
    for i, (a, b) in enumerate(zip([0] + ends, ends)):
        part = values[a:b]
        n = len(part)
        total = sum(part)
        mean = ((total + offset * n) / n) * scale
        sd = math.sqrt((n * sum(x * x for x in part) - total**2) / (n * (n - 1)))
        actual_mean, actual_sd = map(float, fields[5 + 3 * i:7 + 3 * i])
        assert math.isfinite(actual_mean) and math.isfinite(actual_sd) and actual_sd >= 0
        step = max(math.ulp(mean), abs(scale) * 1e-16)
        mean_steps = max(mean_steps, abs(actual_mean - mean) / step)
        sd_error = max(sd_error, scaled_error(actual_sd / abs(scale), sd))
    return mean_steps, sd_error


def verify_shifts(binary, rng):
    runs = changes = 0
    error = mean_steps = sd_error = 0.
    lengths = []
    for _ in range(30):
        cases = [sample(rng, j % 8) for j in range(40)]
        requests = []
        for x, minimum, penalty, scale in cases:
            shifted = (x.astype(float) + 2.0**42) * scale
            requests.extend([shift_request(x, minimum, penalty),
                             shift_request(shifted, minimum, penalty * scale**2)])
        replies = probe(binary, requests)
        for i, (x, minimum, penalty, scale) in enumerate(cases):
            check = integer_reference(x.tolist(), minimum, penalty)
            lengths.append(len(x))
            for j, (offset, multiplier) in enumerate(((0, 1.), (2**42, scale))):
                factor = multiplier**2
                fields = replies[2 * i + j].split()
                assert len(fields) % 3 == 1 and float(fields[0]) == penalty * factor
                ends = list(map(int, fields[4::3]))
                optimum, sse = check(ends)
                error = max(error, scaled_error(float(fields[2]) / factor, optimum),
                            scaled_error(float(fields[1]) / factor, sse))
                steps, sd = segment_summary_errors(x.tolist(), ends, fields, offset, multiplier)
                mean_steps = max(mean_steps, steps)
                sd_error = max(sd_error, sd)
                changes += len(ends) - 1
                runs += 1
    assert runs == 2400 and max(error, sd_error) < 5e-13 and mean_steps <= 2, (error, sd_error, mean_steps)
    return dict(synthetic_cases=len(lengths), runs=runs, min_points=min(lengths), max_points=max(lengths),
                max_error_scaled=error, changes_scored=changes, exact_cost_or_count_mismatches=0,
                max_mean_steps=mean_steps, max_sample_sd_error_scaled=sd_error)


def max_baseline(binary, p, m, n):
    # Nonconstant Walsh columns are balanced and pairwise orthogonal. The
    # sample covariance is exactly m/(m-1) times identity for full blocks.
    assert m % 64 == 0 and n % 20 == 0
    block = " ".join(str((-1)**((i & j).bit_count())) for i in range(64) for j in range(1, p + 1))
    current = " ".join("10" if i == 19 and j == 0 else "1" for i in range(20) for j in range(p))
    data = (block + " ") * (m // 64) + (current + " ") * (n // 20)
    line = probe(binary, [f"t2 {m} {n} {p} 0.01 {data}"])[0]
    result = np.array(line.split(), dtype=float)
    assert result.shape == (n + 2,) and np.all(np.isfinite(result))
    limit = float(f.isf(.01, p, m - p)) * p * (m + 1) * (m - 1) / (m * (m - p))
    expected = np.arange(n) % 20 == 19
    scores = (p + 99 * expected) * (m - 1) / m
    error = float(np.max(abs(result[2:] - scores)))
    assert abs(result[0] - limit) < 1e-7 and error < 1e-11
    assert result[1] == n // 20 and np.array_equal(result[2:] > result[0], expected)
    return dict(p=p, history=m, cells=m * p, monitored=n, alarms=int(result[1]),
                upper_limit=float(result[0]), ucl_diff_vs_scipy=abs(float(result[0]) - limit),
                max_score_error=error)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("--capacity", action="store_true", help="Include 4-million-cell baselines")
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError("Enable Python assertions")
    rng = np.random.default_rng(SEED)
    binary = args.probe.resolve(strict=True)
    result = dict(seed=SEED, t2=verify_history(binary, rng), pelt=verify_shifts(binary, rng))
    if args.capacity:
        result["capacity"] = [max_baseline(binary, p, m, 100_000)
                              for p, m in ((4, 1_000_000), (32, 124_992))]
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
