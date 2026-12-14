#include "ui/analysis_commands.h"
#include "ui/analysis_setup_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSplitter>
#include <QToolButton>
#include <QPushButton>
#include <QSpinBox>
#include <QTest>

class AnalysisSetupDialogTest final : public QObject {
    Q_OBJECT

private slots:
    void inputSchemaCreatesTypedControls();
    void selectsInteractionPolicy();
    void switchesClassificationControls();
    void invalidSubmissionKeepsDialogOpen();
    void commandSchemaHasStableIdentifiers();
    void runButtonUsesAnalysisLabel();
    void columnSearchUsesVisibleMatchesWithoutRunning();
    void roleLimitsKeepTheOriginalColumn();
    void validationOpensAdvancedSettingsAndRestoresHelp();
};

void AnalysisSetupDialogTest::selectsInteractionPolicy()
{
    const auto* command = analysis_commands::find(QStringLiteral("gage_rr"));
    QVERIFY(command);
    datalab::application::AnalysisIntent intent;
    intent.roles["measurement"] = {0};
    intent.roles["part"] = {1};
    intent.roles["operator"] = {2};
    datalab::domain::AnalysisConfiguration config;
    QVERIFY(command->apply(config, intent).valid);
    QVERIFY(!config.msa.gage_keep_interaction);
    intent.inputs["gage_interaction"] = "keep";
    QVERIFY(command->apply(config, intent).valid);
    QVERIFY(config.msa.gage_keep_interaction);
    intent.inputs["gage_interaction"] = "unknown";
    QVERIFY(!command->apply(config, intent).valid);
}

void AnalysisSetupDialogTest::switchesClassificationControls()
{
    const auto* command = analysis_commands::find(QStringLiteral("discriminant"));
    QVERIFY(command);
    AnalysisSetupDialog dialog(command->dialog_title, {"Class", "Value", "Batch"});
    for (const auto& role : command->roles) {
        dialog.add_role(role);
    }
    for (const auto& input : command->inputs) {
        dialog.add_input(input);
    }
    auto* method = dialog.findChild<QComboBox*>(QStringLiteral("classification_method"));
    auto* batch = dialog.findChild<QListWidget*>(QStringLiteral("cv_batch"));
    auto* folds = dialog.findChild<QSpinBox*>(QStringLiteral("cv_folds"));
    auto* k = dialog.findChild<QSpinBox*>(QStringLiteral("cv_neighbors"));
    QVERIFY(method && batch && folds && k);
    dialog.show();
    QVERIFY(batch->isHidden() && folds->isHidden() && k->isHidden());
    method->setCurrentIndex(method->findData(QStringLiteral("compare")));
    QVERIFY(!batch->isHidden() && !folds->isHidden() && !k->isHidden());
    QCOMPARE(folds->value(), 5);
    method->setCurrentIndex(method->findData(QStringLiteral("gaussian_nb")));
    QVERIFY(!batch->isHidden() && !folds->isHidden() && k->isHidden());
    const int automatic = method->findData(QStringLiteral("knn_auto"));
    QVERIFY(automatic >= 0);
    method->setCurrentIndex(automatic);
    QVERIFY(!batch->isHidden() && !folds->isHidden() && k->isHidden());
    method->setCurrentIndex(method->findData(QStringLiteral("lda")));
    QVERIFY(batch->isHidden() && folds->isHidden() && k->isHidden());

    datalab::application::AnalysisIntent intent;
    intent.roles["response"] = {0};
    intent.roles["predictors"] = {1};
    intent.roles["cv_batch"] = {2};
    datalab::domain::AnalysisConfiguration config;
    QVERIFY(command->apply(config, intent).valid);
    QVERIFY(!config.discriminant.batch_column);
    intent.inputs["classification_method"] = "knn_auto";
    QVERIFY(command->apply(config, intent).valid);
    QCOMPARE(config.discriminant.method, std::string("knn_auto"));
    QVERIFY(config.discriminant.batch_column && *config.discriminant.batch_column == 2);
    intent.inputs["classification_method"] = "compare";
    QVERIFY(command->apply(config, intent).valid);
    QVERIFY(config.discriminant.batch_column && *config.discriminant.batch_column == 2);
    intent.roles["predictors"] = {1, 2};
    QVERIFY(!command->apply(config, intent).valid);
    intent.roles["predictors"] = {0};
    QVERIFY(!command->apply(config, intent).valid);
}

void AnalysisSetupDialogTest::inputSchemaCreatesTypedControls()
{
    AnalysisSetupDialog dialog(QStringLiteral("测试"), {QStringLiteral("C1  Value")});
    analysis_commands::InputSpec number{
        QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("95")};
    analysis_commands::InputSpec integer{
        QStringLiteral("periods"), QStringLiteral("预测期数"), QStringLiteral("3")};
    dialog.add_input(number);
    dialog.add_input(integer);
    QCOMPARE(dialog.line_text(QStringLiteral("confidence")), QStringLiteral("95"));
    QCOMPARE(dialog.line_int(QStringLiteral("periods")), std::optional<int>{3});
    QVERIFY(dialog.findChild<QDoubleSpinBox*>(QStringLiteral("confidence")) != nullptr);
    QVERIFY(dialog.findChild<QSpinBox*>(QStringLiteral("periods")) != nullptr);
    QVERIFY(dialog.findChild<QDoubleSpinBox*>(QStringLiteral("confidence"))->minimumHeight() >= 34);
}

void AnalysisSetupDialogTest::invalidSubmissionKeepsDialogOpen()
{
    AnalysisSetupDialog dialog(QStringLiteral("测试"), {QStringLiteral("C1  Value")});
    dialog.add_role(QStringLiteral("variables"), QStringLiteral("变量"), false, false);
    bool called = false;
    dialog.set_accept_validator([&called](QString* title, QString* message) {
        called = true;
        *title = QStringLiteral("参数错误");
        *message = QStringLiteral("请修正输入。");
        return false;
    });
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const auto* buttons = dialog.findChild<QDialogButtonBox*>();
    QVERIFY(buttons != nullptr);
    QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
    QVERIFY(!called);
    QVERIFY(dialog.isVisible());
    QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("error_banner"))->isVisible());
    dialog.close();
}

void AnalysisSetupDialogTest::commandSchemaHasStableIdentifiers()
{
    QVERIFY(!analysis_commands::all().empty());
    for (const auto& command : analysis_commands::all()) {
        QVERIFY2(!command.id.isEmpty(), "analysis command id must not be empty");
        for (const auto& role : command.roles) {
            QVERIFY2(!role.id.isEmpty(), "analysis role id must not be empty");
        }
        for (const auto& input : command.inputs) {
            QVERIFY2(!input.id.isEmpty(), "analysis input id must not be empty");
        }
        if (command.id == QStringLiteral("imr")
            || command.id == QStringLiteral("xbar_r")
            || command.id == QStringLiteral("ewma")
            || command.id == QStringLiteral("cusum")) {
            bool has_tests = false;
            for (const auto& input : command.inputs) {
                if (input.id == QStringLiteral("tests")) {
                    has_tests = true;
                    QCOMPARE(input.kind, analysis_commands::InputKind::special_cause_tests);
                }
            }
            QVERIFY(has_tests);
        }
    }
}

void AnalysisSetupDialogTest::columnSearchUsesVisibleMatchesWithoutRunning()
{
    AnalysisSetupDialog dialog(QStringLiteral("相关分析"),
        {QStringLiteral("C1 A 温度"), QStringLiteral("C2 B 温度"), QStringLiteral("C3 B 转速")});
    dialog.add_role(QStringLiteral("variables"), QStringLiteral("测量列"), true, false);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto* search = dialog.findChild<QLineEdit*>(QStringLiteral("column_search"));
    auto* list = dialog.findChild<QListWidget*>(QStringLiteral("available_columns"));
    auto* matches = dialog.findChild<QLabel*>(QStringLiteral("column_match_count"));
    auto* splitter = dialog.findChild<QSplitter*>(QStringLiteral("analysis_setup_splitter"));
    QVERIFY(search && list && matches && splitter);
    QCOMPARE(splitter->count(), 2);
    QVERIFY(!splitter->childrenCollapsible());
    list->setCurrentRow(0);
    search->setFocus();
    search->setText(QStringLiteral("  温度   b "));
    QVERIFY(!list->item(0)->isSelected());
    QCOMPARE(matches->text(), QStringLiteral("1 / 3"));
    QTest::keyClick(search, Qt::Key_Return);
    QCOMPARE(dialog.role_indices(QStringLiteral("variables")), QList<int>({1}));
    search->setText(QStringLiteral("不存在"));
    QTest::keyClick(search, Qt::Key_Return);
    QVERIFY(dialog.isVisible());
    QTest::keyClick(search, Qt::Key_Escape);
    QVERIFY(search->text().isEmpty());
    QVERIFY(dialog.isVisible());
    search->setText(QStringLiteral("转速"));
    QTest::keyClick(search, Qt::Key_Down);
    QCOMPARE(list->currentRow(), 2);
    QTest::keyClick(list, Qt::Key_Return);
    QCOMPARE(dialog.role_indices(QStringLiteral("variables")), QList<int>({1, 2}));
    auto* role = dialog.findChild<QListWidget*>(QStringLiteral("variables"));
    QVERIFY(role);
    role->selectAll();
    QTest::keyClick(role, Qt::Key_Delete);
    QVERIFY(dialog.role_indices(QStringLiteral("variables")).isEmpty());
    QVERIFY(dialog.isVisible());
}

void AnalysisSetupDialogTest::roleLimitsKeepTheOriginalColumn()
{
    AnalysisSetupDialog dialog(QStringLiteral("量具"), {"C1", "C2", "C3"});
    dialog.add_role(QStringLiteral("measurement"), QStringLiteral("测量值"), false, false);
    auto* list = dialog.findChild<QListWidget*>(QStringLiteral("available_columns"));
    QVERIFY(list);
    list->setCurrentRow(0);
    QTest::keyClick(list, Qt::Key_Return);
    list->clearSelection();
    list->item(1)->setSelected(true);
    list->item(2)->setSelected(true);
    QTest::keyClick(list, Qt::Key_Return);
    QCOMPARE(dialog.role_indices(QStringLiteral("measurement")), QList<int>({0}));
    auto* error = dialog.findChild<QLabel*>(QStringLiteral("error_banner"));
    QVERIFY(error && error->text().contains(QStringLiteral("测量值")));
}

void AnalysisSetupDialogTest::validationOpensAdvancedSettingsAndRestoresHelp()
{
    AnalysisSetupDialog dialog(QStringLiteral("高级选项"), {});
    analysis_commands::InputSpec spec{QStringLiteral("custom_value"),
                                     QStringLiteral("参数"), QStringLiteral("1")};
    spec.advanced = true;
    spec.help = QStringLiteral("原始提示");
    QWidget* field = dialog.add_input(spec);
    auto* toggle = dialog.findChild<QToolButton*>(QStringLiteral("advanced_toggle"));
    QVERIFY(field && toggle && !toggle->isChecked());
    dialog.set_field_error(spec.id, QStringLiteral("错误"));
    QVERIFY(toggle->isChecked());
    QVERIFY(field->property("validationError").toBool());
    dialog.clear_errors();
    QCOMPARE(field->toolTip(), spec.help);
}

void AnalysisSetupDialogTest::runButtonUsesAnalysisLabel()
{
    AnalysisSetupDialog dialog(QStringLiteral("测试"), {QStringLiteral("C1  Value")});
    const auto* buttons = dialog.findChild<QDialogButtonBox*>();
    QVERIFY(buttons != nullptr);
    QVERIFY(buttons->button(QDialogButtonBox::Ok) != nullptr);
    QCOMPARE(buttons->button(QDialogButtonBox::Ok)->text(), QStringLiteral("运行分析"));
    QVERIFY(buttons->button(QDialogButtonBox::Cancel) != nullptr);
    QCOMPARE(buttons->button(QDialogButtonBox::Cancel)->text(), QStringLiteral("取消"));
    QVERIFY(dialog.findChild<QPushButton*>(QStringLiteral("run_button")) != nullptr);
}

QTEST_MAIN(AnalysisSetupDialogTest)
#include "analysis_setup_dialog_test.moc"
