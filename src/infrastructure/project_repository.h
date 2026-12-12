#pragma once

#include "domain/quality_types.h"

#include <QString>

#include <vector>

namespace datalab::infrastructure {

// 项目里当前工作表以外的工作表，连同它自己的行排除 / 隐藏记录。
struct ProjectWorksheet {
    domain::DataTable table;
    std::vector<domain::CleaningOperation> operations;
};

class ProjectRepository final {
public:
    bool save(
        const QString& project_path,
        const domain::DataTable& table,
        const std::vector<domain::CleaningOperation>& operations,
        QString* error_message = nullptr) const;

    bool save(
        const QString& project_path,
        const domain::DataTable& table,
        const std::vector<domain::CleaningOperation>& operations,
        const std::vector<domain::OutputPage>& pages,
        QString* error_message = nullptr) const;

    // 当前工作表、结果页和附表在同一事务中保存。
    bool save(
        const QString& project_path,
        const domain::DataTable& table,
        const std::vector<domain::CleaningOperation>& operations,
        const std::vector<domain::OutputPage>& pages,
        const std::vector<ProjectWorksheet>& other_worksheets,
        QString* error_message = nullptr) const;

    bool load(
        const QString& project_path,
        domain::DataTable* table,
        std::vector<domain::CleaningOperation>* operations,
        QString* error_message = nullptr) const;

    bool load(
        const QString& project_path,
        domain::DataTable* table,
        std::vector<domain::CleaningOperation>* operations,
        std::vector<domain::OutputPage>* pages,
        QString* error_message = nullptr) const;

    // other_worksheets 传入空指针时仅加载当前工作表和所请求的结果页。
    bool load(
        const QString& project_path,
        domain::DataTable* table,
        std::vector<domain::CleaningOperation>* operations,
        std::vector<domain::OutputPage>* pages,
        std::vector<ProjectWorksheet>* other_worksheets,
        QString* error_message = nullptr) const;
};

}  // namespace datalab::infrastructure
