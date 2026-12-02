#include "xlsx_exporter.h"

#include <QFileInfo>
#include <QDir>

#include <xlsxdocument.h>
#include <xlsxformat.h>

bool XlsxExporter::write(const QString& file_path, const QStringList& headers,
                         const QVector<XlsxRow>& rows, QString* error_message) {
    if (headers.isEmpty()) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("没有可导出的列。");
        }
        return false;
    }
    const QFileInfo file_info(file_path);
    if (!QDir().mkpath(file_info.absolutePath())) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("无法创建导出目录：") + file_info.absolutePath();
        }
        return false;
    }

    QXlsx::Document document;
    QXlsx::Format header_format;
    header_format.setFontBold(true);
    header_format.setHorizontalAlignment(QXlsx::Format::HorizontalAlignment::AlignHCenter);
    header_format.setVerticalAlignment(QXlsx::Format::VerticalAlignment::AlignVCenter);
    header_format.setPatternBackgroundColor(QColor(QStringLiteral("#D9EAF7")));
    header_format.setTextWrap(true);

    for (int column = 0; column < headers.size(); ++column) {
        document.write(1, column + 1, headers.at(column), header_format);
        document.setColumnWidth(column + 1, column + 1, 18.0);
    }
    for (int row = 0; row < rows.size(); ++row) {
        const QStringList& values = rows.at(row).values;
        for (int column = 0; column < headers.size(); ++column) {
            QXlsx::Format cell_format;
            const bool cell_red = column < rows.at(row).cell_out_of_range.size()
                && rows.at(row).cell_out_of_range.at(column);
            if (cell_red || (rows.at(row).cell_out_of_range.isEmpty() && rows.at(row).out_of_range)) {
                cell_format.setPatternBackgroundColor(QColor(QStringLiteral("#FFD6D6")));
            }
            document.write(row + 2, column + 1,
                           column < values.size() ? values.at(column) : QString{},
                           cell_format);
        }
    }
    if (!document.saveAs(file_path)) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("XLSX 文件保存失败：") + file_path;
        }
        return false;
    }
    return true;
}
