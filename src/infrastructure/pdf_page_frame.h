#pragma once

#include "domain/report_types.h"
#include "infrastructure/pdf_report_style.h"

#include <QRectF>
#include <QStringList>

class QPainter;

namespace datalab::infrastructure {

class PdfTextFile;

// Fixed reserves keep changes to branding independent of body pagination.
// Keep labels only, so the preview does not retain the analysis or its data.
class PdfPageFrame final {
public:
    static QSize page_size();
    static QRectF body_rect();
    static PdfPageFrame for_document(const domain::ReportDocument& document);

    const QStringList& families() const { return families_; }
    QString title(const PdfReportStyle& style) const;
    void paint(QPainter& painter, const PdfReportStyle& style, int page,
               PdfTextFile* output = nullptr) const;

private:
    QStringList families_;
    QString title_;
    QString role_;
    QString footer_;
    QString page_label_;
    QString trace_;
};

}  // namespace datalab::infrastructure
