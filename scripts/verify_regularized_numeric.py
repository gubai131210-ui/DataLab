"""Compare production regularized regression to scikit-learn on public UCI data."""
import argparse
import csv
import hashlib
import io
from pathlib import Path
import subprocess
from urllib.request import urlopen
import warnings
import zipfile

import numpy as np
import openpyxl
import sklearn
from sklearn.exceptions import ConvergenceWarning
from sklearn.linear_model import ElasticNet, Lasso, Ridge
from sklearn.metrics import mean_absolute_error, root_mean_squared_error, r2_score
from sklearn.model_selection import GroupKFold
from sklearn.preprocessing import StandardScaler
import xlrd


ARCHIVES = {
    "concrete": ("165/concrete+compressive+strength",
                 "dad85d14de8aee4e07479daa774e6b569a313715b71a3b92c95a07cf91c2c9a7"),
    "energy": ("242/energy+efficiency",
               "499441eee27929a4b00417f58fd8c63c9cc14b8a71520cd0dd27fcb626738351"),
}


def dataset(folder, name):
    url, digest = ARCHIVES[name]
    path = folder / (name + ".zip")
    if path.exists():
        data = path.read_bytes()
    else:
        with urlopen("https://archive.ics.uci.edu/static/public/" + url + ".zip", timeout=90) as src:
            data = src.read()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"{path}: unexpected SHA-256")
    if not path.exists():
        path.write_bytes(data)
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        if name == "concrete":
            sheet = xlrd.open_workbook(file_contents=archive.read("Concrete_Data.xls")).sheet_by_index(0)
            rows = [sheet.row_values(i) for i in range(1, sheet.nrows)]
            width = 7
        else:
            book = openpyxl.load_workbook(io.BytesIO(archive.read("ENB2012_data.xlsx")),
                                          read_only=True, data_only=True)
            rows = [r[:9] for r in book.active.iter_rows(min_row=2, values_only=True)
                    if any(x is not None for x in r[:9])]
            book.close()
            width = 5
    data = np.asarray(rows, dtype=float)
    x, y = data[:, :8], data[:, 8]
    groups = np.unique(x[:, :width], axis=0, return_inverse=True)[1]
    return x, y, groups


def reference(x, y, test, method, penalty, ratio):
    # Each fit owns its scaler. The response is centered by the estimator only.
    scaler = StandardScaler().fit(x)
    if method == "ridge":
        model = Ridge(alpha=len(y) * penalty, solver="svd")
    elif method == "lasso":
        model = Lasso(alpha=penalty, tol=1e-13, max_iter=200000)
    else:
        model = ElasticNet(alpha=penalty, l1_ratio=ratio, tol=1e-13, max_iter=200000)
    model.fit(scaler.transform(x), y)
    coefficients = model.coef_ / scaler.scale_
    intercept = model.intercept_ - scaler.mean_ @ coefficients
    return (model.predict(scaler.transform(test)), intercept,
            np.column_stack([coefficients, model.coef_, np.sqrt(scaler.var_)]))


def metrics(y, pred):
    return [len(y), root_mean_squared_error(y, pred), mean_absolute_error(y, pred),
            r2_score(y, pred) if np.ptp(y) else np.nan]


def run(probe, x, y, groups, k, method, penalty, ratio):
    stream = io.StringIO()
    print(len(x), x.shape[1], int(groups is not None), method, penalty, ratio, k, file=stream)
    np.savetxt(stream, np.column_stack([y, x] if groups is None else [y, groups, x]), fmt="%.17g")
    result = subprocess.run([probe], input=stream.getvalue(), capture_output=True,
                            encoding="utf8", timeout=180)
    if result.returncode:
        raise RuntimeError(result.stderr or str(result.returncode))
    rows = result.stdout.splitlines()
    scores = np.loadtxt(rows[:k + 2])
    intercept, iterations, kkt = map(float, rows[k + 2].split())
    start = k + 3
    coef = np.loadtxt(rows[start:start + x.shape[1]], ndmin=2)
    folds, oof = np.loadtxt(rows[start + x.shape[1]:]).T
    if not np.array_equal(np.unique(folds), np.arange(k)) or len(oof) != len(y):
        raise AssertionError("Incomplete validation coverage")
    return scores, intercept, coef, folds.astype(int), oof, int(iterations), kkt


def verify(probe, name, x, y, groups, mode, method, penalty, ratio, k, writer):
    split = groups
    if mode == "GroupKFold":
        # Whole independent sklearn validation folds become indivisible batches.
        split = np.full(len(y), -1)
        for f, (_, test) in enumerate(GroupKFold(k).split(x, y, groups)):
            split[test] = f
    scores, intercept, coef, folds, oof, iterations, kkt = run(
        probe, x, y, split, k, method, penalty, ratio)
    predictions = np.empty_like(y)
    per_fold = []
    for f in range(k):
        test = folds == f
        if groups is not None and np.intersect1d(groups[test], groups[~test]).size:
            raise AssertionError("Batch leakage")
        if mode == "GroupKFold" and not np.array_equal(test, split == split[test][0]):
            raise AssertionError("Unexpected validation rows")
        predictions[test] = reference(x[~test], y[~test], x[test], method, penalty, ratio)[0]
        per_fold.append(metrics(y[test], predictions[test]))
    fitted, baseline, coefficients = reference(x, y, x, method, penalty, ratio)
    target = np.asarray([metrics(y, predictions), metrics(y, fitted), *per_fold])
    total = 0
    worst = 0.0
    for actual, expected, label in [(oof, predictions, "OOF"), (scores, target, "scores"),
                                    (coef, coefficients, "coefficients"),
                                    (intercept, baseline, "intercept")]:
        np.testing.assert_allclose(actual, expected, rtol=1e-8, atol=1e-8, equal_nan=True,
                                   err_msg=f"{name} {method} {mode} {label}")
        worst = max(worst, float(np.nanmax(np.abs(actual - expected))))
        total += np.size(actual)
    # For Elastic Net, independently solve the stationarity equations on the
    # active set. Check signs and the zero-coordinate inequalities as well.
    if method == "elastic_net":
        z = StandardScaler().fit_transform(x)
        b = coef[:, 1]
        active = b != 0
        a = z[:, active]
        normal = a.T @ a / len(y) + penalty * (1 - ratio) * np.eye(active.sum())
        rhs = a.T @ (y - y.mean()) / len(y) - penalty * ratio * np.sign(b[active])
        exact = np.zeros_like(b)
        exact[active] = np.linalg.solve(normal, rhs)
        grad = z.T @ (z @ exact - (y - y.mean())) / len(y) + penalty * (1 - ratio) * exact
        if np.any(np.sign(b) != np.sign(exact)) or np.any(abs(grad[~active]) > penalty * ratio + 1e-10):
            raise AssertionError("Invalid Elastic Net support")
        np.testing.assert_allclose(b, exact, rtol=1e-8, atol=1e-8)
        worst = max(worst, float(np.max(np.abs(b - exact))))
        total += len(b)
    delta = float(np.max(np.abs(oof - predictions)))
    writer.writerow([name, mode, method, penalty, ratio, len(y), k, *scores[0, 1:],
                     *target[0, 1:], delta, worst, total, iterations, kkt])
    print(name, mode, method, penalty, ratio, "RMSE", scores[0, 1], "max OOF error", delta)
    return total


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--csv", type=Path, required=True)
    args = parser.parse_args()
    args.data.mkdir(parents=True, exist_ok=True)
    warnings.simplefilter("error", ConvergenceWarning)
    print("scikit-learn", sklearn.__version__, "numpy", np.__version__)
    rng = np.random.default_rng(20261215)
    methods = [("ridge", 0), ("lasso", 1), ("elastic_net", 0.5)]
    count = 0
    with args.csv.open("w", newline="", encoding="utf8") as output:
        writer = csv.writer(output)
        writer.writerow(["dataset", "folds_by", "method", "lambda", "ratio", "n", "folds",
                         "rmse", "mae", "r2", "ref_rmse", "ref_mae", "ref_r2",
                         "max_prediction_diff", "max_diff", "checks", "iterations", "kkt"])
        for name in ARCHIVES:
            x, y, groups = dataset(args.data, name)
            print(name, x.shape, len(np.unique(groups)), "groups")
            for mode in ("GroupKFold", "DataLab"):
                for method, ratio in methods:
                    count += verify(args.probe, name, x, y, groups, mode,
                                    method, 0.1, ratio, 5, writer)
        for n, p in [(27, 42), (103, 6), (501, 16), (19, 513)]:
            x = rng.normal(size=(n, p))
            y = x[:, 0] * 3 - x[:, 1] * 0.2 + rng.normal(size=n)
            x[:, 2] = 7
            x[:, 1] *= 0.001
            for method, ratio in methods + [("elastic_net", 0.05), ("elastic_net", 0.95)]:
                for penalty in (0.01, 0.5, 5.0):
                    count += verify(args.probe, f"random{n}", x, y, None, "shuffled",
                                    method, penalty, ratio, 5, writer)
    print(count, "comparisons passed")


if __name__ == "__main__":
    main()
