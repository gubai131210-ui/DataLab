#include "report_layout_cursor.h"

#include <QTextLayout>

ReportLayoutCursor::ReportLayoutCursor(const QRectF& page_rect, double line_spacing)
    : page_rect_(page_rect)
    , line_spacing_(line_spacing)
    , y_(page_rect.top())
{
}

QTextOption ReportLayoutCursor::text_options(Qt::Alignment alignment)
{
    QTextOption option(alignment);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    return option;
}

double ReportLayoutCursor::wrapped_height(
    const QString& text, const QFont& font, const QPaintDevice* device, double width)
{
    auto paragraph = text;
    paragraph.replace(QLatin1Char('\n'), QChar::LineSeparator);
    QTextLayout layout(paragraph, font, device);
    layout.setTextOption(text_options());
    layout.beginLayout();
    double height = 0.0;
    for (;;) {
        auto row = layout.createLine();
        if (!row.isValid()) break;
        row.setLineWidth(qMax(1.0, width));
        height += row.height();
    }
    layout.endLayout();
    return height;
}

double ReportLayoutCursor::measure_text(
    const QString& text, const QFont& font, const QPaintDevice* device, double indent) const
{
    return wrapped_height(text, font, device, page_rect_.width() - indent) + line_spacing_;
}

void ReportLayoutCursor::advance(double height)
{
    y_ += height;
}

bool ReportLayoutCursor::needs_page_break(double height) const
{
    return y_ + height > page_rect_.bottom();
}

void ReportLayoutCursor::new_page()
{
    ++page_number_;
    y_ = page_rect_.top();
}

double ReportLayoutCursor::x() const { return page_rect_.left(); }
double ReportLayoutCursor::y() const { return y_; }
int ReportLayoutCursor::page_number() const { return page_number_; }
