#include "desktop_session.h"
#include "reference_check.h"
#include "workload.h"

#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QApplication>
#include <QEventLoop>
#include <QTimer>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextStream>
#include <QUuid>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#include <realtimeapiset.h>
#endif

namespace {

void record_resources(QJsonObject& event)
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    DWORD handles = 0;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                              sizeof(memory))
        || !GetProcessHandleCount(GetCurrentProcess(), &handles)) {
        throw std::runtime_error("无法读取进程资源用量。");
    }
    event.insert("working_set_bytes", static_cast<qint64>(memory.WorkingSetSize));
    event.insert("process_peak_bytes", static_cast<qint64>(memory.PeakWorkingSetSize));
    event.insert("private_bytes", static_cast<qint64>(memory.PrivateUsage));
    event.insert("handles", static_cast<qint64>(handles));
#else
    event.insert("resource_counters", "unavailable");
#endif
}

class Journal {
public:
    explicit Journal(const QString& folder)
    {
        if (folder.trimmed().isEmpty() || !QDir().mkpath(folder)) {
            throw std::runtime_error("无法创建验收目录。");
        }
        const QString id = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-")
            + QUuid::createUuid().toString(QUuid::Id128).left(10);
        file_.setFileName(QDir(folder).absoluteFilePath("DataLab-" + id + ".jsonl"));
        if (!file_.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            throw std::runtime_error("无法写入验收记录。");
        }
        QTextStream(stdout) << file_.fileName() << Qt::endl;
        timer_.start();
    }

    void append(QJsonObject event, int cycle = 0)
    {
        event.insert("utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        event.insert("elapsed_ms", timer_.elapsed());
        if (cycle > 0) {
            event.insert("cycle", cycle);
        }
        record_resources(event);
        const auto type = event.value("event").toString();
        if (type == "finish") {
            auto& sample = timings_[event.value("stage").toString()];
            const qint64 duration = event.value("ms").toInteger();
            ++sample.count;
            sample.total_ms += duration;
            sample.max_ms = std::max(sample.max_ms, duration);
        } else if (type == "cycle_complete") {
            if (cycle == 1) {
                first_cycle_ = event;
            }
            last_cycle_ = event;
        } else if (type == "completed") {
            QJsonObject summary;
            for (const auto& [name, sample] : timings_) {
                summary.insert(name, QJsonObject{
                    {"max_ms", sample.max_ms},
                    {"mean_ms", static_cast<double>(sample.total_ms) / sample.count}});
            }
            event.insert("timings", summary);
            if (first_cycle_.contains("handles") && event.value("cycles").toInt() > 1) {
                for (const QString& key : {QStringLiteral("handles"), QStringLiteral("private_bytes")}) {
                    event.insert(key + "_delta", last_cycle_.value(key).toInteger()
                                 - first_cycle_.value(key).toInteger());
                }
            }
        }
        const auto line = QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n';
        if (file_.write(line) != line.size() || !file_.flush()) {
            throw std::runtime_error("无法保存验收进度。");
        }
        if (type == "comparison" || type == "completed" || type == "stopped"
            || type == "incomplete" || type == "cycle_complete") {
            QTextStream(stdout) << QString::fromUtf8(line) << Qt::flush;
        }
    }

    bool stop_requested() const { return QFile::exists(file_.fileName() + ".stop"); }

private:
    struct Timing {
        qint64 total_ms = 0;
        qint64 max_ms = 0;
        int count = 0;
    };
    std::map<QString, Timing> timings_;
    QJsonObject first_cycle_;
    QJsonObject last_cycle_;
    QFile file_;
    QElapsedTimer timer_;
};

QString binary_hash()
{
    QFile file(QCoreApplication::applicationFilePath());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
        throw std::runtime_error("无法记录验收程序指纹。");
    }
    return QString::fromLatin1(hash.result().toHex());
}

// On Windows compare elapsed time including sleep with time awake. Do not
// count a suspended workstation as a continuous soak.
qint64 suspended_ms()
{
#ifdef Q_OS_WIN
    ULONGLONG active = 0;
    if (!QueryUnbiasedInterruptTime(&active)) {
        throw std::runtime_error("无法读取系统运行时间。");
    }
    return static_cast<qint64>(GetTickCount64()) - static_cast<qint64>(active / 10000);
#else
    return 0;
#endif
}

int run_workload(Journal& journal, int rows, int hours, int cycles, bool desktop)
{
    std::optional<datalab::acceptance::DesktopSession> session;
    datalab::acceptance::InspectProject inspect;
    if (desktop) {
        session.emplace();
        inspect = [&session](const auto& table, const auto& page) { session->exercise(table, page); };
    }
    QElapsedTimer clock;
    clock.start();
    const qint64 duration = hours * 3600000LL;
    const qint64 initial_suspend = hours ? suspended_ms() : 0;
    int cycle = 0;
    do {
        if (journal.stop_requested()) {
            journal.append({{"event", "stopped"}, {"cycles", cycle}});
            return 2;
        }
        ++cycle;
        const auto started = clock.elapsed();
        datalab::acceptance::exercise_project(rows, [&](QJsonObject event) {
            journal.append(event, cycle);
        }, inspect);
        if (hours == 0) {
            if (cycle >= cycles) break;
            continue;
        }
        // A five-minute start interval avoids hammering the local disk continuously.
        const auto next = std::min<qint64>(duration, started + 300000);
        while (clock.elapsed() < next && !journal.stop_requested()) {
            QEventLoop idle;
            QTimer::singleShot(500, &idle, &QEventLoop::quit);
            idle.exec();
        }
        const auto gap = suspended_ms() - initial_suspend;
        if (gap > 1000) {
            journal.append({{"event", "incomplete"}, {"cycles", cycle}, {"suspended_ms", gap}});
            return 2;
        }
    } while (!hours || clock.elapsed() < duration);
    inspect = {};
    session.reset();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    if (journal.stop_requested()) {
        journal.append({{"event", "stopped"}, {"cycles", cycle}});
        return 2;
    }
    if (hours && cycle < 2) {
        journal.append({{"event", "incomplete"}, {"cycles", cycle}});
        return 2;
    }
    journal.append({{"event", "completed"}, {"cycles", cycle}, {"workload_ms", clock.elapsed()}});
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCoreApplication::setApplicationName("DataLabAcceptance");
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("DataLab 本地验收工具，仅使用临时项目和独立日志。"));
    parser.addHelpOption();
    parser.addOption({"rows", "1000 / 100000 / 500000 / 1000000", "count", "1000"});
    parser.addOption({"cycles", QStringLiteral("连续执行 1 至 1000 轮，不能与 --hours 同用"),
                      "count", "1"});
    parser.addOption({"desktop", QStringLiteral("验证工作表、后台重算、图表和项目切换")});
    parser.addOption({"hours", "0 / 8 / 24 / 72", "duration", "0"});
    parser.addOption({"csv", QStringLiteral("脱敏 CSV 文件"), "file"});
    parser.addOption({"reference", QStringLiteral("同批次参考值 JSON 清单"), "file"});
    parser.addOption({"report-dir", QStringLiteral("验收日志目录"), "directory",
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath(QStringLiteral("DataLab验收"))});
    parser.process(app);
    const bool compare = parser.isSet("reference");
    const bool desktop = parser.isSet("desktop");
    bool hours_ok = false;
    bool rows_ok = false;
    bool cycles_ok = false;
    const int cycles = parser.value("cycles").toInt(&cycles_ok);
    const int rows = parser.value("rows").toInt(&rows_ok);
    const int hours = parser.value("hours").toInt(&hours_ok);
    if (!parser.positionalArguments().isEmpty() || compare != parser.isSet("csv")
        || !cycles_ok || cycles < 1 || cycles > 1000
        || (parser.isSet("cycles") && (compare || parser.isSet("hours")))
        || (compare && (desktop || parser.isSet("rows") || parser.isSet("hours")))
        || !rows_ok || (rows != 1000 && rows != 100000 && rows != 500000 && rows != 1000000)
        || !hours_ok || (hours != 0 && hours != 8 && hours != 24 && hours != 72)) {
        parser.showHelp(2);
    }

    try {
        Journal journal(parser.value("report-dir"));
        try {
            QJsonObject header{{"event", "run"}, {"mode", compare ? "reference" : "synthetic"},
                {"qt", qVersion()}, {"os", QSysInfo::prettyProductName()},
                {"build", DATALAB_ACCEPTANCE_CONFIG}, {"binary_sha256", binary_hash()}};
            if (!compare) {
                header.insert("rows", rows);
                header.insert("hours", hours);
                if (!hours) header.insert("requested_cycles", cycles);
                header.insert("desktop", desktop);
                header.insert("platform", app.platformName());
            }
            journal.append(header);
            if (compare) {
                auto result = datalab::acceptance::compare_reference(
                    parser.value("csv"), parser.value("reference"));
                result.insert("event", "comparison");
                journal.append(result);
                return result.value("passed").toBool() ? 0 : 1;
            }
            return run_workload(journal, rows, hours, cycles, desktop);
        } catch (const std::exception& error) {
            journal.append({{"event", "error"}, {"message", QString::fromUtf8(error.what())}});
            throw;
        }
    } catch (const std::exception& error) {
        QTextStream(stderr) << QString::fromUtf8(error.what()) << Qt::endl;
        return 2;
    }
}
