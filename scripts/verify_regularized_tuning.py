"""Reproduce DataLab's grouped nested search independently with scikit-learn."""
import argparse
import csv
import hashlib
import io
from itertools import product
from pathlib import Path
import subprocess
import warnings

import numpy as np
from sklearn.exceptions import ConvergenceWarning
from sklearn.linear_model import LassoLars
from sklearn.preprocessing import StandardScaler
from verify_regularized_numeric import dataset, reference as fixed_reference, metrics


def enumerate_lasso(z, y, penalty):
    # For these two eight-column benchmarks, enumerate supports and sign
    # patterns. Solve each restricted KKT system by SVD, then independently
    # check *all* inactive variables. No coordinates are updated iteratively.
    p = z.shape[1]
    if p > 8:
        raise ValueError("Exact support verifier is limited to the 8-column benchmarks")
    centered = y - y.mean()
    for mask in range(1 << p):
        columns = np.flatnonzero([(mask >> j) & 1 for j in range(p)])
        u, s, vh = np.linalg.svd(z[:, columns], full_matrices=False)
        if s.size and s[-1] <= s[0] * 1e-12:
            continue
        signs = np.array(list(product((-1., 1.), repeat=len(columns))))
        restricted = ((u.T @ centered / s) - len(y)*penalty*(signs @ vh.T)/s**2) @ vh
        viable = np.all(restricted * signs > 0, axis=1)
        for part in restricted[viable]:
            beta = np.zeros(p)
            beta[columns] = part
            g = z.T @ (z @ beta-centered) / len(y)
            violation = np.where(beta == 0, np.maximum(0, np.abs(g)-penalty),
                                 np.abs(g+penalty*np.sign(beta)))
            if np.max(violation) <= 1e-9:
                return beta
    raise ArithmeticError("No stationary support found")


def reference(x, y, test, method, penalty, ratio):
    if method != "lasso":
        return fixed_reference(x, y, test, method, penalty, ratio)
    # Independent path solver avoids coordinate descent stalling on near aliases.
    scaler = StandardScaler().fit(x)
    z = scaler.transform(x)
    model = LassoLars(alpha=penalty, max_iter=2000).fit(z, y)
    gradient = z.T @ (model.predict(z)-y) / len(y)
    violation = np.where(model.coef_ == 0, np.maximum(0, np.abs(gradient)-penalty),
                         np.abs(gradient + penalty*np.sign(model.coef_)))
    beta = model.coef_
    if not np.all(np.isfinite(violation)) or np.max(violation) > 1e-9:
        print("Verifying nonstationary LARS fit by exact support search", len(y), penalty)
        beta = enumerate_lasso(z, y, penalty)
    slopes = beta / scaler.scale_
    return (y.mean() + scaler.transform(test) @ beta, y.mean() - scaler.mean_ @ slopes,
            np.column_stack([slopes, beta, np.sqrt(scaler.var_)]))


def split(groups, k):
    # Stable order of first appearance resolves ties in batch size.
    ids = list(dict.fromkeys(groups))
    counts = dict(zip(*np.unique(groups, return_counts=True)))
    totals = [0] * k
    assignment = {}
    for g in sorted(ids, key=lambda item: -counts[item]):
        fold = int(np.argmin(totals))
        assignment[g] = fold
        totals[fold] += counts[g]
    return np.array([assignment[g] for g in groups])


def select(x, y, groups, families):
    folds = split(groups, min(3, len(np.unique(groups))))
    candidates = []
    for method in families:
        losses = []
        ratios = {"ridge": [0], "lasso": [1], "elastic_net": [0.5, 0.25, 0.75]}
        for factor in (100, 10, 1, 0.1, 0.01):
            for ratio in ratios[method]:
                penalty = 0.1 * factor
                fitted = np.empty_like(y)
                for f in np.unique(folds):
                    train = folds != f
                    fitted[~train] = reference(x[train], y[train], x[~train],
                                               method, penalty, ratio)[0]
                losses.append((method, penalty, ratio, np.sqrt(np.mean((y-fitted)**2)),
                               len(np.unique(folds))))
        candidates.append(min(losses, key=lambda item: item[3]))
    return min(candidates, key=lambda item: item[3]), candidates


def check(probe, source, mode, x, y, groups, writer):
    k = 5
    families = ["ridge", "lasso", "elastic_net"] if mode == "compare" else ["elastic_net"]
    stream = io.StringIO()
    print(len(y), x.shape[1], 1, "elastic_net", 0.1, 0.5, k, file=stream)
    np.savetxt(stream, np.column_stack([y, groups, x]), fmt="%.17g")
    data = subprocess.run([probe, mode], input=stream.getvalue(), encoding="utf8",
                          capture_output=True, timeout=300)
    if data.returncode:
        raise RuntimeError(data.stderr or str(data.returncode))
    lines = iter(data.stdout.splitlines())
    outer = split(groups, k)
    full, final_by_method = select(x, y, groups, families)
    by_method = {name: np.empty_like(y) for name in families}
    predictions = np.empty_like(y)
    checked = 0

    def verify(label, actual, expected):
        nonlocal checked
        values = np.atleast_1d(actual).astype(float)
        target = np.atleast_1d(expected).astype(float)
        np.testing.assert_allclose(values, target, rtol=1e-8, atol=1e-8, err_msg=label)
        writer.writerow([source, mode, label, len(target), float(np.max(np.abs(values-target)))])
        checked += len(target)

    def choice(label, target):
        method, *values = next(lines).split()
        if method != target[0]:
            raise AssertionError((label, method, target))
        verify(label, values, target[1:])

    choice("full", full)
    for f in range(k):
        train = outer != f
        best, per_method = select(x[train], y[train], groups[train], families)
        choice(f"outer-{f+1}", best)
        for model in per_method:
            by_method[model[0]][~train] = reference(x[train], y[train], x[~train], *model[:3])[0]
        predictions[~train] = by_method[best[0]][~train]
    for model in final_by_method:
        choice("refit-" + model[0], model)
        verify(model[0], next(lines).split(), metrics(y, by_method[model[0]]))
    verify("pooled", next(lines).split(), metrics(y, predictions))
    train_pred, intercept, coefficients = reference(x, y, x, *full[:3])
    verify("training", next(lines).split(), metrics(y, train_pred))
    for f in range(k):
        verify(f"score-{f+1}", next(lines).split(), metrics(y[outer == f], predictions[outer == f]))
    verify("intercept", next(lines).split()[0], intercept)
    for j, row in enumerate(coefficients):
        verify(f"coefficient-{j+1}", next(lines).split(), row)
    got_folds, got_pred = np.loadtxt(list(lines)).T
    np.testing.assert_array_equal(got_folds, outer)
    verify("predictions", got_pred, predictions)
    print(source, mode, full[:3], "RMSE", metrics(y, predictions)[1],
          "max difference", np.max(np.abs(got_pred-predictions)), "numbers", checked)


def stress(probe):
    """Repeat 100k grouped predictions with two correlated features."""
    rng = np.random.default_rng(20261215)
    n = 100_000
    x = rng.standard_normal((n, 8))
    x[:, 7] = .95*x[:, 0] + .05*x[:, 7]
    y = 16 + 1.8*x[:, 1] - .55*x[:, 3] + .2*x[:, 7] + .3*rng.standard_normal(n)
    buf = io.BytesIO()
    np.savetxt(buf, np.c_[y, np.arange(n)//10, x], fmt=["%.17g", "%d"] + ["%.17g"]*8,
               header="100000 8 1 ridge .1 .5 5", comments="")
    digests = set()
    for run in range(3):
        result = subprocess.run([probe, "compare"], input=buf.getvalue(), capture_output=True, timeout=360)
        if result.returncode:
            raise RuntimeError(result.stderr.decode("utf8", errors="replace"))
        records = result.stdout.splitlines()
        folds, predictions = np.loadtxt(records[-n:]).T
        np.testing.assert_array_equal(np.unique(folds), np.arange(5))
        np.testing.assert_array_equal(np.ptp(folds.reshape(-1, 10), axis=1), 0)
        if not np.isfinite(predictions).all():
            raise AssertionError("Non-finite held-out prediction")
        rmse = np.sqrt(np.mean((predictions-y)**2))
        # Full and five outer choices, then one choice and score per family.
        np.testing.assert_allclose(float(records[6 + 3*2].split()[1]), rmse, atol=1e-12, rtol=0)
        digest = hashlib.sha256(result.stdout).hexdigest()
        digests.add(digest)
        print("100k grouped", run+1, "RMSE", rmse, "SHA256", digest)
    if len(digests) != 1:
        raise AssertionError("Predictions or model selection changed on repeat")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--csv", type=Path, required=True)
    parser.add_argument("--stress", action="store_true", help="also compare three runs on 100k synthetic rows")
    args = parser.parse_args()
    args.data.mkdir(parents=True, exist_ok=True)
    warnings.simplefilter("error", ConvergenceWarning)
    with args.csv.open("w", newline="", encoding="utf8") as output:
        writer = csv.writer(output)
        writer.writerow(["dataset", "mode", "check", "count", "max_abs_difference"])
        for name in ("concrete", "energy"):
            x, y, groups = dataset(args.data, name)
            for mode in ("auto", "compare"):
                check(args.probe, name, mode, x, y, groups, writer)
    if args.stress:
        stress(args.probe)


if __name__ == "__main__":
    main()
