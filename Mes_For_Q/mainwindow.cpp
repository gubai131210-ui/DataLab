#include "mainwindow.h"

#include <QEvent>
#include <QFileOpenEvent>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , shell_(new MesShellWidget(this)) {
    setWindowTitle(QStringLiteral("MES_FOR_Q"));
    resize(1200, 820);
    setCentralWidget(shell_);
}

MainWindow::~MainWindow() = default;

void MainWindow::open_cross_station_profile(const QString& path) {
    if (shell_ != nullptr) {
        shell_->open_cross_station_profile(path);
    }
}

bool MainWindow::event(QEvent* event) {
    if (event->type() == QEvent::FileOpen) {
        auto* file_event = static_cast<QFileOpenEvent*>(event);
        open_cross_station_profile(file_event->file());
        return true;
    }
    return QMainWindow::event(event);
}
