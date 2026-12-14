"""Cross-check the DataLab C++ domain with public data, statsmodels and scikit-learn."""
import argparse
import csv
import hashlib
import io
import math
import os
import re
import shutil
import tempfile
import subprocess
import zipfile
from collections import Counter
from pathlib import Path
from urllib.request import Request, urlopen

for key in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ[key] = "1"

import numpy as np
import sklearn
import statsmodels.api as sm
from scipy import stats
from sklearn.datasets import load_breast_cancer, load_wine
from sklearn.metrics import accuracy_score, balanced_accuracy_score, f1_score
from sklearn.neighbors import KNeighborsClassifier
from sklearn.preprocessing import StandardScaler

from verify_classification_numeric import folds_for
from verify_quality_numeric import ROOT

NIST = "https://www.itl.nist.gov/div898/strd/lls/data/LINKS/DATA/"
UCI = "https://archive.ics.uci.edu/static/public/"
SOURCES = {
    "Longley.dat": (NIST + "Longley.dat", "fc4b0c824f8f0b834eb8e7d1c4c7e0b3cebdd7987bcb085e8f5e1007582480ea"),
    "Pontius.dat": (NIST + "Pontius.dat", "de60baa5dc66fd804f9316f895bc5aa2b8f791c09d1ecc1ec39f8b199b8c15c7"),
    "airfoil.zip": (UCI + "291/airfoil+self+noise.zip",
                    "5c7767ba53ad827d3f48ba1eb9434117f4892df8f10bc4c99e118a9e8a7ae07c"),
    "har.zip": (UCI + "240/human+activity+recognition+using+smartphones.zip",
                "c00b803081a5c797cd5e4b83700a9810b38d53d9d84e01917e090e1fdbc81031"),
}


def datasets(folder, download, regress_only):
    folder.mkdir(parents=True, exist_ok=True)
    for name, (url, digest) in SOURCES.items():
        if regress_only and name == "har.zip":
            continue
        path = folder / name
        if path.exists():
            data = path.read_bytes()
        elif download:
            request = Request(url, headers={"User-Agent": "DataLab-Validation/1.0 (+https://github.com/gubai131210-ui/DataLab)"})
            with urlopen(request, timeout=120) as stream:
                data = stream.read()
        else:
            raise SystemExit(f"Missing {path}. Supply --download.")
        if hashlib.sha256(data).hexdigest() != digest:
            raise SystemExit(f"Unexpected SHA-256 for {path}. Check the source before using it.")
        if not path.exists():
            path.write_bytes(data)


def build_probe(path):
    units = ("descriptive_statistics", "normal_distribution", "hypothesis_tests",
             "normality_test", "normal_probability", "variance_tests", "anderson_darling",
             "special_functions", "regression", "classification_cv")
    path.parent.mkdir(parents=True, exist_ok=True)
    if os.name == "nt" and not str(path).isascii():
        raise SystemExit("Use an ASCII directory for the temporary MinGW build.")
    # Keep the compiler, object files and generated executable out of the project.
    with tempfile.TemporaryDirectory(prefix="datalab-qr-", dir=path.parent) as tmp:
        folder = Path(tmp)
        shutil.copytree(ROOT / "src/domain", folder / "src/domain")
        shutil.copyfile(ROOT / "tests/numeric/generalization_probe.cpp", folder / "probe.cpp")
        sources = ["src/domain/quality_diagnostics.cpp",
                   *(f"src/domain/statistics/{u}.cpp" for u in units)]
        subprocess.run(["g++", "-std=c++17", "-O2", "-finput-charset=UTF-8", "-fexec-charset=UTF-8",
                        "-Isrc", "probe.cpp", *sources, "-o", "probe.exe"], cwd=folder, check=True,
                       env=dict(os.environ, TEMP=tmp, TMP=tmp, TMPDIR=tmp))
        shutil.copy2(folder / "probe.exe", path)


def cases(folder):
    for name in ("Longley", "Pontius"):
        text = (folder / (name + ".dat")).read_text("ascii")
        data = np.loadtxt(io.StringIO(text.split("Data:")[-1]), skiprows=1)
        x = data[:, 1:]
        if name == "Pontius":
            x = np.column_stack((x, x*x))
        certified = np.array([(float(b), float(se)) for b, se in re.findall(
            r"^\s*B\d+\s+(\S+)\s+(\S+)", text, flags=re.MULTILINE)])
        assert certified.shape == (x.shape[1] + 1, 2)
        yield name, x, data[:, 0], certified
        if name == "Longley":
            yield "Longley.reversed", x[:, ::-1], data[:, 0], None
            scale = 2. ** np.array([300, -200, 150, 30, -100, -320])
            yield "Longley.units", x * scale, data[:, 0], certified / np.r_[1., scale][:, None]
    with zipfile.ZipFile(folder / "airfoil.zip") as z:
        data = np.loadtxt(io.BytesIO(z.read("airfoil_self_noise.dat")))
    yield "Airfoil", data[:, :-1], data[:, -1], None
    rng = np.random.default_rng(20261214)
    for p in (2, 4, 8, 16):
        x = rng.normal(size=(240, p))
        y = x @ rng.normal(size=p) + rng.normal(size=len(x))
        yield f"random.{p}", x, y, None
    a, b, c, d = rng.normal(size=(4, 192))
    for exponent in (4, 10, 18):
        x = np.column_stack((a, a + b * 2.**-exponent, c))
        yield f"near.{exponent}", x, a + b + c + d, None
    # A dependence on two preceding columns cannot be found by pairwise equality.
    yield "dependent", np.column_stack((a, b, a - 2*b)), d, False
    yield "constant", np.column_stack((a, b, np.full(len(b), 3.))), d, False


def regression_reference(x, y, certified, baseline):
    if certified is False:
        return {"count": 0}
    n, p = x.shape
    # Fit a well-scaled design, then map covariance and estimates back to input units.
    center, scale = x.mean(axis=0), x.std(axis=0)
    z = (x - center) / scale
    design = sm.add_constant(z)
    model = sm.OLS(y, design).fit()
    hat = model.get_influence().hat_matrix_diag
    transform = np.diag(np.r_[1., 1./scale])
    transform[0, 1:] = -center/scale
    params = transform @ model.params
    # The SVD factor is more stable than T @ cov @ T.T for an intercept
    # translated back from a nearly collinear design (checked at 80 digits).
    se = np.linalg.norm(transform @ model.model.pinv_wexog, axis=1) * np.sqrt(model.mse_resid)
    t = params / se
    pvalues = 2 * stats.t.sf(np.abs(t), model.df_resid)
    width = stats.t.isf(.025, model.df_resid) * se
    ref = dict(count=p+1, r2=model.rsquared, adjusted=model.rsquared_adj,
               sigma=np.sqrt(model.mse_resid), press=np.sum((model.resid/(1-hat))**2),
               f=model.fvalue, p=model.f_pvalue)
    if not baseline:
        ref["condition"] = np.linalg.cond(z)
    for j in range(p+1):
        b, sd = certified[j] if certified is not None else (params[j], se[j])
        ref.update({f"beta.{j}": b, f"se.{j}": sd, f"t.{j}": t[j],
                    f"p.{j}": pvalues[j], f"lo.{j}": params[j]-width[j], f"hi.{j}": params[j]+width[j]})
    prev = np.sum((y-y.mean())**2)
    for j in range(1, p+1):
        reduced = np.delete(design, j, axis=1)
        # SST/SSE avoids 1-R² cancellation at very large VIF.
        aux = sm.OLS(design[:, j], reduced).fit()
        seq = sm.OLS(y, design[:, :j+1]).fit().ssr
        ref.update({f"vif.{j}": aux.centered_tss / aux.ssr, f"seq.{j}": prev-seq,
                    f"adj.{j}": sm.OLS(y, reduced).fit().ssr-model.ssr})
        prev = seq
    for i in range(n):
        ref.update({f"fit.{i}": model.fittedvalues[i], f"resid.{i}": model.resid[i],
                    f"hat.{i}": hat[i]})
    return ref


def cv_data(folder):
    for name, loader in (("wine", load_wine), ("wdbc", load_breast_cancer)):
        x, y = loader(return_X_y=True)
        yield name, x, y, None
    with zipfile.ZipFile(folder / "har.zip") as outer:
        data = io.BytesIO(outer.read("UCI HAR Dataset.zip"))
    with zipfile.ZipFile(data) as z:
        def read(column, **kwargs):
            return np.concatenate([
                np.loadtxt(io.BytesIO(z.read(f"UCI HAR Dataset/{part}/{column}_{part}.txt")),
                           **kwargs) for part in ("train", "test")
            ])
        # Predeclared subset: 3-axis mean and SD of body and gravity acceleration.
        x = read("X", usecols=(*range(6), *range(40, 46)))
        y = read("y", dtype=int) - 1
        subjects = read("subject", dtype=int)
    assert len(np.unique(subjects)) == 30 and len(x) == 10299
    yield "HAR.subjects", x, y, subjects
    # Deliberately mix subjects to measure the effect of evaluating new rows
    # versus evaluating completely unseen subjects. Do not tune across these runs.
    order = np.random.default_rng(20261214).permutation(len(y))
    yield "HAR.mixed", x[order], y[order], None


def neighbors(x, y, train, test, k):
    scaler = StandardScaler().fit(x[train])
    model = KNeighborsClassifier(n_neighbors=k, algorithm="kd_tree").fit(
        scaler.transform(x[train]), y[train])
    return model.kneighbors(scaler.transform(x[test]), return_distance=False)


def cv_reference(x, y, groups, automatic):
    fold = folds_for(y, groups, 5)
    prediction = np.empty_like(y)
    choices = {}
    for f in range(5):
        train, test = np.flatnonzero(fold != f), np.flatnonzero(fold == f)
        k = 5
        if automatic:
            inner = folds_for(y[train], None if groups is None else groups[train], 3)
            grid = (1, 3, 5, 9, 15, 25)
            preds = {k: np.empty_like(y[train]) for k in grid}
            for j in range(3):
                a, b = train[inner != j], train[inner == j]
                if groups is not None:
                    assert not np.intersect1d(groups[a], groups[b]).size
                labels = y[a][neighbors(x, y, a, b, max(grid))]
                for candidate in grid:
                    votes = np.stack([(labels[:, :candidate] == c).sum(axis=1)
                                      for c in range(y.max()+1)], axis=1)
                    preds[candidate][inner == j] = votes.argmax(axis=1)
            scores = {k: balanced_accuracy_score(y[train], pred) for k, pred in preds.items()}
            k = min(k for k in grid if scores[k] >= max(scores.values()) - 1e-14)
            choices[f"k.{f}"] = k
        if groups is not None:
            assert not np.intersect1d(groups[train], groups[test]).size
        scaler = StandardScaler().fit(x[train])
        model = KNeighborsClassifier(n_neighbors=k, algorithm="kd_tree")
        prediction[test] = model.fit(scaler.transform(x[train]), y[train]).predict(
            scaler.transform(x[test]))
    ref = dict(accuracy=accuracy_score(y, prediction), balanced=balanced_accuracy_score(y, prediction),
               macro_f1=f1_score(y, prediction, average="macro"), **choices)
    ref.update({f"fold.{i}": k for i, k in enumerate(fold)})
    ref.update({f"prediction.{i}": v for i, v in enumerate(prediction)})
    return ref


def high_precision_intercept(x, y):
    import mpmath as mp

    with mp.workdps(80):
        design = mp.matrix(np.column_stack((np.ones(len(x)), x)).tolist())
        target = mp.matrix(y.tolist())
        inverse = (design.T * design)**-1
        beta = inverse * design.T * target
        residual = target - design * beta
        df = len(x) - design.cols
        se = mp.sqrt((residual.T * residual)[0] / df * inverse[0, 0])

        def two_sided(t):
            return mp.betainc(mp.mpf(df)/2, mp.mpf("0.5"), 0, df/(df+t*t), regularized=True)

        critical = mp.findroot(lambda t: two_sided(t) - mp.mpf("0.05"), 2)
        return {"beta.0": float(beta[0]), "se.0": float(se),
                "p.0": float(two_sided(beta[0]/se)), "hi.0": float(beta[0] + critical*se)}


def compare(exe, folder, output, regress_only, baseline, high_precision):
    rows = []

    def run(kind, name, data, header, expected):
        payload = header + "\n" + "\n".join(" ".join(map(str, row)) for row in data) + "\n"
        result = subprocess.run([str(exe)], input=payload, text=True, capture_output=True,
                                timeout=240, check=True)
        answer = result.stdout.split()
        if len(answer) != len(expected):
            raise RuntimeError(f"{name}: {len(answer)} values, expected {len(expected)}. {answer[:5]}")
        for (field, ref), actual in zip(expected.items(), map(float, answer), strict=True):
            if kind == "cv":
                ok = actual == ref if "." in field else math.isclose(actual, ref, abs_tol=2e-12, rel_tol=0)
            else:
                # Preserve relative sensitivity for very small coefficients in changed units.
                absolute = 0 if field.startswith(("beta.", "se.", "lo.", "hi.")) else 2e-9
                ok = math.isclose(actual, ref, abs_tol=absolute, rel_tol=2e-8)
            rows.append((kind, name, field, actual, ref, "PASS" if ok else "FAIL"))
        return dict(zip(expected, map(float, answer), strict=True))

    for name, x, y, certified in cases(folder):
        expected = regression_reference(x, y, certified, baseline)
        actual = run("reg", name, np.column_stack((y, x)), f"reg {len(x)} {x.shape[1]}", expected)
        if high_precision and name == "near.18":
            for field, ref in high_precision_intercept(x, y).items():
                ok = math.isclose(actual[field], ref, abs_tol=1e-10, rel_tol=0.)
                rows.append(("mpmath", name, field, actual[field], ref, "PASS" if ok else "FAIL"))

    if not regress_only:
        for name, x, y, groups in cv_data(folder):
            # Preserve integer labels in the stream consumed by C++.
            data = [((y[i],) if groups is None else (y[i], groups[i])) + tuple(row)
                    for i, row in enumerate(x)]
            for method in ("knn", "knn_auto"):
                header = f"cv {len(y)} {x.shape[1]} {method} 5 5 {int(groups is not None)}"
                ref = cv_reference(x, y, groups, method == "knn_auto")
                run("cv", name + "." + method, data, header, ref)
                print(name, method, "accuracy", ref["accuracy"], "balanced", ref["balanced"],
                      [v for key, v in ref.items() if key.startswith("k.")], flush=True)
    with output.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(("kind", "sample", "field", "actual", "reference", "status"))
        writer.writerows(rows)
    failures = [r for r in rows if r[-1] == "FAIL"]
    print("Fields", Counter(r[0] for r in rows))
    print("Failures", Counter(r[1] for r in failures))
    print(f"{len(failures)} failures in {len(rows)} comparisons")
    for row in failures[:12]:
        print(*row)
    return int(bool(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    probes = parser.add_mutually_exclusive_group(required=True)
    probes.add_argument("--probe", type=Path)
    probes.add_argument("--build-probe", type=Path, help="Build a new executable outside the tree")
    parser.add_argument("--data-dir", type=Path, required=True)
    parser.add_argument("--csv", type=Path, required=True)
    parser.add_argument("--download", action="store_true")
    parser.add_argument("--regression-only", action="store_true")
    parser.add_argument("--mpmath", action="store_true", help="Also check an extreme VIF case at 80 digits")
    parser.add_argument("--baseline", action="store_true", help="Precompiled pre-change probe only")
    args = parser.parse_args()
    if args.baseline and not args.probe:
        parser.error("--baseline requires --probe built with DATALAB_BASELINE_PROBE")
    regress_only = args.regression_only or args.baseline
    datasets(args.data_dir, args.download, regress_only)
    path = (args.probe or args.build_probe).resolve()
    if args.build_probe:
        if path.exists():
            raise FileExistsError("Use --probe to reuse an existing executable")
        build_probe(path)
    print("statsmodels", sm.__version__, "scikit-learn", sklearn.__version__, "NumPy", np.__version__)
    return compare(path, args.data_dir, args.csv, regress_only, args.baseline, args.mpmath)


if __name__ == "__main__":
    raise SystemExit(main())
