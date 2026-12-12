#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

// 分析设置对话框的一次输入。角色里存列名而不是列序号：
// 删列或切换工作表后序号会指向别的列，列名对不上时可以直接跳过。
struct AnalysisDialogSnapshot {
    QHash<QString, QStringList> role_columns;
    QHash<QString, QString> input_texts;
    bool advanced_expanded = false;
};
