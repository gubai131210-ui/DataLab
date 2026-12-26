#include "ui/mes_tool_dialog.h"

#include "domain/column_extract.h"
#include "infrastructure/project_repository.h"
#include "mes/mes_api_service.h"
#include "mes/cross_station_profile.h"
#include "ui/batch_cross_station_page.h"
#include "ui/batch_query_page.h"
#include "ui/mainwindow.h"
#include "ui/mes_shell_widget.h"
#include "ui/worksheet_model.h"
#include "../Mes_For_Q/tests/mock_mes_server.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>

class MesToolDialogTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
        QVERIFY(server_.listen(QHostAddress::LocalHost, 0));
    }

    void import_result_data() {
        QTest::addColumn<bool>("modal");
        QTest::newRow("modal host") << true;
        QTest::newRow("persistent window") << false;
    }

    void import_result() {
        QFETCH(bool, modal);
        server_.reset();
        server_.behavior = mock_mes_behavior();
        server_.latency_ms = 80;
        datalab::ui::MesToolDialog dialog;
        dialog.setModal(modal);
        dialog.show();
        auto* shell = dialog.findChild<MesShellWidget*>();
        QVERIFY(shell);
        QVERIFY(use_loopback(*shell));
        auto* page = shell->batch_page();
        QVERIFY(page);
        start_query(page);
        QVERIFY(shell->has_running_query());
        check_close(dialog, modal);
        QTRY_VERIFY_WITH_TIMEOUT(!shell->has_running_query(), 10000);
        QCOMPARE(server_.total, 2);
        QVERIFY(page->has_importable_results());
        if (modal) {
            emit page->import_to_workspace_requested();
            QVERIFY(!shell->isEnabled());
            dialog.reject();
            QTRY_VERIFY_WITH_TIMEOUT(!dialog.findChild<QFutureWatcherBase*>(), 10000);
            QCOMPARE(dialog.result(), QDialog::Rejected);
            QVERIFY(!dialog.imported_table());
            QVERIFY(shell->isEnabled());
            dialog.show();
        }
        verify_import(dialog, *page, modal);
    }

    void replacing_a_project_saves_only_the_new_worksheet() {
        const int rows = qEnvironmentVariableIntValue("DATALAB_MES_INTEGRATION_ROWS") == 100000
            ? 100000 : 2;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto old_path = dir.filePath("原项目.dlab");
        const auto new_path = dir.filePath("导入结果.dlab");
        datalab::infrastructure::ProjectRepository repository;
        auto original = old_table("上一张表");
        QString error;
        QVERIFY2(repository.save(old_path, original, {}, {}, {{old_table("历史附表"), {}}}, &error),
                 qPrintable(error));
        server_.reset();
        server_.behavior = mock_mes_behavior();
        server_.latency_ms = rows == 2 ? 20 : 0;
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* model = window.findChild<WorksheetModel*>();
        auto* mes = window.findChild<QAction*>("open_mes_tools");
        QVERIFY(model && mes && mes->isEnabled());
        use_file_dialog(window, "open", old_path);
        QTRY_VERIFY_WITH_TIMEOUT(model->table().name == original.name, 5000);
        QElapsedTimer clock;
        clock.start();
        QTimer::singleShot(0, &window, [this, rows] { import_active_dialog(rows); });
        mes->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(model->table().name == "MES_GetSnInfo", rows == 2 ? 15000 : 600000);
        const auto imported_ms = clock.restart();
        QCOMPARE(server_.total, rows);
        QCOMPARE(server_.duplicates(), 0);
        use_file_dialog(window, "save", new_path);
        verify_saved_project(repository, new_path, model->table(), rows);
        qInfo() << "MES project round trip" << rows << "requests, peak" << server_.peak
                << "query and import ms" << imported_ms << "save and verify ms" << clock.elapsed();
    }

private:
    static QString input_sn(int row, int rows) {
        if (rows == 2)
            return row == 0 ? QStringLiteral("AA") : QStringLiteral("BB");
        return QStringLiteral("%1").arg(row + 1, 12, 10, QLatin1Char('0'));
    }

    static void verify_saved_project(datalab::infrastructure::ProjectRepository& repository,
                                     const QString& path, const datalab::domain::DataTable& source,
                                     int rows) {
        QString error;
        datalab::domain::DataTable loaded;
        std::vector<datalab::domain::CleaningOperation> cleaning;
        std::vector<datalab::domain::OutputPage> pages;
        std::vector<datalab::infrastructure::ProjectWorksheet> others;
        QVERIFY2(repository.load(path, &loaded, &cleaning, &pages, &others, &error),
                 qPrintable(error));
        QVERIFY(cleaning.empty() && pages.empty() && others.empty());
        QCOMPARE(loaded.name, std::string("MES_GetSnInfo"));
        QCOMPARE(loaded.columns, source.columns);
        QCOMPARE(loaded.rows, source.rows);
        QCOMPARE(loaded.rows.size(), static_cast<std::size_t>(rows));
        QVERIFY(datalab::domain::validate_data_table_contract(loaded).empty());
        for (int i = 0; i < rows; ++i) {
            const auto expected = input_sn(i, rows).toStdString();
            const auto& row = loaded.rows.at(i);
            QVERIFY(row.size() >= 2);
            QCOMPARE(row[0], expected);
            QCOMPARE(row[1], "INT-" + expected);
        }
    }

private slots:
    void previous_measurements_need_confirmation_before_slim_import() {
        server_.reset();
        server_.latency_ms = 5;
        server_.behavior = [](const QString& type, const QString&) {
            return MockMesReply{200, type == "TEST_VALUE_QUERY"
                ? mock_mes_ok("12.3}20}1") : mock_mes_fail("FAIL:route unavailable")};
        };
        datalab::ui::MesToolDialog dialog;
        auto* shell = dialog.findChild<MesShellWidget*>();
        QVERIFY(shell && use_loopback(*shell));
        auto* page = shell->batch_cross_station_page();
        QVERIFY(page);
        QTemporaryDir dir;
        CrossStationProfile profile;
        profile.tasks = {{"L1", "G1", "T1", "S1"}};
        QString error;
        const auto path = dir.filePath("retry.mesxq");
        QVERIFY(save_cross_station_profile(path, profile, &error));
        QVERIFY(page->open_profile_file(path, false, &error));
        page->findChild<QTextEdit*>()->setPlainText("SN1");
        QVERIFY(QMetaObject::invokeMethod(page, "start_query"));
        QTRY_VERIFY_WITH_TIMEOUT(!page->is_running(), 10000);
        server_.behavior = mock_mes_behavior([](const QString&, const QString&) { return true; });
        QVERIFY(QMetaObject::invokeMethod(page, "retry_unfinished"));
        QTRY_VERIFY_WITH_TIMEOUT(!page->is_running(), 5000);
        QCOMPARE(page->previous_measurement_count(), 1);
        bool warned = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!prompt)
                return;
            warned = prompt->text().contains(QStringLiteral("上次读数"))
                && prompt->defaultButton() == prompt->button(QMessageBox::No);
            prompt->reject();
        });
        emit page->import_to_workspace_requested();
        QVERIFY(warned);
        QVERIFY(!dialog.findChild<QFutureWatcherBase*>());
        QVERIFY(!dialog.imported_table());
    }

private:
    bool use_loopback(MesShellWidget& shell) {
        auto* service = shell.findChild<MesApiService*>(QString{}, Qt::FindDirectChildrenOnly);
        if (!service)
            return false;
        MesConfig config;
        config.server_ip = QStringLiteral("127.0.0.1");
        config.port = server_.serverPort();
        config.use_virtual_ip = false;
        config.token_id.clear();
        config.secret_key.clear();
        service->set_config(config);
        return true;
    }

    static datalab::domain::DataTable old_table(const std::string& name) {
        datalab::domain::DataTable table;
        table.name = name;
        table.columns = {"D"};
        table.rows = {{"23"}, {"14"}};
        datalab::domain::populate_data_table_contract(table);
        return table;
    }

    static void use_file_dialog(MainWindow& window, const QString& command, const QString& path) {
        auto* action = window.findChild<QAction*>(command);
        QVERIFY(action && action->isEnabled());
        // QFileDialog populates its directory asynchronously. An early accept
        // can be ignored while the file model is still loading.
        QTimer choose;
        connect(&choose, &QTimer::timeout, &choose, [path] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!picker || !picker->isVisible())
                return;
            if (picker->directory().absolutePath() != QFileInfo(path).absolutePath())
                picker->setDirectory(QFileInfo(path).absolutePath());
            // A focused Save editor can ignore selectFile() when the file
            // does not exist yet. Fill the test dialog just as a user would.
            if (auto* entry = picker->findChild<QLineEdit*>("fileNameEdit"))
                entry->setText(QFileInfo(path).fileName());
            else
                picker->selectFile(path);
            if (picker->selectedFiles().value(0) != path)
                return;
            static_cast<QDialog*>(picker)->accept();
        });
        choose.start(40);
        QTimer::singleShot(10000, &choose, [] {
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                dialog->reject();
                QFAIL("File selection did not complete within 10 seconds");
            }
        });
        action->trigger();
    }

    void import_active_dialog(int rows) {
        for (auto* widget : QApplication::topLevelWidgets()) {
            auto* dialog = qobject_cast<datalab::ui::MesToolDialog*>(widget);
            if (!dialog || !dialog->isVisible())
                continue;
            auto* shell = dialog->findChild<MesShellWidget*>();
            QVERIFY(shell && use_loopback(*shell));
            auto* page = shell->batch_page();
            QVERIFY(page);
            connect(page, &BatchQueryPage::running_changed, dialog, [page, dialog](bool busy) {
                if (busy)
                    return;
                if (!dialog->isModal()) {
                    // Materialization runs on a worker. The question can open several event loops later.
                    auto* confirm = new QTimer(dialog);
                    connect(confirm, &QTimer::timeout, dialog, [confirm] {
                        auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                        if (!prompt || prompt->windowTitle() != QStringLiteral("导入 MES 数据"))
                            return;
                        confirm->stop();
                        confirm->deleteLater();
                        for (auto* button : prompt->buttons()) {
                            if (button->text() == QStringLiteral("替换当前项目")) {
                                button->click();
                                return;
                            }
                        }
                        prompt->reject();
                    });
                    confirm->start(10);
                    QTimer::singleShot(10000, confirm, &QObject::deleteLater);
                }
                emit page->import_to_workspace_requested();
            });
            start_query(page, rows);
            return;
        }
        QFAIL("MES window not found");
    }

    static void start_query(BatchQueryPage* page, int rows = 2) {
        auto* selector = page->findChild<QComboBox*>();
        auto* input = page->findChild<QTextEdit*>();
        QVERIFY(selector && input);
        const auto index = selector->findData(QStringLiteral("GetSnInfo"));
        QVERIFY(index >= 0);
        selector->setCurrentIndex(index);
        if (rows > 2) {
            auto* concurrency = page->findChild<QLineEdit*>("batchConcurrency");
            QVERIFY(concurrency);
            concurrency->setText("10");
        }
        QStringList sns;
        sns.reserve(rows + 1);
        for (int i = 0; i < rows; ++i)
            sns.append(input_sn(i, rows));
        sns.append(input_sn(0, rows));
        input->setPlainText(sns.join(QLatin1Char('\n')));
        QVERIFY(QMetaObject::invokeMethod(page, "start_batch_query"));
    }

    static void check_close(QDialog& dialog, bool modal) {
        bool prompted = false;
        QObject scope;
        if (modal) {
            QTimer::singleShot(0, &scope, [&] {
                if (auto* popup = dialog.findChild<QMessageBox*>()) {
                    prompted = true;
                    popup->reject();
                }
            });
        }
        dialog.reject();
        QCOMPARE(prompted, modal);
        QCOMPARE(dialog.isVisible(), modal);
        if (!modal)
            dialog.show();
    }

    static void verify_import(datalab::ui::MesToolDialog& dialog, BatchQueryPage& page, bool modal) {
        std::optional<datalab::domain::DataTable> captured;
        int deliveries = 0;
        QObject scope;
        connect(&dialog, &datalab::ui::MesToolDialog::table_import_requested,
                &scope, [&](const auto& table) {
            ++deliveries;
            captured = table;
        });
        emit page.import_to_workspace_requested();
        emit page.import_to_workspace_requested();
        QTRY_VERIFY_WITH_TIMEOUT(captured || dialog.result() == QDialog::Accepted, 10000);
        QCOMPARE(deliveries, modal ? 0 : 1);
        QCOMPARE(dialog.isVisible(), !modal);
        if (modal)
            captured = dialog.imported_table();
        QVERIFY(captured);
        QVERIFY(!dialog.imported_table());
        QVERIFY(datalab::domain::validate_data_table_contract(*captured).empty());
        QCOMPARE(captured->rows.size(), std::size_t{2});
        QCOMPARE(captured->rows[0][0], std::string("AA"));
        QCOMPARE(captured->rows[0][1], std::string("INT-AA"));
        QCOMPARE(captured->rows[1][1], std::string("INT-BB"));
    }

    MockMesServer server_;
};

QTEST_MAIN(MesToolDialogTest)
#include "mes_tool_dialog_test.moc"
