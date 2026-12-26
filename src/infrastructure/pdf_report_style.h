#pragma once

#include <QColor>
#include <QImage>
#include <QString>

namespace datalab::infrastructure {

// The export owns these pixels. No file handles, source paths or global settings
// are needed when the operator reopens a style on another machine.
struct PdfReportStyle {
    static constexpr int kOrganizationLength = 42;
    static constexpr int kTitleLength = 48;
    static constexpr int kReferenceLength = 22;
    static constexpr int kFooterLength = 64;

    QString organization;
    QString title;
    QString reference;
    QString footer;
    QColor accent{0x15, 0x65, 0x88};
    QImage logo;
    QImage icon;
    bool logo_on_right = false;
    bool first_page_only = false;
};

enum class PdfImageRole { logo, icon };

bool load_pdf_image(const QString& path, PdfImageRole role, QImage& image, QString* error);
bool save_pdf_style(const QString& path, const PdfReportStyle& style, QString* error);
bool load_pdf_style(const QString& path, PdfReportStyle& style, QString* error);
bool validate_pdf_style(const PdfReportStyle& style, QString* error);

}  // namespace datalab::infrastructure
