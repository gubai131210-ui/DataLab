#include "mainwindow.h"

#include "file_association_win.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    a.setWindowIcon(QIcon(QStringLiteral(":/icons/Q_MES.ico")));
    set_mesxq_file_association_enabled(true);
    register_mesxq_file_association();

    MainWindow w;
    w.setWindowIcon(QIcon(QStringLiteral(":/icons/Q_MES.ico")));
    w.show();

    const QString profile_path = parse_open_profile_argument(a.arguments());
    if (!profile_path.isEmpty()) {
        w.open_cross_station_profile(profile_path);
    }

    return QApplication::exec();
}
