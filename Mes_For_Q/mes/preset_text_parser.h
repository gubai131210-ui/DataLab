#pragma once

#include "test_value_input.h"

#include <QString>

struct PresetTextParseResult {
    QVector<TestValueInput> items;
    int skipped_duplicates = 0;
};

PresetTextParseResult parse_test_value_text(const QString& text, QString* error);

// Pair TestItem / TestSpec lists line-by-line (same row index).
PresetTextParseResult parse_test_value_paired_lines(
    const QString& test_item_text,
    const QString& test_spec_text,
    QString* error);

struct NameListParseResult {
    QStringList names;
    int skipped_duplicates = 0;
};

NameListParseResult parse_name_list_text(const QString& text, QString* error = nullptr);
