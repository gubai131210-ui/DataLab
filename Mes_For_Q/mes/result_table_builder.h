#pragma once

#include "mes_types.h"

#include <QString>
#include <QStringList>
#include <QVector>

struct ResultTableModel {
    QStringList columns;
    QVector<QStringList> rows;
};

// Build a display table from an API result, using the English API method name.
ResultTableModel build_result_table(const QString& api_name, const ApiResult& result);
