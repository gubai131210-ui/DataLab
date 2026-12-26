#pragma once

#include "domain/report_types.h"
#include "infrastructure/pdf_report_style.h"

#include <QString>

#include <functional>

namespace datalab::infrastructure {

struct ReportExportResult {
    bool ok = false;
    QString pdf_path;
    QString audit_json_path;
    QString manifest_path;
    domain::ReportExportManifest manifest;
    QString error_message;
};

// Optional veraPDF CLI probe. Reads DATALAB_VERAPDF (path to veraPDF launcher).
// Does not invent validated_pass; caller merges via application honesty rules.
domain::ExternalPdfaValidatorResult run_optional_verapdf(const QString& pdf_path);

// Optional PAC / PDF/UA CLI probe. Reads DATALAB_PAC.
// Even when exit_code==0, QPainter pipeline must keep pdfua_status=unsupported
// (no tagged-PDF). Caller merges via merge_optional_pac_result.
domain::ExternalPdfaValidatorResult run_optional_pac(const QString& pdf_path);

// Stage the three files in a private sibling directory and restore the old
// files on replacement failures. This is not a crash-atomic filesystem transaction.
// after_pdf may mutate the manifest after the temp PDF exists (e.g. optional veraPDF).
// If recovery itself fails, error_message includes the retained backup directory.
ReportExportResult export_report_package(
    const QString& pdf_path,
    const domain::ReportDocument& document,
    domain::ReportExportManifest manifest,
    const std::function<void(domain::ReportExportManifest&, const QString& temp_pdf)>&
        after_pdf = {},
    const PdfReportStyle& style = {});

}  // namespace datalab::infrastructure
