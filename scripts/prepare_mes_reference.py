"""Prepare the public MES comparison sources in a new directory (Python 3.12+)."""

import argparse
import io
from pathlib import Path
import shutil
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[1]
REVISION = "46f7a8358cca66d5b49891b0a572f0137d6fd484"


def extract_sources(destination):
    # A pinned Git archive keeps untracked workstation files out of the reference.
    archive = subprocess.check_output(
        ["git", "archive", "--format=tar", REVISION, "Mes_For_Q", "src/domain", "src/application/mes"],
        cwd=ROOT,
    )
    with tarfile.open(fileobj=io.BytesIO(archive)) as source:
        if any(m.name.endswith("/mes_local_config.h") or not (m.isfile() or m.isdir()) for m in source):
            raise ValueError("Unexpected workstation configuration or non-regular archive member")
        destination.mkdir(parents=True, exist_ok=False)
        source.extractall(destination, filter="data")


def adapt_probe(text):
    # Only the harness changes. Include materializing the old XLSX vector in the timer.
    edits = [
        ("#include <QCoreApplication>", "#include <QCoreApplication>\n#include <QGuiApplication>"),
        ("struct Options {", """bool is_failed_batch_row(const BatchRow& row) {
    return row.filled && (row.values.size() < 2 || row.values.at(row.values.size() - 2) != QStringLiteral("成功"));
}
struct Options {"""),
        ("const bool saved = XlsxExporter::write_rows(path, headers, rows, source, &error);",
         """QVector<XlsxRow> values;
    values.reserve(rows);
    for (int i = 0; i < rows; ++i)
        values.append(source(i));
    const bool saved = XlsxExporter::write(path, headers, values, &error);"""),
        ("QCoreApplication app(argc, argv);", """if (argc == 4 && QByteArray(argv[1]) == "xlsx") {
        QGuiApplication gui(argc, argv);
        return export_benchmark(gui.arguments()[2], gui.arguments()[3].toInt());
    }
    QCoreApplication app(argc, argv);"""),
    ]
    for marker, replacement in edits:
        if text.count(marker) != 1:
            raise ValueError(f"Benchmark interface changed near {marker!r}")
        text = text.replace(marker, replacement)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="New source tree outside the current checkout")
    destination = parser.parse_args().destination.resolve()
    if destination == ROOT or ROOT in destination.parents:
        parser.error("Choose a new directory outside the checkout")
    if destination.exists():
        parser.error("Destination already exists")
    probe = Path("Mes_For_Q/tests/mes_benchmark.cpp")
    text = adapt_probe((ROOT / probe).read_text(encoding="utf-8"))
    extract_sources(destination)
    for name in ("Mes_For_Q/tests/mock_mes_server.h", "src/application/mes/mes_table_adapter.h"):
        shutil.copyfile(ROOT / name, destination / name)
    (destination / probe).write_text(text, encoding="utf-8")
    with (destination / "Mes_For_Q/CMakeLists.txt").open("a", encoding="utf-8") as cmake:
        cmake.write("""
add_executable(Mes_For_Q_Benchmark EXCLUDE_FROM_ALL tests/mes_benchmark.cpp)
target_link_libraries(Mes_For_Q_Benchmark PRIVATE mes_core)
if(WIN32)
    target_link_libraries(Mes_For_Q_Benchmark PRIVATE psapi)
endif()
""")
    print(f"Reference {REVISION} prepared at {destination}")


if __name__ == "__main__":
    main()
