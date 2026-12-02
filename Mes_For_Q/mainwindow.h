#pragma once

#include "ui/mes_shell_widget.h"

#include <QMainWindow>

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void open_cross_station_profile(const QString& path);

protected:
    bool event(QEvent* event) override;

private:
    MesShellWidget* shell_ = nullptr;
};
