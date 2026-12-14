"""Independent classification checks. Python 3.10+, NumPy, SciPy, scikit-learn and g++."""
import argparse
import csv
import math
import os
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

for variable in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ[variable] = "1"

import numpy as np
import sklearn
from sklearn.covariance import EmpiricalCovariance
from sklearn.datasets import load_iris, load_wine
from sklearn.discriminant_analysis import LinearDiscriminantAnalysis
from sklearn.metrics import accuracy_score, balanced_accuracy_score, confusion_matrix, f1_score
from sklearn.model_selection import StratifiedKFold
from sklearn.naive_bayes import GaussianNB
from sklearn.neighbors import KNeighborsClassifier
from sklearn.preprocessing import StandardScaler

from verify_quality_numeric import ROOT, make_probe


def folds_for(y, batches, k):
    if batches is None:
        fold = np.empty(len(y), dtype=int)
        for i, (_, test) in enumerate(StratifiedKFold(k).split(y, y)):
            fold[test] = i
        return fold
    # DataLab keeps first-appearance order for equally large batches.
    sizes = Counter(batches)
    load = [0] * k
    mapping = {}
    for batch, size in sizes.most_common():
        selected = int(np.argmin(load))
        mapping[batch] = selected
        load[selected] += size
    fold = np.array([mapping[b] for b in batches])
    for b in sizes:
        assert len(set(fold[batches == b])) == 1
    return fold


def metrics(ref, method, y, predicted):
    table = confusion_matrix(y, predicted)
    ref[method] = method
    ref[method + ".accuracy"] = accuracy_score(y, predicted)
    ref[method + ".balanced"] = balanced_accuracy_score(y, predicted)
    ref[method + ".macro_f1"] = f1_score(y, predicted, average="macro", zero_division=0)
    ref[method + ".errors"] = np.count_nonzero(y != predicted)
    for i, label in enumerate(predicted):
        ref[f"{method}.prediction{i}"] = int(label)
    for a, row in enumerate(table):
        prefix = f"{method}.class{a}."
        ref[prefix + "support"] = row.sum()
        ref[prefix + "predicted"] = table[:, a].sum()
        ref[prefix + "correct"] = row[a]
        ref[prefix + "recall"] = row[a] / row.sum()
        ref[prefix + "f1"] = 2 * row[a] / (row.sum() + table[:, a].sum())
        for b, value in enumerate(row):
            ref[prefix + f"to{b}"] = value


class PooledCovariance(EmpiricalCovariance):
    """Each class contributes its scatter divided by N-C after prior weighting."""

    def __init__(self, n, classes):
        super().__init__(store_precision=False)
        self.n = n
        self.classes = classes

    def fit(self, x, y=None):
        super().fit(x, y)
        self.covariance_ *= self.n / (self.n - self.classes)
        return self


def reference(x, y, method, folds, k, batches):
    if method == "lda":
        # The default SVD estimator uses different divisors across sklearn releases.
        # Explicitly request the same unbiased pooled covariance as the documented LDA.
        model = LinearDiscriminantAnalysis(
            solver="lsqr", covariance_estimator=PooledCovariance(len(y), len(np.unique(y)))
        ).fit(x, y)
        ref = {"accuracy": model.score(x, y)}
        for i, label in enumerate(model.predict(x)):
            ref[f"prediction{i}"] = int(label)
        for i, mean in enumerate(model.means_.ravel()):
            ref[f"mean{i}"] = mean
        return ref
    fold = folds_for(y, batches, folds)
    methods = ["gaussian_nb", "knn"] if method == "compare" else [method]
    ref = {"models": len(methods)}
    ref.update({f"fold{i}": f for i, f in enumerate(fold)})
    for name in methods:
        predicted = np.empty_like(y)
        for f in range(folds):
            train, test = fold != f, fold == f
            scaler = StandardScaler().fit(x[train])
            active = scaler.var_ > 0
            z = scaler.transform(x)[:, active]
            model = (GaussianNB() if name == "gaussian_nb"
                     else KNeighborsClassifier(n_neighbors=k, algorithm="brute"))
            predicted[test] = model.fit(z[train], y[train]).predict(z[test])
        metrics(ref, name, y, predicted)
    return ref


def case(name, x, y, method="compare", folds=5, k=5, batches=None, error=None, ref=None):
    x, y = np.asarray(x, dtype=float), np.asarray(y, dtype=int)
    if error:
        ref = {"diagnostic": error}
    elif ref is None:
        ref = reference(x, y, method, folds, k, batches)
    fields = [method, len(x), x.shape[1], int(max(y)) + 1, folds, k, int(batches is not None)]
    for i, row in enumerate(x):
        fields.append(y[i])
        if batches is not None:
            fields.append(batches[i])
        fields.extend(row)
    return name, " ".join(map(str, fields)), ref


def cases():
    sample = ROOT / "samples/statistical_inference/classification_batches.csv"
    with sample.open(encoding="utf-8-sig", newline="") as file:
        rows = list(csv.DictReader(file))
    x = np.array([[float(r[c]) for c in ("Thickness", "Resistance", "Temperature")] for r in rows])
    _, y = np.unique([r["Outcome"] for r in rows], return_inverse=True)
    batches = np.array([int(r["Batch"][1:]) for r in rows])
    yield case("factory_batch", x, y, batches=batches)
    yield case("factory_stratified", x, y)
    yield case("factory_lda", x, y, "lda")
    for name, dataset in [("iris", load_iris), ("wine", load_wine)]:
        x, y = dataset(return_X_y=True)
        yield case(name, x, y)
        yield case(name + "_lda", x, y, "lda")
    # Leave complete batches out. A large shift in the last batch checks that
    # validation rows never contribute to the training scaler or class statistics.
    batches = np.repeat(np.arange(12), 15)
    labels = np.tile(np.arange(3), 60)
    simulation = np.random.default_rng(20261214)
    signals = simulation.normal(size=(len(labels), 4))
    signals[:, 0] += labels * 1.5
    signals[:, 1] += batches * 0.3
    signals[batches == 11, 2] += 80
    for folds in (3, 4, 6, 12):
        yield case(f"shifted_batch_{folds}", signals, labels, folds=folds, batches=batches)
    # The class-conditional distributions of feature 2 coincide. For K=1
    # either nearest level of feature 2 contains one row of each class, so
    # feature 1 decides even when squared distances round to the same double.
    labels = np.array([0, 0, 1, 1] * 2)
    batches = np.repeat([0, 1], 4)
    expected = reference(np.array([[0.], [1.], [10.], [11.]] * 2),
                         labels, "compare", 2, 1, batches)
    x = np.array([[0., 0.], [1., 2.], [10., 0.], [11., 2.]] * 2)
    x[:4, 1] += 1e10
    for i, features in enumerate((x, x[:, ::-1])):
        yield case(f"common_shift_{i}", features, labels, folds=2, k=1,
                   batches=batches, ref=expected)
    rng = np.random.default_rng(20261212)
    for i in range(18):
        c = 2 + i % 4
        n = np.arange(c) * 5 + 6 + i
        y = np.repeat(np.arange(c), n)
        p = 1 + i % 7
        x = rng.normal(size=(len(y), p)) + rng.normal(size=(c, p))[y]
        yield case(f"random_{i}", x, y, folds=2 + i % 5, k=1 + 2 * (i % 5))
        yield case(f"lda_{i}", x, y, "lda")
    # Exact translations and unit changes preserve the original observations.
    x = rng.integers(-90, 90, size=(60, 3)).astype(float)
    y = np.repeat([0, 1, 2], [25, 20, 15])
    for method in ("compare", "lda"):
        original = reference(x, y, method, 5, 5, None)
        for tag, offset, unit in [("shift", 1e15, np.ones(3)),
                                  ("mixed_units", 0., np.array([2.**-600, 1., 2.**600]))]:
            expected = dict(original)
            for key in expected:
                if key.startswith("mean"):
                    expected[key] = offset + unit[int(key[4:]) % 3]*expected[key]
            yield case(f"{tag}_{method}", offset + x*unit, y, method, ref=expected)
    # Two close classes plus a distant third. Their pooled variance is one.
    # Use exact distances, as a linear-score reference may also lose the gap.
    big = 2**34
    for direction, centers in enumerate(([big, big + 4, 0], [0, big + 4, big])):
        values = [[mean + offset] for mean in centers for offset in (-1, 0, 1)]
        labels = np.repeat(np.arange(3), 3)
        expected = {"accuracy": 1.}
        expected.update({f"prediction{i}": label for i, label in enumerate(labels)})
        expected.update({f"mean{i}": val for i, val in enumerate(centers)})
        yield case(f"close_classes_{direction}", values, labels, "lda", ref=expected)
    # The two displayed means round to 1e15, but centered means are ±1/24.
    # At the midpoint both classes tie. One representable step below it is B.
    huge = 1e15
    locations = [huge, huge, huge + .125, huge - .125, huge, huge, 0., 0., 0.]
    labels = np.repeat(np.arange(3), 3)
    expected = {"accuracy": 7/9}
    expected.update({f"prediction{i}": v for i, v in enumerate([0, 0, 0, 1, 0, 0, 2, 2, 2])})
    expected.update(mean0=huge, mean1=huge, mean2=0.)
    yield case("sub_ulp_means", np.array(locations)[:, None], labels, "lda", ref=expected)
    # Low-dimensional exact tree search, high-dimensional linear search
    # and a large-k fallback are compared to the same brute-force estimator.
    for dimensions, k in [(1, 7), (3, 5), (9, 1), (12, 13), (13, 5), (3, 101)]:
        values = rng.normal(size=(360, dimensions))
        labels = np.repeat(np.arange(3), 120)
        yield case(f"neighbor_{dimensions}_{k}", values, labels, "knn", k=k)
    yield case("leakage", np.vstack([x[:1]*1e5, x[1:]]), y, k=3)
    yield case("grouped_sizes", x, y, batches=np.arange(len(y)) % 7)
    yield case("inactive_column", np.column_stack([x, np.ones(len(y))]), y)
    yield case("nb_only", x, y, "gaussian_nb", k=0)
    yield case("knn_only", x, y, "knn", k=1)
    # Both held-out rows are equidistant from both training rows. The first
    # training row wins a distance tie and class 0 wins a tied vote.
    tie_y = np.array([0, 0, 1, 1])
    for k in (1, 2):
        tied = {"models": 1, "fold0": 0, "fold1": 1, "fold2": 0, "fold3": 1}
        metrics(tied, "knn", tie_y, np.zeros(4, dtype=int))
        yield case(f"tie_{k}", [[0, 1], [1, 0], [0, -1], [-1, 0]], tie_y,
                   "knn", folds=2, k=k, ref=tied)
    for name, args, error in [
        ("small", dict(folds=16), "cv_small_class"),
        ("zero_k", dict(k=0), "cv_neighbors"),
        ("large_k", dict(k=49), "cv_neighbors"),
        ("folds", dict(folds=1), "cv_folds"),
        ("batches", dict(batches=y), "cv_batches"),
        ("missing_class", dict(batches=y, folds=3), "cv_missing_class"),
        ("bad_method", dict(method="bogus"), "cv_method")]:
        yield case(name, x, y, error=error, **args)
    yield case("constant", x*0, y, error="cv_constant")
    yield case("one_class", x, y*0, error="cv_classes")
    yield case("collinear", np.column_stack([x[:, 0], x[:, 0]]), y, "lda", error="lda_singular")
    x[1, 1] = np.nan
    yield case("invalid", x, y, error="cv_input")
    yield case("invalid_lda", x, y, "lda", error="lda_non_finite")


def check(probe, output):
    tests = list(cases())
    inputs = "".join(data + "\n" for _, data, _ in tests)
    lines = subprocess.run([str(probe)], input=inputs, text=True, cwd=probe.parent, timeout=120,
                           check=True, stdout=subprocess.PIPE).stdout.splitlines()
    rows = []
    for (name, _, ref), line in zip(tests, lines, strict=True):
        if len(ref) != len(line.split()):
            raise ValueError(f"{name} expected {len(ref)} values, received {line[:120]}")
        for (key, expected), actual in zip(ref.items(), line.split(), strict=True):
            if isinstance(expected, str):
                passed = actual == expected
            elif isinstance(expected, (int, np.integer)):
                passed = float(actual) == expected
            elif key.startswith("mean"):
                passed = abs(float(actual)-expected) <= 2*math.ulp(expected) if name == "shift_lda" \
                    else math.isclose(float(actual), expected, rel_tol=2e-11)
            else:
                passed = math.isclose(float(actual), expected, rel_tol=0., abs_tol=2e-12)
            rows.append((name, key, actual, expected, "PASS" if passed else "FAIL"))
    if output:
        with output.open("w", newline="", encoding="utf-8-sig") as file:
            writer = csv.writer(file)
            writer.writerow(["case", "field", "actual", "reference", "status"])
            writer.writerows(rows)
    failed = [r for r in rows if r[-1] == "FAIL"]
    print(f"scikit-learn {sklearn.__version__}, NumPy {np.__version__}, {len(tests)} cases")
    print(f"{len(failed)} failures in {len(rows)} comparisons")
    for row in failed[:15]:
        print(*row)
    return int(bool(failed))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--temp-root", type=Path)
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--csv", type=Path)
    opts = parser.parse_args()
    if opts.probe:
        return check(opts.probe.resolve(), opts.csv)
    with tempfile.TemporaryDirectory(dir=opts.temp_root, prefix="datalab-ml-") as tmp:
        probe = make_probe(Path(tmp).resolve(), "classification_numeric_probe.cpp",
                           ("classification_cv", "discriminant"))
        return check(probe, opts.csv)


if __name__ == "__main__":
    raise SystemExit(main())
