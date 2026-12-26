#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

struct XlsxRow {
    QStringList values;
    bool out_of_range = false;
    QVector<bool> cell_out_of_range;
    // Flexible-link rows can have fewer links than the widest row.
    int trailing_columns = 0;
};

class XlsxExporter final {
public:
    using RowSource = std::function<XlsxRow(qsizetype)>;
    static bool write_rows(const QString& file_path, const QStringList& headers,
                           qsizetype row_count, const RowSource& source, QString* error_message);
    static bool write(const QString& file_path, const QStringList& headers,
                      const QVector<XlsxRow>& rows, QString* error_message);
};
