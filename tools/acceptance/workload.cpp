#include "workload.h"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <vector>

#include <QElapsedTimer>
#include <QFile>
#include <QSqlDatabase>
#include <QTemporaryDir>

#include "application/analysis_service.h"
#include "application/report_assembly_service.h"
#include "domain/column_extract.h"
#include "infrastructure/data_import_service.h"
#include "infrastructure/pdf_report_writer.h"
#include "infrastructure/project_repository.h"

namespace datalab::acceptance {
namespace {

void require(bool ok, const char* description)
{
    if (!ok) {
        throw std::runtime_error(description);
    }
}

void generate(const QString& path, int rows)
{
    QFile csv(path);
    require(csv.open(QIODevice::WriteOnly | QIODevice::NewOnly), "无法创建合成样本。");
    QByteArray chunk("id,value\n");
    for (int i = 0; i < rows; ++i) {
        chunk += QByteArray::number(i + 1) + ',' + QByteArray::number(8 + i % 5) + '\n';
        if (chunk.size() >= 65536 || i + 1 == rows) {
            require(csv.write(chunk) == chunk.size(), "写入合成数据失败。");
            chunk.clear();
        }
    }
    require(csv.flush(), "保存合成样本失败。");
}

void verify_data(const domain::DataTable& table, int rows)
{
    require(table.columns == std::vector<std::string>{"id", "value"}
                && table.rows.size() == static_cast<std::size_t>(rows)
                && table.import_warnings.empty() && domain::validate_data_table_contract(table).empty(),
            "合成数据的导入行数、列或状态不匹配。");
    for (int i = 0; i < rows; ++i) {
        const auto index = static_cast<std::size_t>(i);
        require(table.row_ids[index] == index && table.rows[index][0] == std::to_string(i + 1)
                    && table.rows[index][1] == std::to_string(8 + i % 5), "行号或单元格内容发生变化。");
    }
}

void verify_analysis(const std::vector<domain::OutputPage>& pages, int rows)
{
    require(pages.size() == 1 && pages.front().facts.descriptive, "缺少描述统计结果。");
    const auto& facts = *pages.front().facts.descriptive;
    // Every five rows are 8,9,10,11,12. Their squared deviations sum to 10.
    const double expected_sd = std::sqrt(2.0 * rows / (rows - 1));
    require(facts.n == static_cast<std::size_t>(rows) && facts.missing_count == 0
                && facts.mean && std::abs(*facts.mean - 10.0) < 1e-11
                && facts.standard_deviation && std::abs(*facts.standard_deviation - expected_sd) < 1e-10,
            "样本量、均值或样本标准差与理论值不一致。");
    const auto& sources = pages.front().method_metadata.source_rows;
    require(sources.size() == facts.n, "结果页未保留全部原始行号。");
    for (std::size_t i = 0; i < sources.size(); ++i) {
        require(sources[i] == i, "结果页原始行号与工作表不一致。");
    }
}

}  // namespace

void exercise_project(int rows, const RecordEvent& record, const InspectProject& inspect)
{
    require(rows > 0 && rows % 5 == 0, "合成样本行数需要是 5 的正整数倍。");
    QTemporaryDir dir;
    require(dir.isValid(), "无法创建独立临时目录。");
    const QString csv = dir.filePath(QStringLiteral("测量数据.csv"));
    const QString project = dir.filePath(QStringLiteral("质量分析.dlab"));
    const QString pdf = dir.filePath(QStringLiteral("统计报告.pdf"));
    const auto connections = QSqlDatabase::connectionNames().size();
    QElapsedTimer timer;
    const auto stage = [&](const QString& name, const auto& work) {
        record({{"event", "start"}, {"stage", name}});
        timer.start();
        work();
        record({{"event", "finish"}, {"stage", name}, {"ms", timer.elapsed()}});
    };
    const infrastructure::ProjectRepository repository;
    stage("generate", [&] { generate(csv, rows); });
    {
        std::optional<domain::DataTable> table;
        std::vector<domain::OutputPage> pages;
        stage("import", [&] {
            table = infrastructure::DataImportService::import_file(csv);
            require(table.has_value(), "合成 CSV 导入失败。");
        });
        stage("check_import", [&] { verify_data(*table, rows); });
        stage("analyze", [&] {
            domain::AnalysisConfiguration config;
            config.variable_columns = {1};
            pages.push_back(application::AnalysisService::descriptive(*table, config));
            verify_analysis(pages, rows);
        });
        stage("save", [&] {
            require(repository.save(project, *table, {}, pages), "项目保存失败。");
        });
    }
    {
        domain::DataTable restored;
        std::vector<domain::CleaningOperation> operations;
        std::vector<domain::OutputPage> pages;
        stage("reload", [&] {
            require(repository.load(project, &restored, &operations, &pages), "项目重开失败。");
        });
        stage("check_reload", [&] {
            require(operations.empty(), "重开后出现额外清洗操作。");
            verify_data(restored, rows);
            verify_analysis(pages, rows);
        });
        if (inspect) {
            stage("desktop", [&] { inspect(restored, pages.front()); });
        }
        stage("export_pdf", [&] {
            const auto document = application::build_report_document(restored, pages, {});
            require(!document.pages.empty()
                        && infrastructure::PdfReportWriter::write_document(pdf, document),
                    "PDF 报告生成失败。");
            QFile output(pdf);
            require(output.open(QIODevice::ReadOnly) && output.read(5) == "%PDF-"
                        && output.seek(qMax<qint64>(0, output.size() - 1024))
                        && output.readAll().contains("%%EOF"), "PDF 报告文件不完整。");
        });
    }
    require(QSqlDatabase::connectionNames().size() == connections, "有未释放的数据库连接。");
    require(dir.remove(), "无法清理本轮临时文件，请检查文件占用。");
    record({{"event", "cycle_complete"}, {"rows", rows}});
}

}  // namespace datalab::acceptance
