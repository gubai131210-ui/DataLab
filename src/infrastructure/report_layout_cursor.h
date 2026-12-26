#pragma once

#include <QFont>
#include <QPaintDevice>
#include <QRectF>
#include <QString>
#include <QTextOption>

class ReportLayoutCursor final {
public:
    ReportLayoutCursor(const QRectF& page_rect, double line_spacing);

    static QTextOption text_options(Qt::Alignment alignment = Qt::AlignLeft);
    static double wrapped_height(const QString& text, const QFont& font,
                                 const QPaintDevice* device, double width);
    double measure_text(const QString& text, const QFont& font,
                        const QPaintDevice* device = nullptr, double indent = 0.0) const;
    void advance(double height);
    bool needs_page_break(double height) const;
    void new_page();

    double x() const;
    double y() const;
    int page_number() const;

private:
    QRectF page_rect_;
    double line_spacing_ = 0.0;
    double y_ = 0.0;
    int page_number_ = 1;
};
