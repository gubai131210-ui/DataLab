// Offline benchmark. All network traffic stays on the loopback interface.
#include "mock_mes_server.h"
#include "mes/batch_cross_station_runner.h"
#include "mes/mes_batch_runner.h"
#include "mes/mes_batch_result_builder.h"
#include "mes/route_filter.h"
#include "mes/xlsx_exporter.h"

#include <QBitArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkProxy>
#include <QTextStream>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace {
struct Options {
    QString mode;
    int sns, items, concurrency, delay, rounds;
};

struct Resources {
    qint64 private_kib = 0;
    qint64 peak_kib = 0;
    unsigned long handles = 0;
};

Resources sample_resources() {
    Resources sample;
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof(counters))) {
        sample.private_kib = counters.PrivateUsage / 1024;
        sample.peak_kib = counters.PeakWorkingSetSize / 1024;
    }
    GetProcessHandleCount(GetCurrentProcess(), &sample.handles);
#endif
    return sample;
}

QString input_sn(int i) {
    return QStringLiteral("S%1").arg(i, 6, 10, QChar('0'));
}

QString item_name(int i, const Options& options) {
    return QStringLiteral("T%1").arg(options.mode == "repeat" ? i / 4 : i);
}

bool includes_route(const QString& mode) {
    return mode == "routed" || mode == "resolved" || mode == "range";
}

QString route_history() {
    QString text;
    for (int i = 0; i < 120; ++i)
        text += QStringLiteral("G%1;2026/08/01 09:00:00}").arg(i);
    return text + mock_mes_route_text();
}

void configure_server(MockMesServer& server, const Options& options) {
    server.reset();
    server.latency_ms = options.delay;
    const QByteArray history = mock_mes_ok(route_history());
    server.behavior = [&server, mode = options.mode, history, normal = mock_mes_behavior()](
                          const QString& type, const QString& routing) {
        if (mode == "failed")
            return MockMesReply{200, mock_mes_fail(QStringLiteral("FAIL:unknown"))};
        if (mode == "retry" && server.total <= 2)
            return MockMesReply{503, mock_mes_fail(QStringLiteral("busy"))};
        if (type == "GET_SN_ROUTE_INFO")
            return MockMesReply{200, history};
        if (includes_route(mode) && type == "TEST_VALUE_QUERY") {
            const auto fields = routing.split(QLatin1Char('}'));
            const auto sn = fields.value(0);
            if (fields.value(1) != "G1" || (mode == "resolved") != sn.startsWith("INT-"))
                return MockMesReply{200, mock_mes_fail("FAIL:incorrect route")};
            const auto value = sn.right(6) + "." + fields.value(2).mid(1);
            return MockMesReply{200, mock_mes_ok(value + "}1000000}0")};
        }
        return normal(type, routing);
    };
}

struct Batch {
    BatchJobConfig simple;
    BatchCrossStationJobConfig cross;
};

Batch prepare(const Options& options) {
    Batch jobs;
    auto& cross = jobs.cross;
    for (int sn = 0; sn < options.sns; ++sn)
        cross.input_sns.append(input_sn(sn));
    QVector<TestValueInput> items;
    for (int i = 0; i < options.items; ++i) {
        const QString item = item_name(i, options);
        items.append({item, QStringLiteral("X")});
        if (options.mode == "cross")
            cross.tasks.append({"L", QStringLiteral("G%1").arg(1 + i % 3), item, "X"});
    }
    cross.max_concurrency = options.concurrency;
    auto& job = jobs.simple;
    job.api_name = "TestValueQuery";
    job.max_concurrency = options.concurrency;
    job.use_internal_sn_direct = options.mode != "failed" && options.mode != "resolved";
    if (includes_route(options.mode))
        job.wip_group = "G1";
    if (options.mode == "range") {
        job.api_name = "TimeRangeTestValueQuery";
        job.route_filter_input_sns = cross.input_sns;
        job.route_start_time = QDateTime(QDate(2026, 9, 1), QTime(10, 0, 0));
        job.route_end_time = job.route_start_time;
        job.test_items = items;
    } else if (options.mode != "cross") {
        job.tasks = expand_test_value_batch_tasks(cross.input_sns, items);
    }
    return jobs;
}

class Round final : public QObject {
public:
    Round(const Options& options, MesBatchRunner& simple, BatchCrossStationRunner& cross)
        : options_(options), seen_(options.sns * options.items) {
        connect(&simple, &MesBatchRunner::taskCompleted, this, [this](int i, const BatchRow& r) {
            if (includes_route(options_.mode)) {
                const auto value = input_sn(i / options_.items).right(6) + "."
                    + QString::number(i % options_.items);
                check(i, r.values.value(0), r.filled && !is_failed_batch_row(r)
                    && r.values.value(1) == "2026/09/01 10:00:00"
                    && r.values.value(2) == item_name(i % options_.items, options_) + "/X"
                    && r.values.value(3) == value && !r.out_of_range);
                return;
            }
            check(i, r.values.value(0), r.filled && (options_.mode == "failed"
                ? is_failed_batch_row(r) : !is_failed_batch_row(r) && r.values.value(3) == "1.5"));
        });
        connect(&cross, &BatchCrossStationRunner::rowUpdated, this,
                [this](int i, const CrossStationResultRow& r) {
            if (!r.filled)
                return;
            const auto time = QStringLiteral("2026/09/01 %1:00:00").arg(10 + i % options_.items % 3);
            check(i, r.input_sn, r.task_index == i % options_.items
                && r.task.test_item == item_name(r.task_index, options_)
                && r.test_value == "1.5" && r.route_pass_time == time);
        });
        connect(&simple, &MesBatchRunner::finished, this, [this](const BatchJobStats& s) {
            finish(s.total, s.succeeded, s.failed);
        });
        connect(&cross, &BatchCrossStationRunner::finished, this, [this](const CrossStationJobStats& s) {
            finish(s.total, s.succeeded, s.failed);
        });
    }

    bool run(const Batch& batch, MesBatchRunner& simple, BatchCrossStationRunner& cross) {
        QTimer heartbeat;
        connect(&heartbeat, &QTimer::timeout, this, [this] { tick(); });
        // Do not leave thousands of delayed single-shot timers alive between rounds.
        QTimer deadline;
        deadline.setSingleShot(true);
        connect(&deadline, &QTimer::timeout, &loop_, &QEventLoop::quit);
        deadline.start(seen_.size() >= 500000 ? 3600000 : 600000);
        elapsed_.start();
        heartbeat.start(10);
        if (options_.mode == "cross")
            cross.start(batch.cross);
        else
            simple.start(batch.simple);
        if (!ends_)
            loop_.exec();
        tick();
        return ends_ == 1 && !errors_ && seen_.count(true) == seen_.size();
    }

    qint64 elapsed() const { return last_tick_; }
    qint64 gap() const { return max_gap_; }

private:
    void tick() {
        const qint64 now = elapsed_.elapsed();
        max_gap_ = qMax(max_gap_, now - last_tick_);
        last_tick_ = now;
    }

    void check(int i, const QString& sn, bool valid) {
        if (!valid || i < 0 || i >= seen_.size() || seen_.testBit(i)
            || sn != input_sn(i / options_.items)) {
            ++errors_;
            return;
        }
        seen_.setBit(i);
    }

    void finish(int total, int succeeded, int failed) {
        ++ends_;
        if (total != seen_.size() || succeeded + failed != total
            || failed != (options_.mode == "failed" ? total : 0))
            ++errors_;
        loop_.quit();
    }

    const Options& options_;
    QBitArray seen_;
    QElapsedTimer elapsed_;
    QEventLoop loop_;
    int errors_ = 0;
    int ends_ = 0;
    qint64 last_tick_ = 0;
    qint64 max_gap_ = 0;
};

int export_benchmark(const QString& path, int rows) {
    if (rows < 1 || rows > 1000000)
        return 2;
    const QStringList headers{"SN", "工站", "测量", "上限", "下限", "状态", "备注", "原始值"};
    auto source = [](qsizetype index) {
        const bool high = index % 19 == 0;
        return XlsxRow{{QStringLiteral("%1").arg(index, 21, 10, QLatin1Char('0')),
                        QStringLiteral("G%1").arg(index % 7), high ? "12.5" : "1.5", "10", "1",
                        high ? QStringLiteral("超限") : QStringLiteral("正常"),
                        index == 0 ? QStringLiteral("_x000D_/_x005F_/_xGGGG_")
                                   : QStringLiteral(" A<&>\n测量 "), QStringLiteral("=2+2")},
                       false, {false, false, high, false, false, false, false, false}};
    };
    QElapsedTimer timer;
    timer.start();
    QString error;
    const bool saved = XlsxExporter::write_rows(path, headers, rows, source, &error);
    if (!saved) {
        qCritical() << error;
        return 1;
    }
    const auto memory = sample_resources();
    QTextStream out(stdout);
    out << "rows,wall_ms,private_kib,peak_working_kib,handles\n" << rows << ',' << timer.elapsed()
        << ',' << memory.private_kib << ',' << memory.peak_kib << ',' << memory.handles << Qt::endl;
    return 0;
}

int route_benchmark(int histories) {
    if (histories < 1 || histories > 1000000)
        return 2;
    const QString text = route_history();
    const auto from = parse_route_pass_time("2026/09/01 10:00:00");
    const auto to = from.addSecs(3600);
    const QString expected = QStringLiteral("2026/09/01 10:00:00");
    QElapsedTimer clock;
    clock.start();
    for (int i = 0; i < histories; ++i) {
        const auto row = i % 2 ? lookup_latest_pass_time_for_wip_group(text, "G1")
                               : filter_route_for_wip_group(text, "G1", from, to);
        if (!row.matched || row.pass_time_text != expected)
            return 1;
    }
    QTextStream(stdout) << "histories,wall_ms\n" << histories << ',' << clock.elapsed() << Qt::endl;
    return 0;
}

int benchmark(const Options& options) {
    MockMesServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
        return 2;
    MesConfig config;
    config.server_ip = QStringLiteral("127.0.0.1");
    config.use_virtual_ip = false;
    config.port = server.serverPort();
    config.token_id.clear();
    config.secret_key.clear();
    MesApiService service(config);
    MesBatchRunner simple(&service);
    BatchCrossStationRunner cross(&service);
    const Batch jobs = prepare(options);
    QTextStream out(stdout);
    out << "round,mode,sns,items,concurrency,delay_ms,wall_ms,gap_ms,requests,peak,duplicates,"
           "private_kib,peak_working_kib,handles,valid\n";
    for (int i = 1; i <= options.rounds; ++i) {
        configure_server(server, options);
        Round round(options, simple, cross);
        const bool ok = round.run(jobs, simple, cross) && server.peak <= options.concurrency;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        const Resources mem = sample_resources();
        out << i << ',' << options.mode << ',' << options.sns << ',' << options.items
            << ',' << options.concurrency << ',' << options.delay << ',' << round.elapsed()
            << ',' << round.gap() << ',' << server.total << ',' << server.peak
            << ',' << server.duplicates() << ',' << mem.private_kib << ',' << mem.peak_kib
            << ',' << mem.handles << ',' << int(ok) << Qt::endl;
        if (!ok)
            return 1;
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    const auto args = app.arguments();
    if (args.size() == 4 && args[1] == "xlsx")
        return export_benchmark(args[2], args[3].toInt());
    if (args.size() == 3 && args[1] == "decode")
        return route_benchmark(args[2].toInt());
    if (args.size() != 7) {
        qCritical("Usage: Mes_For_Q_Benchmark <direct|routed|resolved|range|repeat|cross|failed|retry> sns items concurrency delay_ms rounds");
        qCritical("       Mes_For_Q_Benchmark xlsx file.xlsx rows");
        qCritical("       Mes_For_Q_Benchmark decode histories");
        return 2;
    }
    bool valid_delay = false;
    const Options options{args[1], args[2].toInt(), args[3].toInt(), args[4].toInt(),
                          args[5].toInt(&valid_delay), args[6].toInt()};
    const QStringList modes{"direct", "routed", "resolved", "range", "repeat", "cross", "failed", "retry"};
    if (!modes.contains(options.mode) || !valid_delay || options.delay < 0
        || options.sns < 1 || options.items < 1 || qint64(options.sns) * options.items > 1000000
        || options.rounds < 1 || options.concurrency < 1 || options.concurrency > 10)
        return 2;
    return benchmark(options);
}
