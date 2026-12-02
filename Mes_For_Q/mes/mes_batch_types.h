#pragma once

#include "test_value_input.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

struct BatchRow {
    QStringList values;
    bool out_of_range = false;
    bool filled = false;
};

struct BatchTask {
    int index = 0;
    QString input_sn;
    TestValueInput test_item;
    QString route_pass_time;
};

struct BatchJobConfig {
    QString api_name;
    QVector<BatchTask> tasks;
    QStringList route_filter_input_sns;
    QVector<TestValueInput> test_items;
    QDateTime route_start_time;
    QDateTime route_end_time;
    QString wip_group;
    QString flexible_link_group;
    bool use_internal_sn_direct = true;
    int max_concurrency = 3;
    int max_retries = 2;
};

struct BatchJobStats {
    int total = 0;
    int succeeded = 0;
    int failed = 0;
};

QVector<BatchTask> expand_sn_batch_tasks(const QStringList& inputs);
QVector<BatchTask> expand_test_value_batch_tasks(const QStringList& inputs,
                                                 const QVector<TestValueInput>& items);
