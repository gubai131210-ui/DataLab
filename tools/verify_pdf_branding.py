"""Independent PDFium checks for the synthetic files from pdf_branding_test.

Set DATALAB_PDF_BRANDING_CAPTURE_DIR to a new empty directory before running
the Qt test. Python, Pillow and pypdfium2 are test dependencies only.
"""
import argparse
from contextlib import closing
from pathlib import Path
import re
import statistics

import pypdfium2 as pdfium
import pypdfium2.raw as raw


def compact(text):
    # PDFium returns U+0002 at a line-ending hyphen (FPDFText_IsHyphen).
    return re.sub(r"\s+", "", text.replace("\x02", "-"))


def page_text(page, lower=0, upper=595):
    with closing(page.get_textpage()) as text:
        return compact(text.get_text_bounded(0, lower, 842, upper))


def images(page):
    return [image.get_bounds() for image in page.get_objects(filter=[raw.FPDF_PAGEOBJ_IMAGE])]


def body_pixels(page):
    with closing(page.render(scale=1.25, crop=(0, 62, 0, 82))) as bitmap:
        return bitmap.to_pil().tobytes()


def capability_tokens():
    # Recreate the integer measurement stream without using the C++ statistics.
    state = 137
    values = []
    for _ in range(100):
        offset = -30
        for _ in range(6):
            state = (1664525 * state + 1013904223) % (2 ** 32)
            offset += (state >> 16) % 11
        values.append((20000 + offset) / 1000)
    mean = statistics.mean(values)
    mr = statistics.mean(abs(a - b) for a, b in zip(values, values[1:]))
    # Match the tabulated d2(2) in spc_constants.cpp, not the unrounded 2/sqrt(pi).
    within = mr / 1.128
    overall = statistics.stdev(values)
    nearest = min(mean - 19.965, 20.035 - mean)
    return [f"{mean:.6g}", f"{within:.6g}", f"{overall:.6g}",
            f"Cp{0.07 / (6 * within):.6g}", f"Cpk{nearest / (3 * within):.6g}",
            f"Pp{0.07 / (6 * overall):.6g}", f"Ppk{nearest / (3 * overall):.6g}"]


def check_metrics(content, template):
    tokens = capability_tokens()
    for marker in tokens:
        assert (marker in content) == (template != "customer"), (template, marker)


def check_earlier(folder, name, fingerprint, template):
    with pdfium.PdfDocument(folder / ("before-" + name)) as doc:
        original = []
        for index in range(len(doc)):
            with closing(doc[index]) as page:
                original.append(page_text(page))
        text = "".join(original)
        assert fingerprint in text, name
        check_metrics(text, template)
        print(f"Before {name}: {len(original)} pages")


def check_pair(folder, template, language, earlier):
    name = f"{template}-{language}.pdf"
    plain = folder / ("default-" + name)
    brand = folder / ("brand-" + name)
    text = []
    fingerprint = None
    with pdfium.PdfDocument(plain) as original, pdfium.PdfDocument(brand) as styled:
        assert len(original) == len(styled) > 0, name
        for i in range(len(original)):
            with closing(original[i]) as a, closing(styled[i]) as b:
                assert a.get_size() == b.get_size() == (842, 595), name
                assert page_text(a, 62, 513) == page_text(b, 62, 513), (name, i, "text")
                assert body_pixels(a) == body_pixels(b), (name, i, "pixels")
                assert not images(a), (name, i, "unexpected default images")
                logo, icon = images(b)
                assert 530 < logo[1] < logo[3] < 580 and 35 < logo[0] < logo[2] < 130
                assert 20 < icon[1] < icon[3] < 52 and 35 < icon[0] < icon[2] < 62
                assert abs((logo[2] - logo[0]) / (logo[3] - logo[1]) - 3) < 0.02
                header = page_text(b, 515, 595)
                footer = page_text(b, 0, 60)
                assert "QA-2026-007" in header, (name, i)
                assert f"report_id=report-{template}" in footer, (name, i, footer)
                assert f"locale={language}" in footer
                match = re.search(r"facts_hash=[0-9a-f]{16}", footer)
                assert match, footer
                fingerprint = fingerprint or match.group()
                assert match.group() == fingerprint and fingerprint in page_text(a, 0, 60)
                assert "PDF/A=not_validated" in footer and "PDF/UA=unsupported" in footer
                if language == "en-US":
                    assert "SampleManufacturing" in header and "Syntheticdata" in footer
                    assert f"Page{i+1}" in footer
                    assert not re.search(r"[\u4e00-\u9fff]", page_text(b)), (name, i)
                else:
                    assert "示例制造" in header and "模拟数据" in footer
                    assert f"第{i+1}页" in footer
                text.append(page_text(b, 62, 513))
    content = "".join(text)
    assert "N=100" in content and "Shaft-07.csv" in content, name
    assert "(UTC)" in text[0] and "2026-12-26T08:30:00Z" in text[0], name
    assert "Asia/Shanghai" not in text[0], name
    assert "DataLabUi" not in content and "Linguist" not in content, name
    english = language == "en-US"
    if english:
        assert "Someanalysisnotesmayappearinthesourcelanguage." in content, name
    if template == "customer":
        heading = "Statisticalconclusion" if english else "统计结论"
        assert heading in text[0] and "Cpk=1.708370" in text[0], name
        assert ("donotwriteprocesspass/fail" if english else "禁止写成过程合格判定") in text[0], name
    warning = "k=3GaussianmixtureEMdidnotconverge" if english else "k=3高斯混合EM未收敛"
    assert content.count(warning) == 1, (name, warning, content.count(warning))
    # The plotted frequency axis spans the tallest histogram curve (~27).
    # Reading its ticks also catches fractional scale labels after auto-ranging.
    histogram = next((page for page in text if "LSL19.965" in page and "USL20.035" in page
                      and "19.9719.9819.99" in page), None)
    assert histogram is not None, (name, "missing histogram specifications or ticks")
    assert "051015202530" in histogram, (name, "integer histogram ticks", histogram[-180:])
    check_metrics(content, template)
    if earlier:
        check_earlier(earlier, name, fingerprint, template)
    if template != "customer":
        assert "19.965" in content and "20.035" in content, name
        assert any("LSL19.965" in page and "USL20.035" in page for page in text), name
    return len(text), plain.stat().st_size, brand.stat().st_size


def read_body(path):
    pages = []
    with pdfium.PdfDocument(path) as doc:
        for i in range(len(doc)):
            with closing(doc[i]) as page:
                pages.append(page_text(page, 62, 513))
    return "".join(pages)


def check_one_sided_limits(folder):
    for name in ("hotelling", "mewma"):
        with pdfium.PdfDocument(folder / (name + ".pdf")) as doc:
            with closing(doc[len(doc) - 1]) as page:
                body = page_text(page, 62, 513)
                assert body.count("UCL=") == 1 and "CL" not in body.replace("UCL", ""), body
                assert "—UCL" in body, (name, "missing upper-limit legend", body)
                with closing(page.render(scale=2)) as bitmap:
                    # Of 24 valid points, only number 9 crosses the upper limit.
                    # Its red marker lies well above the horizontal limit line.
                    crop = bitmap.to_pil().convert("RGB").crop((612, 288, 642, 321))
                    red = sum(n for n, (r, g, b) in crop.getcolors(maxcolors=1000)
                              if r > 165 and g < 95 and b < 95)
                    assert red >= 28, (name, "missing upper-tail marker", red)
        print(f"{name}: upper limit only, alarm at the ninth observation")
    for name in ("singular-t2", "singular-mewma"):
        body = read_body(folder / (name + ".pdf"))
        assert "covarianceissingular" in body.lower() and "UCL" not in body, (name, body)
        print(f"{name}: diagnostic present without a computed limit")
    for name in ("warning-engineer", "warning-audit"):
        body = read_body(folder / (name + ".pdf"))
        assert "Limitmethod" in body and "ARL" in body and "UCL=" in body, (name, body)
        assert "MEWMAT²chart" in body and "—UCL" in body, (name, "missing chart or legend")
        assert not re.search(r"[\u3400-\u9fff]", body), (name, "untranslated text", body)
        print(f"{name}: English MEWMA method, upper limit and ARL warning")


def check_stress(folder):
    check_one_sided_limits(folder)
    with pdfium.PdfDocument(folder / "frequency-zoom.pdf") as doc:
        with closing(doc[len(doc) - 1]) as page:
            marks = re.findall(r"10000[0-4]", page_text(page, 62, 513))
            assert marks == [str(value) for value in range(100000, 100005)], marks
        print("Frequency zoom: distinct ticks at 100000 through 100004")
    with pdfium.PdfDocument(folder / "subgroup.pdf") as doc:
        with closing(doc[len(doc) - 1]) as page:
            # The lowest y label may reach the horizontal tick band. Keep it
            # left of the sample, then check the actual x positions as well.
            with closing(page.get_textpage()) as text:
                ticks = compact(text.get_text_bounded(110, 130, 696, 143))
                assert ticks == "12345", ("Expected five subgroup positions", ticks)
                for number, x in enumerate((114, 258, 402, 546, 690), 1):
                    label = text.get_text_bounded(x - 4, 130, x + 4, 143)
                    assert compact(label) == str(number), (number, x, label)
        print("Control chart: five subgroup ticks for 25 observations")
    with pdfium.PdfDocument(folder / "right-first-only.pdf") as doc:
        count = len(doc)
        assert count > 8
        rows = []
        for i in range(count):
            with closing(doc[i]) as page:
                marks = images(page)
                if i == 0:
                    assert len(marks) == 2 and marks[0][0] > 700
                else:
                    assert not marks, i
                content = page_text(page, 62, 513)
                ids = re.findall(r"Batch-(\d{4})", content)
                assert ids and "BatchID" in content, (i, content[:50])
                assert ("Table-end-marker" in content) == (i == count - 1)
                rows.extend(map(int, ids))
        assert rows == list(range(1001, 1290)), rows[:5]
        print(f"Repeated header and ordered rows: {count} pages, {len(rows)} rows")
    with pdfium.PdfDocument(folder / "long-field.pdf") as doc:
        body = []
        for i in range(len(doc)):
            with closing(doc[i]) as page:
                head = page_text(page, 515, 595)
                foot = page_text(page, 0, 60)
                assert "轴" * 48 in head and "工" * 42 in head and "M" * 22 in head
                assert "W" * 64 in foot
                body.append(page_text(page, 62, 513))
        assert "source-start-" + "M" * 9000 + "-source-end" in "".join(body)
        print(f"Long source and maximum fields: {len(doc)} pages")


def check_model_reports(folder):
    """Read the additional regression and OC files from report_export_phase2_test."""
    pages = 0
    fingerprints = set()
    for template in ("customer", "engineer", "audit"):
        lengths = set()
        for lang in ("zh-CN", "en-US"):
            path = folder / f"DataLab-{template}-{lang}.pdf"
            with pdfium.PdfDocument(path) as doc:
                lengths.add(len(doc))
                pages += len(doc)
                body = []
                for index in range(len(doc)):
                    with closing(doc[index]) as page:
                        assert page.get_size() == (842, 595), path.name
                        text = page_text(page, 62, 513)
                        assert text and "DataLabUi" not in text, (path.name, index)
                        if lang == "en-US":
                            assert not re.search(r"[\u4e00-\u9fff]", text), (path.name, index)
                        body.append(text)
                        foot = page_text(page, 0, 60)
                        number = f"Page{index+1}" if lang == "en-US" else f"第{index+1}页"
                        assert number in foot and f"locale={lang}" in foot, (path.name, index)
                        match = re.search(r"facts_hash=[0-9a-f]{16}", foot)
                        assert match, (path.name, index)
                        fingerprints.add(match.group())
                content = "".join(body)
                assert "0.8405" in content and "OC" in content, path.name
                if template != "customer":
                    assert "0.840598429" in content and "ARL" in content, path.name
        assert len(lengths) == 1, (template, lengths)
    assert len(fingerprints) == 1, fingerprints
    print(f"Regression and OC: 6 reports, {pages} pages, {fingerprints.pop()}")


def main():
    if not __debug__:
        raise RuntimeError("Use Python without -O to enable test assertions.")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--before", type=Path, help="optional 6 legacy before-*.pdf outputs")
    parser.add_argument("--models", type=Path, help="optional DATALAB_PDF_CAPTURE directory")
    args = parser.parse_args()
    for template in ("customer", "engineer", "audit"):
        for language in ("zh-CN", "en-US"):
            stats = check_pair(args.folder, template, language, args.before)
            print(f"{template} {language}: {stats[0]} pages, {stats[1]} / {stats[2]} bytes")
    check_stress(args.folder)
    if args.models:
        check_model_reports(args.models)


if __name__ == "__main__":
    main()
