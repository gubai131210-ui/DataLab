#pragma once

#include <QString>
#include <QVector>

struct TestValueInput {
    QString test_item;
    QString test_spec;
};

QVector<TestValueInput> read_test_value_inputs(const QString& file_path, QString* error);
