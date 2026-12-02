#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

struct XlsxRow {
    QStringList values;
    bool out_of_range = false;
    QVector<bool> cell_out_of_range;
};

class XlsxExporter final {
public:
    static bool write(const QString& file_path, const QStringList& headers,
                      const QVector<XlsxRow>& rows, QString* error_message);
};
