#pragma once

#include "ui/app_ui_tr.h"

#include <QApplication>
#include <QDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QProgressBar>
#include <QThread>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <cstddef>
#include <utility>

namespace analysis_commands {

// The caller lends a read-only worksheet for the duration of this call.
// A modal wait keeps the UI painting without permitting edits or a second run.
template<class Work>
auto run_monitoring_work(std::size_t rows, Work work)
{
    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (rows < 2'000 || !app || QThread::currentThread() != app->thread()) return work();

    class BusyDialog final : public QDialog {
    public:
        void reject() override {}  // No partial model or segmentation is safe to publish.
    };
    BusyDialog busy;
    busy.setObjectName("monitoring_progress");
    busy.setWindowTitle(QStringLiteral("DataLab"));
    busy.setWindowFlag(Qt::WindowCloseButtonHint, false);
    busy.setMinimumWidth(320);
    auto* layout = new QVBoxLayout(&busy);
    layout->addWidget(new QLabel(datalab::ui::ui_tr("正在计算，请稍候…"), &busy));
    auto* progress = new QProgressBar(&busy);
    progress->setRange(0, 0);
    layout->addWidget(progress);

    QFutureWatcher<decltype(work())> watcher;
    QObject::connect(&watcher, &QFutureWatcherBase::finished, &busy, &QDialog::accept);
    auto result = QtConcurrent::run(std::move(work));
    watcher.setFuture(result);
    if (!result.isFinished()) busy.exec();
    result.waitForFinished();
    return result.takeResult();
}

}  // namespace analysis_commands
