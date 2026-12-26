#pragma once

#include "domain/quality_types.h"
#include "domain/report_types.h"

#include "infrastructure/pdf_page_frame.h"

#include <QString>
#include <QVector>

#include <vector>

namespace datalab::infrastructure {

struct PdfReportPreview {
    static constexpr int kPageLimit = 8;
    PdfPageFrame frame;
    QVector<QImage> bodies;
    bool more = false;
    QString error;

    QImage page_image(int index, const PdfReportStyle& style) const;
};

class PdfReportWriter final {
public:
    // Legacy path: engineer-like dump of raw OutputPages (no profile filtering).
    static bool write(
        const QString& file_path,
        const domain::DataTable& table,
        const std::vector<domain::OutputPage>& pages,
        QString* error_message = nullptr);

    // Phase 1 profile-aware export. Does not recompute Facts.
    static bool write_document(
        const QString& file_path,
        const domain::ReportDocument& document,
        QString* error_message = nullptr,
        const PdfReportStyle& style = {});

    static PdfReportPreview preview(const domain::ReportDocument& document);
};

}  // namespace datalab::infrastructure
