#pragma once

#include <QString>
#include <QtGlobal>
#include <QVector>

struct PresetLine {
    qint64 id = 0;
    QString name;
    int sort_order = 0;
};

struct PresetWipGroup {
    qint64 id = 0;
    qint64 line_id = 0;
    QString name;
    int sort_order = 0;
};

struct PresetTestItem {
    qint64 id = 0;
    qint64 group_id = 0;
    QString test_item;
    QString test_spec;
    int sort_order = 0;
};

struct PresetImportSelection {
    PresetLine line;
    PresetWipGroup group;
    QVector<PresetTestItem> items;
};
