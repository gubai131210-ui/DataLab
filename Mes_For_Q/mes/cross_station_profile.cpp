#include "cross_station_profile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

constexpr auto kProfileFormat = "MesForQ.CrossStationProfile";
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

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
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

    QJsonArray tasks;
    for (const CrossStationTask& task : profile.tasks) {
        tasks.append(task_to_json(task));
    }
    const QJsonObject root{
        {QStringLiteral("format"), QStringLiteral("MesForQ.CrossStationProfile")},
        {QStringLiteral("version"), kProfileVersion},
        {QStringLiteral("tasks"), tasks},
    };

    QFile file(normalized_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error != nullptr) {
            *error = QStringLiteral("无法写入方案文件：%1").arg(normalized_path);
        }
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}
