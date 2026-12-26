#include <QApplication>
#include <QByteArray>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include "test_mes_api.cpp"
#undef main
#include "test_batch_cross_station.h"
#include "test_offline_mes.h"
#include "test_ui_pages.h"

namespace {

constexpr const char* kSuiteSelectors[] = {"--suite=mes_api", "--suite=batch_cross",
                                           "--suite=offline", "--suite=ui"};

bool has_arg(int argc, char* argv[], const char* needle) {
    for (int index = 1; index < argc; ++index) {
        if (qstrcmp(argv[index], needle) == 0) {
            return true;
        }
    }
    return false;
}

bool is_suite_selector(const char* arg) {
    for (const char* selector : kSuiteSelectors) {
        if (qstrcmp(arg, selector) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

// Usage: Mes_For_Q_Tests.exe [--suite=mes_api] [--suite=batch_cross] [--suite=offline]
//                            [--suite=ui]
// No selector runs everything. None of the suites contacts a real MES server; the
// offline and ui suites talk to an in-process mock on 127.0.0.1.
int main(int argc, char* argv[]) {
    // The ui suite builds real pages; keep them off the screen unless asked otherwise.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    // Pages remember folders in QSettings; keep that out of the user's real settings.
    QTemporaryDir settings_dir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir.path());
    QCoreApplication::setOrganizationName(QStringLiteral("Mes_For_Q_Tests"));

    bool any_selected = false;
    for (int index = 1; index < argc; ++index) {
        any_selected = any_selected || is_suite_selector(argv[index]);
    }
    const auto selected = [&](const char* selector) {
        return !any_selected || has_arg(argc, argv, selector);
    };

    // Strip suite selectors so Qt Test does not treat them as slot names.
    QByteArrayList filtered;
    filtered.append(argv[0]);
    for (int index = 1; index < argc; ++index) {
        if (!is_suite_selector(argv[index])) {
            filtered.append(argv[index]);
        }
    }
    QVector<char*> filtered_argv;
    for (QByteArray& item : filtered) {
        filtered_argv.append(item.data());
    }

    int status = 0;
    if (selected("--suite=mes_api")) {
        MesApiTest mes_api_test;
        status |= QTest::qExec(&mes_api_test, filtered_argv.size(), filtered_argv.data());
    }
    if (selected("--suite=batch_cross")) {
        BatchCrossStationTest batch_cross_station_test;
        status |= QTest::qExec(&batch_cross_station_test, filtered_argv.size(),
                               filtered_argv.data());
    }
    if (selected("--suite=offline")) {
        OfflineMesTest offline_mes_test;
        status |= QTest::qExec(&offline_mes_test, filtered_argv.size(), filtered_argv.data());
    }
    if (selected("--suite=ui")) {
        UiPagesTest ui_pages_test;
        status |= QTest::qExec(&ui_pages_test, filtered_argv.size(), filtered_argv.data());
    }
    return status;
}
