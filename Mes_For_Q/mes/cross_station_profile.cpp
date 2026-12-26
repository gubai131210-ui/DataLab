#include "cross_station_profile.h"
#include "mes_batch_types.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

constexpr auto kProfileFormat = "MesForQ.CrossStationProfile";
// Loading uses Qt's JSON DOM. Reject an oversized document before parsing it.
constexpr qint64 kMaxProfileBytes = 128 * 1024 * 1024;
constexpr int kProfileVersion = 1;

CrossStationTask task_from_json(const QJsonObject& object) {
    CrossStationTask task;
    task.line_name = object.value(QStringLiteral("line_name")).toString().trimmed();
    task.wip_group = object.value(QStringLiteral("wip_group")).toString().trimmed();
    task.test_item = object.value(QStringLiteral("test_item")).toString().trimmed();
    task.test_spec = object.value(QStringLiteral("test_spec")).toString().trimmed();
    return task;
}

QJsonObject task_to_json(const CrossStationTask& task) {
    return {
        {QStringLiteral("line_name"), task.line_name},
        {QStringLiteral("wip_group"), task.wip_group},
        {QStringLiteral("test_item"), task.test_item},
        {QStringLiteral("test_spec"), task.test_spec},
    };
}

QString normalized_profile_path(QString path) {
    if (!path.endsWith(QStringLiteral(".mesxq"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".mesxq");
    }
    return path;
}

}  // namespace

QString cross_station_profile_extension() {
    return QStringLiteral(".mesxq");
}

QString cross_station_profile_filter() {
    return QStringLiteral("跨站别查询方案 (*.mesxq)");
}

QString cross_station_default_profiles_dir() {
    return QCoreApplication::applicationDirPath() + QStringLiteral("/profiles");
}

QString ensure_cross_station_profiles_dir(QString* error) {
    const QString dir_path = cross_station_default_profiles_dir();
    QDir dir;
    if (!dir.mkpath(dir_path)) {
        if (error != nullptr) {
            *error = QStringLiteral("无法创建方案目录：%1").arg(dir_path);
        }
        return {};
    }
    return dir_path;
}

bool load_cross_station_profile(const QString& path, CrossStationProfile* out, QString* error) {
    if (out == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("输出参数无效。");
        }
        return false;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr) {
            *error = QStringLiteral("无法读取方案文件：%1").arg(path);
        }
        return false;
    }

    if (file.size() > kMaxProfileBytes) {
        if (error)
            *error = QStringLiteral("方案文件超过 128 MiB，请分批加载。");
        return false;
    }
    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.read(qMin(file.size(), kMaxProfileBytes)),
                                                           &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        if (error != nullptr) {
            *error = QStringLiteral("方案文件 JSON 无效：%1").arg(parse_error.errorString());
        }
        return false;
    }

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kProfileFormat)) {
        if (error != nullptr) {
            *error = QStringLiteral("不是有效的跨站别查询方案文件。");
        }
        return false;
    }
    if (root.value(QStringLiteral("version")).toInt() != kProfileVersion) {
        if (error != nullptr) {
            *error = QStringLiteral("不支持的方案文件版本。");
        }
        return false;
    }

    CrossStationProfile profile;
    const QJsonArray tasks = root.value(QStringLiteral("tasks")).toArray();
    if (tasks.size() > kMesMaxBatchRows) {
        if (error)
            *error = QStringLiteral("方案任务数超过单批限制，请分批加载。");
        return false;
    }
    profile.tasks.reserve(tasks.size());
    for (const QJsonValue& value : tasks) {
        if (!value.isObject()) {
            continue;
        }
        const CrossStationTask task = task_from_json(value.toObject());
        // WipGroup 必需；TestItem / TestSpec 允许只填其一，两个都为空视为无效任务。
        if (task.wip_group.isEmpty()
            || (task.test_item.isEmpty() && task.test_spec.isEmpty())) {
            continue;
        }
        profile.tasks.append(task);
    }

    if (profile.tasks.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("方案文件中没有有效的测试项任务。");
        }
        return false;
    }

    *out = profile;
    return true;
}

bool save_cross_station_profile(const QString& path, const CrossStationProfile& profile,
                                QString* error) {
    if (profile.tasks.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("任务清单为空，无法保存方案。");
        }
        return false;
    }

    const QString normalized_path = normalized_profile_path(path);
    QFileInfo file_info(normalized_path);
    QDir dir = file_info.dir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (error != nullptr) {
            *error = QStringLiteral("无法创建目录：%1").arg(dir.path());
        }
        return false;
    }

    if (profile.tasks.size() > kMesMaxBatchRows) {
        if (error)
            *error = QStringLiteral("方案任务数超过单批限制，请分批保存。");
        return false;
    }
    QSaveFile file(normalized_path);
    const auto write = [&](const QByteArray& bytes) {
        if (bytes.size() > kMaxProfileBytes - file.pos()) {
            if (error)
                *error = QStringLiteral("方案超过 128 MiB，请分批保存。");
            return false;
        }
        if (file.write(bytes) == bytes.size())
            return true;
        if (error)
            *error = file.errorString();
        return false;
    };
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    QByteArray header = QJsonDocument(QJsonObject{
        {"format", QLatin1String(kProfileFormat)}, {"version", kProfileVersion}
    }).toJson(QJsonDocument::Compact);
    header.chop(1);
    if (!write(header + ",\"tasks\":[\n"))
        return false;
    for (qsizetype i = 0; i < profile.tasks.size(); ++i) {
        const auto json = QJsonDocument(task_to_json(profile.tasks.at(i))).toJson(QJsonDocument::Compact);
        if (!write(i ? ",\n" + json : json))
            return false;
    }
    if (!write("\n]}\n"))
        return false;
    if (file.commit())
        return true;
    if (error)
        *error = file.errorString();
    return false;
}
