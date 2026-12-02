#include <QByteArray>
#include <QTest>

#include "test_mes_api.cpp"
#undef main
#include "test_batch_cross_station.h"

namespace {

bool has_arg(int argc, char* argv[], const char* needle) {
    for (int index = 1; index < argc; ++index) {
        if (qstrcmp(argv[index], needle) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int argc, char* argv[]) {
    // Full MesApiTest suite can hit live/network paths and crash the process.
    // Prefer: Mes_For_Q_Tests.exe --suite=batch_cross
    const bool batch_only = has_arg(argc, argv, "--suite=batch_cross");
    const bool api_only = has_arg(argc, argv, "--suite=mes_api");

    int status = 0;
    if (!batch_only) {
        MesApiTest mes_api_test;
        status |= QTest::qExec(&mes_api_test, argc, argv);
    }
    if (!api_only) {
        BatchCrossStationTest batch_cross_station_test;
        // Strip suite selectors so Qt Test does not treat them as slot names.
        QByteArrayList filtered;
        filtered.reserve(argc);
        filtered.append(argv[0]);
        for (int index = 1; index < argc; ++index) {
            if (qstrcmp(argv[index], "--suite=batch_cross") == 0
                || qstrcmp(argv[index], "--suite=mes_api") == 0) {
                continue;
            }
            filtered.append(argv[index]);
        }
        QVector<char*> filtered_argv;
        filtered_argv.reserve(filtered.size());
        for (QByteArray& item : filtered) {
            filtered_argv.append(item.data());
        }
        status |= QTest::qExec(&batch_cross_station_test, filtered_argv.size(),
                               filtered_argv.data());
    }
    return status;
}
