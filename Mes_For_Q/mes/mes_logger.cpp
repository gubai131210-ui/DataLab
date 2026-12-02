#include "mes_logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTextStream>

MesLogger::MesLogger(QString directory)
    : directory_(std::move(directory)) {
    QDir().mkpath(directory_);
}

void MesLogger::write(const QString& folder_format, const QString& file_suffix,
                      const QString& message) const {
    const QDateTime now = QDateTime::currentDateTime();
    const QString folder = directory_ + QLatin1Char('/') + now.toString(folder_format);
    if (!QDir().mkpath(folder)) {
        return;
    }
    QFile file(folder + QLatin1Char('/') + now.toString(QStringLiteral("yyyyMMdd"))
        + file_suffix);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return;
    }
    QTextStream stream(&file);
    stream << now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) << ' '
           << message << Qt::endl;
}

void MesLogger::trace(const QString& message) const {
    write(QStringLiteral("yyyyMMdd"), QStringLiteral("_Trace.log"), message);
}

void MesLogger::error(const QString& location, const QString& message) const {
    write(QStringLiteral("yyyy-MM-dd"), QStringLiteral("_Error.log"),
          QStringLiteral("[%1] %2").arg(location, message));
}
