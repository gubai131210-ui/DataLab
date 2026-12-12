#include "ui/input_option_catalog.h"

#include "application/analysis_intent.h"
#include "domain/quality_types.h"
#include "ui/analysis_commands.h"

#include <QComboBox>
#include <QSet>
#include <QtTest>

class G7InputPresetTrackTest final : public QObject {
    Q_OBJECT

private slots:
    void catalogLoadsWithoutDuplicateIds();
    void catalogEveryOptionHasBilingualLabel();
    void catalogRejectUnknownOptionSetId();
    void catalogValidateRejectsUnknownMachineValue();
    void catalogValidateAcceptsKnownMachineValue();
    void catalogValidateAcceptsEmptyFriedmanPosthoc();
    void makeChoiceComboSetsCorrectCount();
    void makeChoiceComboDefaultSelection();
    void makeChoiceComboUnknownSetReturnsNull();
    void catalogHasAtLeastTwentyFiveOptionSets();
    void catalogVersionAndReviewDatePresent();
    void normalityMethodSetHasExpectedChoices();
    void hypothesisAlternativeSetHasThreeChoices();
    void specialCauseRulePolicySetMatchesPlan();
    void bootstrapCiMethodSetHasPercentileAndBca();
    void dedicatedCoxTiesMethodComboMatchesCatalog();
    void dedicatedClusterLinkageComboMatchesCatalog();
    void dedicatedMosaicMeasureComboMatchesCatalog();
    void dedicatedDoeOptimizationGoalComboMatchesCatalog();

    void normalityTestApplyRejectsInvalidMethod();
    void outlierTestApplyRejectsInvalidMethod();
    void varianceTestMethodApplyRejectsUnknown();
    void normalityTestIntentRoundTripRyanJoiner();

    void correlogramApplyRejectsInvalidMethod();
    void seasonalForecastingApplyRejectsInvalidTrend();

    void dedicatedDotplotLayoutComboMatchesCatalog();
    void cartTreeApplyRejectsInvalidTask();

    void pcaApplyRejectsInvalidMode();
    void reliabilityApplyRejectsInvalidModel();
    void nonnormalCapabilityApplyRejectsInvalidDistribution();

    void nonlinearRegressionApplyRejectsInvalidModel();
    void hotellingApplyRejectsInvalidPhase();

    void correlationApplyRejectsInvalidPartial();
    void trendAnalysisApplyRejectsInvalidMannKendall();
};

namespace {

datalab::application::AnalysisIntent make_intent(
    const QString& command_id,
    const QHash<QString, QString>& inputs = {})
{
    datalab::application::AnalysisIntent intent;
    intent.command_id = command_id.toStdString();
    for (auto it = inputs.constBegin(); it != inputs.constEnd(); ++it) {
        intent.inputs[it.key().toStdString()] = it.value().toStdString();
    }
    return intent;
}

}  // namespace

void G7InputPresetTrackTest::catalogLoadsWithoutDuplicateIds()
{
    const InputOptionCatalog catalog =
        InputOptionCatalogLoader::load_from_resource(QStringLiteral(":/ui/input_option_catalog.json"));
    QSet<QString> ids;
    for (const InputOptionSet& set : catalog.option_sets) {
        QVERIFY2(!set.id.isEmpty(), "empty option_set id");
        QVERIFY2(!ids.contains(set.id), qPrintable(set.id));
        ids.insert(set.id);
    }
}

void G7InputPresetTrackTest::catalogEveryOptionHasBilingualLabel()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    for (const InputOptionSet& set : catalog.option_sets) {
        QVERIFY2(!set.label_zh.isEmpty(), qPrintable(set.id));
        QVERIFY2(!set.label_en.isEmpty(), qPrintable(set.id));
        for (const InputOptionChoice& choice : set.choices) {
            QVERIFY2(!choice.label_zh.isEmpty(), qPrintable(set.id));
            QVERIFY2(!choice.label_en.isEmpty(), qPrintable(set.id));
        }
    }
}

void G7InputPresetTrackTest::catalogRejectUnknownOptionSetId()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(!InputOptionCatalogLoader::contains(catalog, QStringLiteral("not_a_real_set")));
    QVERIFY(!InputOptionCatalogLoader::find_set(catalog, QStringLiteral("not_a_real_set")).has_value());
}

void G7InputPresetTrackTest::catalogValidateRejectsUnknownMachineValue()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(!InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("normality_method"), QStringLiteral("foo")));
    QVERIFY(!InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("bootstrap_ci_method"), QStringLiteral("jackknife")));
}

void G7InputPresetTrackTest::catalogValidateAcceptsKnownMachineValue()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("normality_method"), QStringLiteral("anderson_darling")));
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("correlation_method"), QStringLiteral("spearman")));
}

void G7InputPresetTrackTest::catalogValidateAcceptsEmptyFriedmanPosthoc()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("friedman_posthoc"), QString()));
}

void G7InputPresetTrackTest::makeChoiceComboSetsCorrectCount()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("proportion_ci_method"));
    QVERIFY(set.has_value());
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("proportion_ci_method"), QString(), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), set->choices.size());
    delete combo;
}

void G7InputPresetTrackTest::makeChoiceComboDefaultSelection()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("normality_method"), QStringLiteral("ryan_joiner"), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->currentData().toString(), QStringLiteral("ryan_joiner"));
    delete combo;
}

void G7InputPresetTrackTest::makeChoiceComboUnknownSetReturnsNull()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("missing_set"), QString(), nullptr);
    QVERIFY(combo == nullptr);
}

void G7InputPresetTrackTest::catalogHasAtLeastTwentyFiveOptionSets()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(catalog.option_sets.size() >= 25);
    QString error;
    QVERIFY2(InputOptionCatalogLoader::validate(catalog, &error), qPrintable(error));
}

void G7InputPresetTrackTest::catalogVersionAndReviewDatePresent()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(!catalog.catalog_version.isEmpty());
    QVERIFY(!catalog.last_reviewed.isEmpty());
}

void G7InputPresetTrackTest::normalityMethodSetHasExpectedChoices()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("normality_method"));
    QVERIFY(set.has_value());
    QCOMPARE(set->choices.size(), 2);
    QCOMPARE(set->default_value, QStringLiteral("anderson_darling"));
}

void G7InputPresetTrackTest::hypothesisAlternativeSetHasThreeChoices()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("hypothesis_alternative"));
    QVERIFY(set.has_value());
    QCOMPARE(set->choices.size(), 3);
}

void G7InputPresetTrackTest::specialCauseRulePolicySetMatchesPlan()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("special_cause_rule_policy"), QStringLiteral("all_applicable")));
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("special_cause_rule_policy"), QStringLiteral("minitab_like")));
}

void G7InputPresetTrackTest::bootstrapCiMethodSetHasPercentileAndBca()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("bootstrap_ci_method"), QStringLiteral("percentile")));
    QVERIFY(InputOptionCatalogLoader::is_valid(
        catalog, QStringLiteral("bootstrap_ci_method"), QStringLiteral("bca")));
}

void G7InputPresetTrackTest::dedicatedCoxTiesMethodComboMatchesCatalog()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("cox_ties_method"));
    QVERIFY(set.has_value());
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("cox_ties_method"), QStringLiteral("efron"), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), set->choices.size());
    QCOMPARE(combo->currentData().toString(), QStringLiteral("efron"));
    delete combo;
}

void G7InputPresetTrackTest::dedicatedClusterLinkageComboMatchesCatalog()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("cluster_linkage"));
    QVERIFY(set.has_value());
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("cluster_linkage"), QStringLiteral("complete"), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), set->choices.size());
    QCOMPARE(combo->currentData().toString(), QStringLiteral("complete"));
    delete combo;
}

void G7InputPresetTrackTest::dedicatedMosaicMeasureComboMatchesCatalog()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("mosaic_measure"));
    QVERIFY(set.has_value());
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("mosaic_measure"), QStringLiteral("count"), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), set->choices.size());
    QCOMPARE(combo->currentData().toString(), QStringLiteral("count"));
    delete combo;
}

void G7InputPresetTrackTest::dedicatedDoeOptimizationGoalComboMatchesCatalog()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("doe_optimization_goal"));
    QVERIFY(set.has_value());
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("doe_optimization_goal"), QStringLiteral("maximize"), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), set->choices.size());
    QCOMPARE(combo->currentData().toString(), QStringLiteral("maximize"));
    delete combo;
}

void G7InputPresetTrackTest::normalityTestApplyRejectsInvalidMethod()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("normality_test"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("normality_test"),
        {{QStringLiteral("method"), QStringLiteral("not_a_method")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
    QVERIFY(!result.error_message.isEmpty());
}

void G7InputPresetTrackTest::outlierTestApplyRejectsInvalidMethod()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("outlier_test"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("outlier_test"),
        {{QStringLiteral("method"), QStringLiteral("invalid")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::varianceTestMethodApplyRejectsUnknown()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("variance_test"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("variance_test"),
        {{QStringLiteral("method"), QStringLiteral("unknown_method")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::normalityTestIntentRoundTripRyanJoiner()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("normality_test"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    auto intent = make_intent(
        QStringLiteral("normality_test"),
        {{QStringLiteral("method"), QStringLiteral("ryan_joiner")}});
    intent.roles["variables"] = {0};
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(result.valid);
    QCOMPARE(QString::fromStdString(configuration.inference.normality_method),
             QStringLiteral("ryan_joiner"));
}

void G7InputPresetTrackTest::correlogramApplyRejectsInvalidMethod()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("correlogram"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("correlogram"),
        {{QStringLiteral("method"), QStringLiteral("kendall")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::seasonalForecastingApplyRejectsInvalidTrend()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("seasonal_forecasting"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("seasonal_forecasting"),
        {{QStringLiteral("trend"), QStringLiteral("exponential")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::dedicatedDotplotLayoutComboMatchesCatalog()
{
    const InputOptionCatalog catalog = InputOptionCatalogLoader::instance();
    const std::optional<InputOptionSet> set =
        InputOptionCatalogLoader::find_set(catalog, QStringLiteral("dotplot_layout"));
    QVERIFY(set.has_value());
    QComboBox* combo = InputOptionCatalogLoader::make_choice_combo(
        catalog, QStringLiteral("dotplot_layout"), QStringLiteral("simple"), nullptr);
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), set->choices.size());
    delete combo;
}

void G7InputPresetTrackTest::cartTreeApplyRejectsInvalidTask()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("cart_tree"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("cart_tree"),
        {{QStringLiteral("task"), QStringLiteral("clustering")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::pcaApplyRejectsInvalidMode()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("pca"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("pca"),
        {{QStringLiteral("mode"), QStringLiteral("correlation")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::reliabilityApplyRejectsInvalidModel()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("reliability"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("reliability"),
        {{QStringLiteral("model"), QStringLiteral("gamma")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::nonnormalCapabilityApplyRejectsInvalidDistribution()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("nonnormal_capability"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("nonnormal_capability"),
        {{QStringLiteral("distribution"), QStringLiteral("normal")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::nonlinearRegressionApplyRejectsInvalidModel()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("nonlinear_regression"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("nonlinear_regression"),
        {{QStringLiteral("model"), QStringLiteral("linear")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::hotellingApplyRejectsInvalidPhase()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("hotelling_t2"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("hotelling_t2"),
        {{QStringLiteral("phase"), QStringLiteral("phase3")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::correlationApplyRejectsInvalidPartial()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("correlation"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("correlation"),
        {{QStringLiteral("partial"), QStringLiteral("maybe")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

void G7InputPresetTrackTest::trendAnalysisApplyRejectsInvalidMannKendall()
{
    const analysis_commands::AnalysisCommand* command =
        analysis_commands::find(QStringLiteral("trend_analysis"));
    QVERIFY(command != nullptr);
    datalab::domain::AnalysisConfiguration configuration;
    const auto intent = make_intent(
        QStringLiteral("trend_analysis"),
        {{QStringLiteral("mann_kendall"), QStringLiteral("2")}});
    const analysis_commands::AnalysisApplyResult result =
        command->apply(configuration, intent);
    QVERIFY(!result.valid);
}

QTEST_MAIN(G7InputPresetTrackTest)
#include "g7_input_preset_track_test.moc"
