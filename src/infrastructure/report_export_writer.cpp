#include "infrastructure/report_export_writer.h"

#include "infrastructure/pdf_report_writer.h"
#include "infrastructure/report_serialization.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QSet>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QStringList>

#include <array>
#include <cstdlib>

namespace datalab::infrastructure {
namespace {

struct ExportFile {
    QString target;
    QString staged;
    QString backup;
    bool moved = false;
    bool installed = false;
};

using Package = std::array<ExportFile, 3>;

QString message(const char* source)
{
    return QCoreApplication::translate("DataLabUi", source);
}

bool ready_to_replace(const Package& package)
{
    QSet<QString> paths;
    for (const auto& file : package) {
        const QFileInfo target(file.target);
        const QFileInfo staged(file.staged);
        if (!staged.isFile() || staged.isSymLink() || staged.size() <= 0
            || target.isSymLink() || (target.exists() && !target.isFile())) return false;
        paths.insert(QDir::cleanPath(target.absoluteFilePath()).toCaseFolded());
    }
    return paths.size() == qsizetype(package.size());
}

bool publish(Package& files, QTemporaryDir& folder, QString& error)
{
    // Each export stages beside its destination. Never delete a previous PDF
    // or a sibling audit file just because a later rename failed.
    static QMutex commit_mutex;
    const QMutexLocker guard(&commit_mutex);
    if (!ready_to_replace(files)) {
        error = message("导出文件不完整，或目标文件名冲突。请检查保存位置。");
        return false;
    }
    const auto restore = [&] {
        bool ok = true;
        for (auto& file : files) {
            if (file.installed && !QFile::remove(file.target)) ok = false;
            if (file.moved && !QFile::rename(file.backup, file.target)) ok = false;
        }
        if (!ok) {
            folder.setAutoRemove(false);
            error = message("未能完整恢复旧报告，备份文件保留在 %1").arg(folder.path());
        } else {
            error = message("未能替换报告，已保留原文件。请关闭占用文件的程序或更换保存位置。");
        }
        return false;
    };
    for (auto& file : files) {
        if (!QFile::exists(file.target)) continue;
        if (!QFile::rename(file.target, file.backup)) return restore();
        file.moved = true;
    }
    for (auto& file : files) {
        if (!QFile::rename(file.staged, file.target)) return restore();
        file.installed = true;
    }
    return true;
}

bool write_json(const QString& path, const QJsonObject& object)
{
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(bytes) == bytes.size() && file.flush();
}

QString truncate_output(const QByteArray& bytes, int max_chars = 400)
{
    QString text = QString::fromUtf8(bytes).trimmed();
    if (text.size() > max_chars) {
        text = text.left(max_chars) + QStringLiteral("…");
    }
    return text;
}

}  // namespace

domain::ExternalPdfaValidatorResult run_optional_verapdf(const QString& pdf_path)
{
    domain::ExternalPdfaValidatorResult result;
    result.validator_name = "veraPDF";
    const char* configured = std::getenv("DATALAB_VERAPDF");
    if (configured == nullptr || configured[0] == '\0') {
        result.tool_configured = false;
        result.notes = "DATALAB_VERAPDF unset; PDF/A remains not_validated.";
        return result;
    }
    result.tool_configured = true;
    const QString tool = QString::fromLocal8Bit(configured);
    if (!QFileInfo::exists(tool)) {
        result.tool_available = false;
        result.notes = "DATALAB_VERAPDF path does not exist.";
        return result;
    }
    result.tool_available = true;
    if (pdf_path.isEmpty() || !QFileInfo::exists(pdf_path)) {
        result.tool_invoked = false;
        result.notes = "PDF path missing; validator not invoked.";
        return result;
    }

    QProcess version_process;
    version_process.start(tool, {QStringLiteral("--version")});
    if (version_process.waitForFinished(15000)
        && version_process.exitStatus() == QProcess::NormalExit) {
        result.validator_version =
            truncate_output(version_process.readAllStandardOutput()
                            + version_process.readAllStandardError(),
                            120)
                .toStdString();
    }

    QProcess process;
    // Prefer non-interactive batch validation; callers must not treat missing
    // flags as a silent pass — non-zero exit becomes validated_fail after merge.
    process.start(tool, {pdf_path});
    if (!process.waitForStarted(10000)) {
        result.tool_available = false;
        result.tool_invoked = false;
        result.notes = "Failed to start configured veraPDF process.";
        return result;
    }
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished(5000);
        result.tool_invoked = false;
        result.exit_code = -1;
        result.notes = "veraPDF timed out; PDF/A remains not_validated (not a pass).";
        return result;
    }
    if (process.exitStatus() != QProcess::NormalExit) {
        result.tool_invoked = false;
        result.exit_code = -1;
        result.notes =
            "veraPDF crashed or was killed; PDF/A remains not_validated (not a pass).";
        return result;
    }
    result.tool_invoked = true;
    result.exit_code = process.exitCode();
    result.stdout_excerpt =
        truncate_output(process.readAllStandardOutput() + process.readAllStandardError())
            .toStdString();
    result.notes = result.stdout_excerpt.empty()
        ? ("veraPDF exit_code=" + std::to_string(result.exit_code))
        : result.stdout_excerpt;
    return result;
}

domain::ExternalPdfaValidatorResult run_optional_pac(const QString& pdf_path)
{
    domain::ExternalPdfaValidatorResult result;
    result.validator_name = "PAC";
    const char* configured = std::getenv("DATALAB_PAC");
    if (configured == nullptr || configured[0] == '\0') {
        result.tool_configured = false;
        result.notes =
            "DATALAB_PAC unset; PDF/UA remains unsupported on QPainter "
            "(no tagged-PDF). Do not claim PDF/UA compliance.";
        return result;
    }
    result.tool_configured = true;
    const QString tool = QString::fromLocal8Bit(configured);
    if (!QFileInfo::exists(tool)) {
        result.tool_available = false;
        result.notes = "DATALAB_PAC path does not exist; PDF/UA remains unsupported.";
        return result;
    }
    result.tool_available = true;
    if (pdf_path.isEmpty() || !QFileInfo::exists(pdf_path)) {
        result.tool_invoked = false;
        result.notes = "PDF path missing; PAC not invoked; PDF/UA remains unsupported.";
        return result;
    }

    QProcess version_process;
    version_process.start(tool, {QStringLiteral("--version")});
    if (version_process.waitForFinished(15000)
        && version_process.exitStatus() == QProcess::NormalExit) {
        result.validator_version =
            truncate_output(version_process.readAllStandardOutput()
                            + version_process.readAllStandardError(),
                            120)
                .toStdString();
    }

    QProcess process;
    process.start(tool, {pdf_path});
    if (!process.waitForStarted(10000)) {
        result.tool_available = false;
        result.tool_invoked = false;
        result.notes = "Failed to start configured PAC process; PDF/UA remains unsupported.";
        return result;
    }
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished(5000);
        result.tool_invoked = false;
        result.exit_code = -1;
        result.notes =
            "PAC timed out; PDF/UA remains unsupported (timeout is not a UA pass).";
        return result;
    }
    if (process.exitStatus() != QProcess::NormalExit) {
        result.tool_invoked = false;
        result.exit_code = -1;
        result.notes =
            "PAC crashed or was killed; PDF/UA remains unsupported (not a pass).";
        return result;
    }
    result.tool_invoked = true;
    result.exit_code = process.exitCode();
    result.stdout_excerpt =
        truncate_output(process.readAllStandardOutput() + process.readAllStandardError())
            .toStdString();
    // Honesty: QPainter exports are not tagged-PDF; exit 0 must never become UA pass.
    result.notes =
        "PAC exit_code=" + std::to_string(result.exit_code)
        + "; QPainter pipeline has no tagged-PDF — PDF/UA stays unsupported "
          "regardless of PAC exit code. Do not claim PDF/UA compliance."
        + (result.stdout_excerpt.empty() ? "" : (" " + result.stdout_excerpt));
    return result;
}

ReportExportResult export_report_package(
    const QString& pdf_path,
    const domain::ReportDocument& document,
    domain::ReportExportManifest manifest,
    const std::function<void(domain::ReportExportManifest&, const QString& temp_pdf)>&
        after_pdf,
    const PdfReportStyle& style)
{
    ReportExportResult result;
    result.pdf_path = pdf_path;
    result.manifest = std::move(manifest);

    const QFileInfo pdf_info(pdf_path);
    const auto directory = pdf_info.absoluteDir();
    const auto audit_name = QFileInfo(
        QString::fromStdString(result.manifest.audit_json_relative_path)).fileName();
    result.audit_json_path = directory.filePath(audit_name);
    result.manifest_path = directory.filePath(pdf_info.completeBaseName() + ".manifest.json");
    if (!directory.exists() || pdf_info.fileName().isEmpty() || audit_name.isEmpty()) {
        result.error_message = message("导出文件不完整，或目标文件名冲突。请检查保存位置。");
        return result;
    }

    QTemporaryDir staging(directory.filePath(QStringLiteral(".datalab-report-XXXXXX")));
    if (!staging.isValid()) {
        result.error_message = staging.errorString();
        return result;
    }
    Package package{{
        {pdf_info.absoluteFilePath(), staging.filePath("report.pdf"), staging.filePath("old.pdf")},
        {result.audit_json_path, staging.filePath("audit.json"), staging.filePath("old.audit.json")},
        {result.manifest_path, staging.filePath("manifest.json"), staging.filePath("old.manifest.json")}
    }};
    if (!PdfReportWriter::write_document(package[0].staged, document, &result.error_message, style)) {
        return result;
    }
    if (after_pdf) after_pdf(result.manifest, package[0].staged);
    if (!write_json(package[1].staged, report_document_to_json(document))
        || !write_json(package[2].staged, report_export_manifest_to_json(result.manifest))) {
        result.error_message = message("无法写入报告配套文件，请检查写入权限及剩余空间。");
        return result;
    }
    result.ok = publish(package, staging, result.error_message);
    return result;
}

}  // namespace datalab::infrastructure
