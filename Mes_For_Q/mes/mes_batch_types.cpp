#include "mes_batch_types.h"
#include "measurement_labels.h"

#include <QSet>

QStringList dedupe_sn_list(const QStringList& sns, int* removed) {
    QStringList unique;
    unique.reserve(sns.size());
    QSet<QString> seen;
    seen.reserve(sns.size());
    for (const QString& sn : sns) {
        if (!seen.contains(sn)) {
            seen.insert(sn);
            unique.append(sn);
        }
    }
    if (removed != nullptr) {
        *removed = sns.size() - unique.size();
    }
    return unique;
}

bool is_failed_batch_row(const BatchRow& row) {
    if (!row.filled) {
        return false;
    }
    // Every batch row ends with "查询状态" and "错误信息".
    return row.values.size() < 2
        || row.values.at(row.values.size() - 2) != QStringLiteral("成功");
}

QVector<BatchTask> expand_sn_batch_tasks(const QStringList& inputs) {
    QVector<BatchTask> tasks;
    if (!mes_batch_fits(inputs.size(), 1)) {
        return tasks;
    }
    tasks.reserve(inputs.size());
    for (int index = 0; index < inputs.size(); ++index) {
        tasks.append({index, inputs.at(index), {}});
    }
    return tasks;
}

QString test_value_wide_item_prefix(const TestValueInput& item) {
    return item.test_spec == item.test_item
        ? item.test_item : item.test_item + QLatin1Char('/') + item.test_spec;
}

QStringList test_value_item_labels(const QVector<TestValueInput>& items, bool unique_columns) {
    return mes_detail::measurement_labels(items, unique_columns, test_value_wide_item_prefix,
        [](const TestValueInput& item) {
            return qMakePair(item.test_item, item.test_spec);
        },
        [](const TestValueInput& item) {
            return QStringLiteral("TestItem「%1」 TestSpec「%2」").arg(item.test_item, item.test_spec);
        });
}

QVector<BatchTask> expand_test_value_batch_tasks(const QStringList& inputs,
                                                 const QVector<TestValueInput>& items) {
    QVector<BatchTask> tasks;
    if (!mes_batch_fits(inputs.size(), items.size())) {
        return tasks;
    }
    tasks.reserve(inputs.size() * items.size());
    const auto labels = test_value_item_labels(items);
    int index = 0;
    for (const QString& sn : inputs) {
        for (qsizetype i = 0; i < items.size(); ++i) {
            tasks.append({index, sn, items.at(i), {}, labels.at(i)});
            ++index;
        }
    }
    return tasks;
}
