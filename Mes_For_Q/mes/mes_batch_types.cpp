#include "mes_batch_types.h"

QVector<BatchTask> expand_sn_batch_tasks(const QStringList& inputs) {
    QVector<BatchTask> tasks;
    tasks.reserve(inputs.size());
    for (int index = 0; index < inputs.size(); ++index) {
        tasks.append({index, inputs.at(index), {}});
    }
    return tasks;
}

QVector<BatchTask> expand_test_value_batch_tasks(const QStringList& inputs,
                                                 const QVector<TestValueInput>& items) {
    QVector<BatchTask> tasks;
    tasks.reserve(inputs.size() * items.size());
    int index = 0;
    for (const QString& sn : inputs) {
        for (const TestValueInput& item : items) {
            tasks.append({index, sn, item});
            ++index;
        }
    }
    return tasks;
}
