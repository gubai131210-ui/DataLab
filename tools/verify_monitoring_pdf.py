"""Read back PDFs produced by monitoring_interaction_test using PDFium.

The checks use the program's deterministic samples plus the qcc and Nile
fixtures. This tool never rewrites the PDFs. The optional render directory
receives PNGs for a visual inspection of the same pages.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re

import numpy as np
import pypdfium2 as pdfium


T2 = {"historical": ("44/44", "10.96414255"), "boiler": ("0/7", "72.59163918"),
      "filtered": ("43/43", "11.01609596"), "example-t2": ("4/20", "11.67188165"),
      "historical_t2-stress": ("100/100000", "9.270064236", "2001")}
PELT = {"changes": ("40→41", "62→63"), "flat": (), "quantized": ("31→32",), "nile": ("28→29",),
        "interval": ("40→41", "62→63", "14–80"), "example-pelt": ("40→41",),
        "mean_shift_pelt-stress": ("125000→125001",)}
FAILURES = {"gap": ("第13行，测量值缺失或无效", "Row13.Ameasurementismissingorinvalid"),
            "singular": ("历史变量共线或近似共线", "Thehistoricalcolumnsaresingularornearlycollinear")}
BOILER = (24.6972227888, 16.6165368883, 53.8728734722, 15.5776245645,
          36.3339392736, 38.141848, 22.7895962255)


def compact(text):
    return "".join(text.split())


def read_page(page, target):
    text_page = page.get_textpage()
    try:
        text = compact(text_page.get_text_bounded())
        width, height = page.get_size()
        body = compact(text_page.get_text_bounded(18, 61, width - 18, height - 82))
        assert body, "Page contains headers and footers only"
        assert "\ufffd" not in text and "\x00" not in text, "Invalid or missing text"
    finally:
        text_page.close()
    bitmap = page.render(scale=1.5)
    try:
        image = bitmap.to_pil().convert("RGB")
        if target:
            image.save(target)
        # Exclude the frame, logotype and footer. The observed curve and the
        # orange fitted line / red UCL should leave a visible trace on paper.
        pixels = np.asarray(image)[120:-85, 50:-50].astype(np.int16)
        red, green, blue = pixels.transpose(2, 0, 1)
        observations = (blue > 135) & (blue - red > 65)
        accent = (red > 165) & (red - blue > 95) & (red - green > 65)
        return text, int(observations.sum()), int(accent.sum())
    finally:
        bitmap.close()


def read_pdf(path, render):
    pdf = pdfium.PdfDocument(path)
    pages = []
    try:
        for idx in range(len(pdf)):
            page = pdf[idx]
            try:
                target = render / f"{path.stem}-{idx+1}.png" if render else None
                pages.append(read_page(page, target))
            finally:
                page.close()
    finally:
        pdf.close()
    assert pages, "No pages"
    return pages


def verify_history(text, name, english, details):
    assert "LCL" not in text and "控制下限" not in text
    assert all(term in text for term in T2[name]), "Alarm count or UCL"
    assert ("nominalfalsealarmprobabilityisαperpoint" if english else "α为单点名义误报概率") in text
    batch_risk = "atleastonefalsealarmisusuallyhigherperbatch" if english else "整批至少一次误报的概率通常更高"
    assert batch_risk in text, "Batch risk"
    if name == "filtered":
        assert "displayomitsboth" not in text
        assert ("Hiddenrowsremaineligible" if english else "隐藏行仍按相同规则") in text
        assert text.count("Thehistoricalcutoffdidnotmove." if english else "历史截止行保持不变") == 1
    if not details:
        return
    assert "F(1-α,p,m-p)" in text
    assert ("SignedT²contribution" if english else "T²有符号贡献") in text
    if name == "boiler":
        for row, score in enumerate(BOILER, 19):
            assert f"{row}{score:.10g}72.59163918" in text, (row, score)
        assert "67.9731192884" in text and "-17.9344503508" in text
    if name == "historical":
        assert "Line07/2026-12" in text
    if name == "example-t2":
        for row, score in ((38, "21.75946132"), (45, "13.27868965"), (47, "15.62279892"), (48, "16.93055636")):
            assert f"{row}{score}11.67188165" in text, row
    if name == "historical_t2-stress":
        assert re.search(r"tablepreviewtruncatedby99\d{3}rows|表格预览已截断99\d{3}行", text)
        assert ("Partialdetailinworksheetorder" if english else "明细只显示部分行") in text
        assert "20012399.6542979.270064236" in text, "First alarm is absent from preview"


def verify_shifts(text, name, english, details):
    assert all(term in text for term in PELT[name])
    risk = "positiveautocorrelationcancauseextrasplits" if english else "正自相关可能导致过多分段"
    assert risk in text, "Serial correlation"
    if name == "flat":
        assert ("Nomeanchangedetected" if english else "当前设置下未检出均值变点") in text
        assert "→" not in text
    if name == "quantized":
        assert text.count("Themedianabsoluteincrementiszero" if english else "相邻绝对差的中位数为零") == 1
    if not details:
        return
    assert "J=ΣSSE+β×K" in text
    if name == "nile":
        assert "28291097.75849.972222222-247.77777781899" in text
        assert "122484.277843" in text
    if name == "changes":
        assert "B-141" in text and "B-163" in text
    if name == "mean_shift_pelt-stress":
        assert "12500012500101010" in text
    if name == "interval":
        assert ("Worksheetrowsanalyzed14–80" if english else "实际分析的工作表行号14–80") in text


def verify_file(path, name, language, profile, render):
    pages = read_pdf(path, render)
    english = language == "en-US"
    text = "".join(page[0] for page in pages)
    if english:
        translated = text
        if name.startswith("example-"):
            fields = path.with_name(name + "-columns.txt").read_text(encoding="utf-8").splitlines()
            for field in sorted(fields, key=len, reverse=True):
                translated = translated.replace(compact(field), "")
        assert not re.search(r"[\u3400-\u9fff]", translated), "Unexpected Han characters in English fixture"
    hashes = set(re.findall("facts_hash=([0-9a-f]{16})", text))
    assert len(hashes) == 1, "Missing or inconsistent facts hash"
    assert "MissingRowId" not in text and "缺少RowId" not in text
    history = name in T2 or name == "singular"
    title = ("HistoricalT²monitoring" if english else "历史基准监控T²") if history else (
        "Meanshiftdetection" if english else "均值变点检测")
    assert title in pages[0][0], "Missing method title"
    if name in FAILURES:
        assert text.count(FAILURES[name][int(english)]) == 1, "Failure reason must occur exactly once"
        assert all(term not in text for term in ("Nomeanchangedetected", "未检出均值变点",
                   "本批没有上限报警", "Noupper-limitalarm", "PeakT²", "最大T²", "J=ΣSSE"))
        return len(pages), hashes.pop()
    chart = ("Fixed-baselineT²chart" if english else "固定基准T²监控图") if history else (
        "Observationsandsegmentmeans" if english else "观测值与分段均值")
    figures = [(blue, accent) for raw, blue, accent in pages if chart in raw]
    assert len(figures) == 1, "Expected a single chart"
    blue, accent = figures[0]
    # A constant sequence or an exact step can be fully covered by its fitted line.
    assert (blue > 150 or name in {"flat", "mean_shift_pelt-stress"}) and accent > 180, (
        "Missing trace", blue, accent)
    assert ("Worksheetrow" if english else "工作表行号") in text
    verify = verify_history if history else verify_shifts
    verify(text, name, english, profile != "customer")
    return len(pages), hashes.pop()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--render", type=Path)
    parser.add_argument("--stress", action="store_true", help="Check only the two capacity fixtures")
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError("Enable Python assertions")
    if args.render:
        args.render.mkdir(exist_ok=True, parents=True)
    total = reports = 0
    failures = []
    for name in (*T2, *PELT, *FAILURES):
        if name.endswith("-stress") != args.stress:
            continue
        ids = set()
        for profile in ("customer", "engineer", "audit"):
            for language in ("zh-CN", "en-US"):
                path = args.folder / f"{name}-{profile}-{language}.pdf"
                try:
                    count, key = verify_file(path, name, language, profile, args.render)
                    ids.add(key)
                    total += count
                    reports += 1
                except Exception as error:
                    failures.append(f"{path.name} {error!r}")
        if len(ids) > 1:
            failures.append(f"{name} facts differ by profile or language")
    print(json.dumps({"verified_reports": reports, "pages": total, "failures": failures}, indent=2))
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
