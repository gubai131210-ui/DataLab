#pragma once

#include "domain/regularized_model.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain {

using RowId = std::uint64_t;

enum class ColumnType {
    unknown,
    numeric,
    categorical,
    time
};

enum class CellState {
    valid,
    missing,
    invalid
};

struct ImportMetadata {
    int schema_version = 1;
    std::string sheet_name;
    std::size_t sheet_index = 0;
    std::size_t original_row_count = 0;
    std::size_t column_count = 0;
    std::string dataset_id;
    std::string imported_at;
    std::vector<std::string> warnings;
    std::string provider_id;
    std::string source_object;
    std::string object_kind;
    std::string filter_summary;
    std::vector<std::string> selected_columns;
    bool row_id_is_synthetic = false;
};

struct DataTable {
    std::string name;
    std::string source_path;
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> import_warnings;
    ImportMetadata import_metadata;
    std::vector<RowId> row_ids;
    std::vector<ColumnType> column_types;
    std::vector<std::vector<CellState>> cell_states;
};

struct DataSelection {
    std::size_t measurement_column = 0;
    std::optional<std::size_t> subgroup_column;
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> product_column;
    std::optional<std::size_t> defect_count_column;
    std::optional<std::size_t> inspected_count_column;
};

struct SpecificationLimits {
    std::optional<double> lower;
    std::optional<double> upper;
    std::optional<double> target;
};

struct CleaningOperation {
    std::string operation;
    std::string reason;
    std::vector<std::size_t> affected_rows;
};

struct InferenceConfiguration {
    double confidence_level = 0.95;
    std::string alternative = "two_sided";
    std::string correlation_method = "pearson";
    std::string variance_method = "welch";
    std::optional<double> hypothesis_mean;
    std::optional<std::size_t> first_events_column;
    std::optional<std::size_t> first_trials_column;
    std::optional<std::size_t> second_events_column;
    std::optional<std::size_t> second_trials_column;
    std::optional<std::size_t> row_category_column;
    std::optional<std::size_t> column_category_column;
    std::optional<std::size_t> anova_response_column;
    std::optional<std::size_t> anova_factor_a_column;
    std::optional<std::size_t> anova_factor_b_column;
    std::string anova_factor_encoding = "reference";
    std::optional<std::size_t> logistic_response_column;
    std::vector<std::size_t> logistic_predictor_columns;
    std::string logistic_event_level = "1";
    std::string logistic_link = "logit";
    int logistic_max_iterations = 100;
    double logistic_tolerance = 1.0e-8;
    std::optional<std::size_t> variance_first_column;
    std::optional<std::size_t> variance_second_column;
    std::optional<std::size_t> variance_group_column;
    std::optional<double> hypothesized_variance;
    std::string variance_test_method = "f";
    std::string variance_alternative = "two_sided";
    std::optional<double> coverage_proportion;
    // 单比例：exact | blaker | normal | wilson | agresti_coull。blaker 是 Minitab 双侧备择的默认方法。
    std::string proportion_method = "blaker";
    std::string normality_method = "anderson_darling";
    std::string expected_proportions;
    std::optional<std::size_t> gof_category_column;
    std::optional<double> equivalence_lower;
    std::optional<double> equivalence_upper;
    std::string equivalence_ratio_transform = "none";
    std::string nonparametric_posthoc = "dunn";
    std::string rate_comparison = "difference";
    // runs_test: mean | median | value（value 时用 hypothesis_mean 作为 K）
    std::string runs_criterion = "mean";
    // outlier_test: grubbs | dixon_r10 | dixon_r11 | dixon_r12 | dixon_r20 | dixon_r21 | dixon_r22
    std::string outlier_method = "grubbs";
    // tolerance_intervals: normal | nonparametric（兼容旧 variance_method=nonparametric）
    std::string tolerance_method = "normal";
    // one_sample_z: 已知总体标准差
    std::optional<double> known_sigma;
    // acceptance_sampling: 二项 OC（不读工作表）
    std::size_t acceptance_sample_size = 0;
    std::size_t acceptance_number = 0;
    std::optional<double> acceptance_aql;
    std::optional<double> acceptance_rql;
    std::optional<std::size_t> acceptance_lot_size;
    // n 为 0 且给了 AQL、RQL 时按这两个风险设计方案；未指定时取 0.05 / 0.10。
    std::optional<double> acceptance_alpha;
    std::optional<double> acceptance_beta;
    // control_chart_oc: 控制图 OC / ARL 曲线（不读工作表）
    std::string oc_chart_kind;  // xbar | p | c
    std::vector<std::size_t> oc_subgroup_sizes;
    double oc_sigma_multiplier = 3.0;
    std::optional<double> oc_in_control_value;
    // correlation: 可选偏相关（Pearson only）
    bool compute_partial_correlation = false;
    // anom: 族误差率 α
    double anom_alpha = 0.05;
    // logistic_regression stepwise (Wave-4)
    bool logistic_stepwise_enabled = false;
    std::string logistic_stepwise_method = "stepwise";
    double logistic_stepwise_alpha_enter = 0.15;
    double logistic_stepwise_alpha_remove = 0.15;
    // Kept separate from the two-sample variance option. Older reports
    // without this field keep their original equal-variance analysis.
    std::string one_way_method = "classic";
};

struct ControlConfiguration {
    std::optional<int> subgroup_size;
    int moving_range_length = 2;
    std::string sigma_method = "average_moving_range";
    bool use_nelson_estimate = false;
    std::vector<int> enabled_special_cause_tests;
    // minitab_like：未显式勾选时只启用检验 1（Minitab 默认）；all_applicable：全部适用检验。
    std::string special_cause_rule_policy = "minitab_like";
    std::optional<std::size_t> stage_column;
    std::optional<double> historical_center;
    std::optional<double> historical_sigma;
    std::optional<double> historical_sigma_z;
    // 第二阶段监控（I-MR、Xbar-R、Xbar-S、P、U）：只用前 k 个点（子组）估计中心线和 σ，
    // 其余点只监控。未指定时全部点都参与估计。
    std::optional<std::size_t> estimation_point_count;
    double ewma_lambda = 0.2;
    double ewma_limit_sigma = 3.0;
    double cusum_target = 0.0;
    double cusum_sigma = 1.0;
    double cusum_k = 0.5;
    double cusum_h = 4.0;
    bool cusum_fast_initial_response = false;
    int ma_window = 3;
};

struct TimeSeriesConfiguration {
    double smoothing_alpha = 0.2;
    double smoothing_gamma = 0.2;
    std::string smoothing_method = "double";
    int forecast_periods = 1;
    std::optional<std::size_t> arima_time_column;
    std::optional<std::size_t> arima_value_column;
    int arima_differencing = 1;
    std::string arima_selection_criterion = "aicc";
    std::optional<std::size_t> decomposition_time_column;
    std::optional<std::size_t> decomposition_value_column;
    int decomposition_seasonal_period = 1;
    std::string decomposition_model = "additive";
    std::size_t seasonal_period = 1;
    std::string seasonal_error_model = "additive";
    std::string seasonal_trend_model = "additive";
    bool seasonal_damped_trend = false;
    double seasonal_beta = 0.1;
    double seasonal_damping_phi = 0.98;
    std::size_t validation_initial_size = 0;
    std::size_t validation_horizon = 1;
    std::size_t validation_step = 1;
};

struct DoeResponseObjectiveConfig {
    std::string goal = "maximize";
    std::optional<double> lower;
    std::optional<double> upper;
    std::optional<double> target;
    double weight = 1.0;
};

struct DoeConfiguration {
    std::vector<std::string> factor_names;
    std::vector<std::size_t> factor_columns;
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> response_columns;
    std::vector<std::string> low_levels;
    std::vector<std::string> high_levels;
    std::size_t center_point_count = 0;
    std::size_t block_count = 1;
    bool randomize = false;
    std::uint64_t random_seed = 0;
    std::size_t fraction_p = 0;
    std::string generators_text;
    std::string optimization_goal = "maximize";
    std::optional<double> optimization_lower;
    std::optional<double> optimization_upper;
    std::optional<double> optimization_target;
    double optimization_weight = 1.0;
    double optimization_confidence = 0.95;
    std::vector<DoeResponseObjectiveConfig> optimization_objectives;
    std::string contour_x_factor;
    std::string contour_y_factor;
    // Actual-unit hold for non-axis factors: name -> actual text (empty map = coded 0).
    std::map<std::string, std::string> contour_hold_actual;
};

struct MsaConfiguration {
    std::optional<std::size_t> gage_measurement_column;
    std::optional<std::size_t> gage_part_column;
    std::optional<std::size_t> gage_operator_column;
    std::optional<std::size_t> gage_additional_column;  // Expanded Gage 第 3 因子
    double gage_tolerance = 0.0;
    std::optional<std::size_t> nested_measurement_column;
    std::optional<std::size_t> nested_part_column;
    std::optional<std::size_t> nested_operator_column;
    std::optional<std::size_t> attribute_rating_column;
    std::optional<std::size_t> attribute_part_column;
    std::optional<std::size_t> attribute_appraiser_column;
    std::optional<std::size_t> attribute_standard_column;
    std::string attribute_agreement_method = "kappa";
    std::string kappa_weight_scheme = "none";
    bool ratings_are_ordinal = false;
    std::optional<std::size_t> reference_column;
    std::optional<std::size_t> time_column;
    std::optional<double> reference_value;
    std::optional<double> process_variation;
    std::string mode = "type1";
    bool gage_keep_interaction = false;
};

struct ReliabilityConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> event_column;
    std::optional<std::size_t> group_column;
    std::optional<std::size_t> censoring_type_column;
    std::optional<std::size_t> time_unit_column;
    std::optional<std::size_t> failure_mode_column;
    std::optional<std::size_t> exposure_column;
    std::string fine_gray_target_mode;  // Empty selects the first observed mode in lexical order.
    // Fine-Gray covariates: one continuous column, or multiple (multi IPCW).
    // If covariate_columns.size() >= 2 → multi; else first/single → continuous; else group → binary.
    std::optional<std::size_t> covariate_column;
    std::vector<std::size_t> covariate_columns;
    // Interval censoring bounds (required when any row is typed interval).
    std::optional<std::size_t> interval_left_column;
    std::optional<std::size_t> interval_right_column;
    std::string model = "kaplan_meier";
    std::vector<double> percentile_levels = {10.0, 50.0, 90.0};
    // Warranty summary (model=warranty / reliability_warranty command)
    double warranty_time = 0.0;
    std::string time_unit;
    double exposure = 0.0;
    double reliability_at_warranty = 0.0;
    bool reliability_is_prediction = true;
    std::string dataset_id;
    std::size_t warranty_observed_failures = 0;
    std::size_t warranty_censored_count = 0;
    std::size_t warranty_valid_count = 0;
};

struct PowerConfiguration {
    double effect_size = 0.5;
    double target = 0.8;
    double alpha = 0.05;
    std::size_t sample_size = 0;
    std::string mode = "one_sample_sample_size";
    std::size_t group_count = 3;
    double null_proportion = 0.5;
    double second_proportion = 0.7;
    double observation_length = 1.0;
    std::string variance_method = "pooled";
    std::string sample_size_list;
    std::string effect_size_list;
    // Equivalence: lower/upper limits in σ units (default ±effect_size when unset).
    std::optional<double> equivalence_lower;
    std::optional<double> equivalence_upper;
    // Equivalence true difference in σ units (default 0).
    double equivalence_difference = 0.0;
    // DOE factorial power: fraction p (also readable from observation_length as int).
    std::size_t doe_fraction_p = 0;
    std::size_t doe_replicates = 1;
};

struct PcaConfiguration {
    std::vector<std::size_t> variable_columns;
    std::string mode = "covariance";
    std::size_t component_count = 0;
    double anomaly_quantile = 0.99;
};

struct KMeansConfiguration {
    std::vector<std::size_t> variable_columns;
    std::size_t cluster_count = 2;
    std::size_t max_iterations = 100;
    bool standardize = false;
};

struct CartTreeConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::string task = "classification";  // classification | regression
    std::size_t max_depth = 5;
    std::size_t min_leaf = 5;
};

struct AdfConfiguration {
    std::optional<std::size_t> series_column;
    std::string regression = "drift";  // none | drift | trend
    std::size_t lags = 0;  // 0 = default
};

struct PoissonRegressionConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::size_t max_iterations = 100;
    double tolerance = 1.0e-8;
};

struct IsolationForestConfiguration {
    std::vector<std::size_t> variable_columns;
    std::size_t tree_count = 100;
    std::size_t max_samples = 256;
    std::uint32_t seed = 1;
    double score_quantile = 0.90;
};

struct BootstrapMeanConfiguration {
    std::optional<std::size_t> series_column;
    std::size_t replicates = 2000;
    double confidence_level = 0.95;
    std::uint32_t seed = 1;
    std::string method = "percentile";
};

struct TrendAnalysisConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> value_column;
    bool include_mann_kendall = false;
    double confidence_level = 0.95;
};

struct BootstrapTwoSampleConfiguration {
    std::optional<std::size_t> first_column;
    std::optional<std::size_t> second_column;
    std::size_t replicates = 2000;
    double confidence_level = 0.95;
    std::uint32_t seed = 1;
    std::string method = "percentile";
};

struct RandomizationTestConfiguration {
    std::optional<std::size_t> first_column;
    std::optional<std::size_t> second_column;
    std::size_t permutations = 4999;
    std::uint32_t seed = 1;
    bool exact_enumeration = false;
};

struct AnomAttributeConfiguration {
    std::string distribution = "binomial";
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> factor_column;
    std::optional<std::size_t> sample_size_column;
    std::optional<std::size_t> inspected_constant;
    double alpha = 0.05;
};

struct ProbitReliabilityConfiguration {
    std::optional<std::size_t> events_column;
    std::optional<std::size_t> trials_column;
    std::optional<std::size_t> stress_column;
    std::size_t max_iterations = 100;
    double tolerance = 1.0e-8;
    std::string link = "probit";  // probit | logit
};

struct HierarchicalClusterConfiguration {
    std::vector<std::size_t> variable_columns;
    std::size_t cluster_count = 2;
    bool standardize = false;
};

struct OrdinalLogisticConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::size_t max_iterations = 50;
};

struct NominalLogisticConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::size_t max_iterations = 50;
};

struct NonparametricCapabilityConfiguration {
    std::optional<std::size_t> measurement_column;
    double tolerance_k = 6.0;
};

struct CoxRegressionConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> event_column;
    std::vector<std::size_t> covariate_columns;
    double confidence_level = 0.95;
    std::string ties_method = "breslow";
    int max_iterations = 100;
    double tolerance = 1.0e-8;
};

struct CoxCountingProcessConfiguration {
    std::optional<std::size_t> start_column;
    std::optional<std::size_t> end_column;
    std::optional<std::size_t> event_column;
    std::optional<std::size_t> case_id_column;
    std::vector<std::size_t> covariate_columns;
    double confidence_level = 0.95;
    std::string ties_method = "efron";
    bool robust_variance = true;
    int max_iterations = 100;
    double tolerance = 1.0e-8;
};

struct FineGrayRegressionConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> event_column;
    std::optional<std::size_t> failure_mode_column;
    std::string target_failure_mode;
    // binary | continuous | multi
    std::string covariate_mode = "binary";
    std::optional<std::size_t> group_column;
    std::optional<std::size_t> covariate_column;
    std::vector<std::size_t> covariate_columns;
};

struct AcceleratedLifeConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> event_column;
    std::optional<std::size_t> stress_column;
    double use_stress_celsius = 25.0;
};

struct DiscriminantConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::string method = "lda";
    std::optional<std::size_t> batch_column;
    std::size_t folds = 5;
    std::size_t neighbors = 5;
};

struct CcfConfiguration {
    std::optional<std::size_t> x_column;
    std::optional<std::size_t> y_column;
    std::size_t max_lag = 0;
};

struct CorrelogramConfiguration {
    std::vector<std::size_t> variable_columns;
    std::string method = "pearson";
};

struct RegularizedRegressionConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::optional<std::size_t> batch_column;
    std::string method = "ridge";
    double penalty = 0.1;
    double l1_ratio = 0.5;  // Elastic Net only
    std::size_t folds = 5;
    std::string tuning = "fixed";  // fixed, auto (one family), compare (all three)
};

struct StepwiseRegressionConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::string method = "stepwise";  // stepwise / forward / backward
    double alpha_enter = 0.15;
    double alpha_remove = 0.15;
};

struct BestSubsetsRegressionConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::size_t min_predictors = 1;
    std::size_t max_predictors = 0;  // 0 = all candidates
    std::size_t models_per_size = 1;
};

struct BatchCapabilityConfiguration {
    std::optional<std::size_t> measurement_column;
    std::optional<std::size_t> batch_column;
    std::size_t min_batch_size = 2;
};

struct KmIntervalConfiguration {
    std::optional<std::size_t> left_column;
    std::optional<std::size_t> right_column;
};

struct PlackettBurmanConfiguration {
    std::vector<std::string> factor_names;
    std::vector<std::string> low_levels;
    std::vector<std::string> high_levels;
    std::size_t center_point_count = 0;
    bool randomize = false;
    std::uint64_t random_seed = 0;
};

struct RandomForestConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> predictor_columns;
    std::string task = "classification";  // classification | regression
    std::size_t n_trees = 50;
    std::size_t max_depth = 5;
    std::size_t min_leaf = 5;
    std::uint32_t seed = 1;
    bool compute_oob = true;
};

struct WeibayesConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> event_column;
    double shape_prior = 2.0;
};

struct TaguchiOrthogonalConfiguration {
    std::string array = "L8";  // L8 | L9 | L12
    std::vector<std::string> factor_names;
    std::vector<std::string> low_levels;
    std::vector<std::string> high_levels;
    std::vector<std::string> mid_levels;  // L9
    bool randomize = false;
    std::uint64_t random_seed = 1;
};

struct DistributionCalculatorConfiguration {
    std::string distribution = "normal";  // normal|t|chi_square|f|weibull
    std::string operation = "cdf";        // pdf|cdf|quantile
    double param1 = 0.0;
    double param2 = 1.0;
    double param3 = 1.0;
    double value = 0.0;
};

struct TaguchiAnalyzeConfiguration {
    std::vector<std::size_t> factor_columns;
    std::vector<std::size_t> response_columns;
    std::string sn_type = "larger";  // larger | smaller | nominal
};

struct MixtureDesignConfiguration {
    std::size_t component_count = 3;  // q = 3..4
    std::vector<std::string> component_names;
    bool randomize = false;
    std::uint64_t random_seed = 1;
};

struct NhppRepairableConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<double> truncation_time;  // T; empty → max(ti)
    bool include_duane_plot = true;
};

struct ReliabilityTestPlanConfiguration {
    double shape_beta = 1.0;
    double target_reliability = 0.9;
    double confidence_level = 0.9;
    double test_time = 1.0;
    double mission_time = 1.0;
    std::size_t allowed_failures = 0;
};

struct MixtureAnalyzeConfiguration {
    std::vector<std::size_t> component_columns;
    std::optional<std::size_t> response_column;
    std::string model_order = "linear";  // linear | quadratic
    std::optional<std::size_t> process_variable_column;
    bool include_pv_interaction = false;
};

struct GlmTwoWayConfiguration {
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> factor_a_column;
    std::optional<std::size_t> factor_b_column;
    bool include_interaction = true;
};

struct AnalyzeVariabilityConfiguration {
    std::vector<std::size_t> factor_columns;
    std::vector<std::size_t> replicate_columns;
    std::string estimation_method = "lse";
};

struct FactorAnalysisConfiguration {
    std::vector<std::size_t> variable_columns;
    std::size_t factor_count = 0;  // 0 → Kaiser
    bool use_kaiser_rule = true;
    bool varimax_rotation = false;
};

struct BinaryResponseDoeConfiguration {
    std::vector<std::size_t> factor_columns;
    std::optional<std::size_t> events_column;
    std::optional<std::size_t> trials_column;
    std::optional<std::size_t> binary_column;
    bool include_ab_interaction = true;
    bool use_events_trials = false;
};

struct ClusterVariablesConfiguration {
    std::vector<std::size_t> variable_columns;
    std::string linkage = "complete";
    bool use_absolute_correlation = true;
};

struct GlmThreeFactorConfiguration {
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> factor_a_column;
    std::optional<std::size_t> factor_b_column;
    std::optional<std::size_t> factor_c_column;
    bool include_ab_interaction = true;
    bool include_ac_interaction = true;
    bool include_bc_interaction = true;
};

struct LifeDataRegressionConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> censor_column;
    std::vector<std::size_t> covariate_columns;
    std::vector<double> percentile_levels = {1.0, 5.0};
    std::string distribution = "weibull";
};

struct ExpandedGageUnbalancedConfiguration {
    std::optional<std::size_t> measurement_column;
    std::optional<std::size_t> part_column;
    std::optional<std::size_t> operator_column;
    std::optional<std::size_t> additional_column;
    bool include_additional_factor = false;
    bool part_random = true;
    bool operator_random = true;
    bool additional_random = true;
    std::optional<double> tolerance;
    double study_var_multiplier = 6.0;
};

struct SplitPlotAnalyzeConfiguration {
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> htc_factor_column;
    std::optional<std::size_t> etc_factor_a_column;
    std::optional<std::size_t> etc_factor_b_column;
    std::optional<std::size_t> whole_plot_column;
    bool include_htc_etc_interaction = true;
    bool include_etc_interaction = true;
};

struct MixtureProcessVariableConfiguration {
    std::vector<std::size_t> component_columns;
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> process_column;
    std::string component_order = "linear";
    bool include_component_process_interaction = true;
    double sum_tolerance = 0.05;
};

struct ManovaOneWayConfiguration {
    std::vector<std::size_t> response_columns;
    std::optional<std::size_t> factor_column;
    bool wilks = true;
    bool pillai = true;
    bool lawley_hotelling = true;
    bool roy = true;
};

struct GeneralManovaConfiguration {
    std::vector<std::size_t> response_columns;
    std::optional<std::size_t> factor_a_column;
    std::optional<std::size_t> factor_b_column;
    std::optional<std::size_t> covariate_column;
    bool include_interaction = true;
    bool wilks = true;
    bool pillai = true;
    bool lawley_hotelling = true;
    bool roy = true;
};

struct MixedEffectsRemlConfiguration {
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> random_factor_column;
    std::optional<std::size_t> random_factor_b_column;
    std::optional<std::size_t> fixed_factor_a_column;
    std::optional<std::size_t> fixed_factor_b_column;
    std::optional<std::size_t> covariate_column;
    std::string reml_method = "newton";
};

struct BinaryDoeProbitConfiguration {
    std::vector<std::size_t> factor_columns;
    std::optional<std::size_t> events_column;
    std::optional<std::size_t> trials_column;
    std::optional<std::size_t> binary_response_column;
    std::string link = "probit";  // probit | gompit
    bool include_ab_interaction = true;
};

struct LifeDataLognormalConfiguration {
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> event_column;
    std::vector<std::size_t> covariate_columns;
    double confidence_level = 0.95;
    std::vector<double> percentile_levels = {1.0, 5.0, 50.0, 95.0, 99.0};
};

struct SimpleCorrespondenceConfiguration {
    std::optional<std::size_t> row_variable_column;
    std::optional<std::size_t> column_variable_column;
    std::size_t component_count = 2;
    bool include_row_contributions = true;
    bool include_column_contributions = true;
    bool include_row_plot = true;
    bool include_column_plot = true;
};

struct MultipleCorrespondenceConfiguration {
    std::vector<std::size_t> categorical_columns;
    std::size_t component_count = 2;
    bool include_column_contributions = true;
    bool include_column_plot = true;
};

struct NonlinearRegressionConfiguration {
    std::optional<std::size_t> response_column;
    std::optional<std::size_t> predictor_column;
    std::string model_id = "growth";
    std::string algorithm = "gn";
    std::vector<double> starting_values;
    std::size_t max_iterations = 100;
    double tolerance = 1.0e-6;
    double lm_lambda = 0.01;
};

struct SplitPlotDesignConfiguration {
    std::vector<std::string> factor_names;
    std::vector<std::string> low_levels;
    std::vector<std::string> high_levels;
    std::size_t htc_factor_index = 0;
    std::size_t whole_plot_replicates = 1;
    bool randomize = true;
    std::uint64_t random_seed = 1;
    std::size_t etc_fraction_p = 0;
};

struct PlsRegressionConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> response_columns;  // 2–4 columns for PLS2 NIPALS
    std::vector<std::size_t> predictor_columns;
    std::size_t min_components = 1;
    std::size_t max_components = 0;  // 0 → min(10, p)
    bool use_cross_validation = true;
};

struct OrthogonalRegressionConfiguration {
    std::optional<std::size_t> x_column;
    std::optional<std::size_t> y_column;
    bool fit_intercept = true;
    double confidence_level = 0.95;
};

struct DefinitiveScreeningDesignConfiguration {
    std::vector<std::string> factor_names;
    std::vector<std::string> low_levels;
    std::vector<std::string> center_levels;
    std::vector<std::string> high_levels;
    std::size_t center_replicates = 0;
    bool randomize = true;
    std::uint64_t random_seed = 1;
};

struct AnalyzeDefinitiveScreeningConfiguration {
    std::optional<std::size_t> response_column;
    std::vector<std::size_t> factor_columns;
    bool strong_heredity = true;
    std::string stage1_criterion = "aicc";
    std::string stage2_criterion = "aicc";
};

struct MixtureExtremeVerticesDesignConfiguration {
    std::size_t component_count = 3;
    std::vector<std::string> component_names;
    std::vector<double> lower_bounds;
    std::vector<double> upper_bounds;
    std::vector<std::vector<double>> constraint_coefficients;
    std::vector<double> constraint_lower;
    std::vector<double> constraint_upper;
    std::size_t degree = 2;
    bool randomize = false;
    std::uint64_t random_seed = 1;
};

// Phase 4: CCD / BBD design generation (continuous factors only).
struct DoeDOptimalConfiguration {
    std::vector<std::string> factor_ids;
    std::vector<std::string> factor_names;
    std::vector<double> low_levels;
    std::vector<double> high_levels;
    std::size_t run_count = 0;
    bool include_interactions = false;
    std::size_t random_starts = 10;
    bool randomize = true;
    std::uint64_t random_seed = 1;
    std::string design_source_id;
};

struct ResponseSurfaceDesignConfiguration {
    std::string design_kind = "ccd";  // ccd | bbd
    std::string ccd_variant = "ccf";  // ccc | cci | ccf
    std::string design_source_id;     // stable id linking design → RSM
    std::vector<std::string> factor_ids;
    std::vector<std::string> factor_names;
    std::vector<std::string> factor_units;
    std::vector<double> low_levels;
    std::vector<double> high_levels;
    std::vector<double> centers;  // empty → midpoints
    std::size_t center_point_count = 1;
    std::size_t block_count = 1;
    bool randomize = true;
    std::uint64_t random_seed = 1;
    bool allow_beyond_range = false;
    std::optional<double> alpha_override;
};

struct GraphConfiguration {
    std::string graph_kind;
    std::optional<std::size_t> x_column;
    std::optional<std::size_t> y_column;
    std::optional<std::size_t> size_column;
    std::optional<std::size_t> by_column;
    std::optional<std::size_t> label_column;
    // Controlled facet: one panel per level (not free-form canvas). Distinct from by_column
    // (within-plot grouping/color). Excess levels are truncated with a diagnostic.
    std::optional<std::size_t> facet_column;
    int facet_max_panels = 6;  // hard product cap; clamp 1..12 in services
    std::vector<std::size_t> variable_columns;
    std::string correlation_method = "pearson";
    double confidence_level = 0.95;
    std::string interval_type = "mean_t";
    bool show_p_values = false;
    std::optional<std::size_t> z_column;
    std::optional<std::size_t> time_column;
    std::optional<std::size_t> weight_column;
    int bin_count = 0;
    double other_threshold_percent = 5.0;
    bool show_normal_reference = false;
    bool connect_missing = true;
    std::string stack_mode = "none";
    std::string color_scale = "auto";
    int contour_levels = 8;
    int payload_version = 1;
    std::string y_scale_mode = "percent_range";  // percent_range | standard_units | original
    bool sort_by_variation = false;
    std::string parallel_layout = "individual";  // individual | individual_by_group
    std::string bubble_size_mode = "area";  // area | radius
    std::string dotplot_layout_mode = "simple";  // simple | with_groups | stack_groups
    bool dotplot_jitter = true;
    std::string simplex_layout_mode = "single";  // single | matrix
    std::string simplex_unit_mode = "proportions";
    std::string simplex_label_mode = "none";  // none | run_order | label_column
    std::string mosaic_measure_mode = "count";  // count | proportion
    std::string mosaic_sort_mode = "decreasing";
    int mosaic_max_combinations = 30;
};

// W15-4 graph_gallery: shared column roles + gallery kind switch (no drag canvas).
struct GraphGalleryConfiguration {
    std::string gallery_kind = "scatter";  // scatter | bar | box | histogram | dotplot
    std::optional<std::size_t> x_column;
    std::optional<std::size_t> y_column;
    std::vector<std::size_t> y_columns;
    std::optional<std::size_t> category_column;
    std::optional<std::size_t> by_column;
    std::optional<std::size_t> weight_column;
    int bin_count = 0;
    std::string dotplot_layout_mode = "simple";
    bool dotplot_jitter = true;
};

// W16-3 chi_square_mosaic_link: chi-square adjusted residuals + mosaic same columns.
struct ChiSquareMosaicLinkConfiguration {
    std::optional<std::size_t> row_category_column;
    std::optional<std::size_t> column_category_column;
    std::optional<std::size_t> third_category_column;
    std::string table_mode = "association";  // association | counts_only
    bool include_percent_tables = true;
    bool include_cell_statistics = true;
    bool include_adjusted_residual_heatmap = true;
    bool include_mosaic_plot = true;
    std::string mosaic_measure_mode = "count";  // count | proportion
    std::string mosaic_sort_mode = "decreasing";
    int mosaic_max_combinations = 30;
};

struct HistoricalT2Configuration {
    // Prefix length counts worksheet rows before exclusions. Imported models
    // are snapshots, never paths that could change during a later replay.
    std::size_t history_end = 0;
    double alpha = 0.01;
    std::string label;
    std::string model_json;
};

struct MeanShiftConfiguration {
    std::size_t minimum_length = 10;
    std::optional<double> penalty;
};

struct AnalysisConfiguration {
    std::string analysis_name;
    std::string chart_type;
    std::string capability_method = "normal";
    std::string nonnormal_distribution = "weibull";
    // 非正态能力指数算法："iso"（百分位法，Minitab 默认）或 "z_score"。
    std::string nonnormal_method = "iso";
    DataSelection selection;
    SpecificationLimits specifications;
    std::vector<std::size_t> excluded_rows;
    std::vector<std::size_t> hidden_rows;  // Phase 7: display-only; ≠ excluded
    std::vector<std::size_t> variable_columns;
    std::optional<std::size_t> by_column;
    std::optional<double> pareto_other_threshold_percent;
    std::optional<std::size_t> inspected_constant;
    std::string effect_title;  // cause_and_effect 效果标题
    InferenceConfiguration inference;
    ControlConfiguration control;
    TimeSeriesConfiguration time_series;
    DoeConfiguration doe;
    MsaConfiguration msa;
    ReliabilityConfiguration reliability;
    PowerConfiguration power;
    PcaConfiguration pca;
    KMeansConfiguration kmeans;
    CartTreeConfiguration cart_tree;
    AdfConfiguration adf;
    PoissonRegressionConfiguration poisson_regression;
    IsolationForestConfiguration isolation_forest;
    BootstrapMeanConfiguration bootstrap_mean;
    TrendAnalysisConfiguration trend_analysis;
    BootstrapTwoSampleConfiguration bootstrap_two_sample;
    RandomizationTestConfiguration randomization_test;
    AnomAttributeConfiguration anom_attribute;
    ProbitReliabilityConfiguration probit_reliability;
    HierarchicalClusterConfiguration hierarchical_cluster;
    OrdinalLogisticConfiguration ordinal_logistic;
    NominalLogisticConfiguration nominal_logistic;
    NonparametricCapabilityConfiguration nonparametric_capability;
    CoxRegressionConfiguration cox_regression;
    CoxCountingProcessConfiguration cox_counting_process;
    FineGrayRegressionConfiguration fine_gray_regression;
    AcceleratedLifeConfiguration accelerated_life;
    DiscriminantConfiguration discriminant;
    CcfConfiguration ccf;
    CorrelogramConfiguration correlogram;
    RegularizedRegressionConfiguration regularized_regression;
    StepwiseRegressionConfiguration stepwise_regression;
    BestSubsetsRegressionConfiguration best_subsets_regression;
    BatchCapabilityConfiguration batch_capability;
    KmIntervalConfiguration km_interval;
    PlackettBurmanConfiguration plackett_burman;
    RandomForestConfiguration random_forest;
    WeibayesConfiguration weibayes;
    TaguchiOrthogonalConfiguration taguchi_orthogonal;
    DistributionCalculatorConfiguration distribution_calculator;
    TaguchiAnalyzeConfiguration taguchi_analyze;
    MixtureDesignConfiguration mixture_design;
    NhppRepairableConfiguration nhpp_repairable;
    ReliabilityTestPlanConfiguration reliability_test_plan;
    MixtureAnalyzeConfiguration mixture_analyze;
    GlmTwoWayConfiguration glm_two_way;
    AnalyzeVariabilityConfiguration analyze_variability;
    FactorAnalysisConfiguration factor_analysis;
    BinaryResponseDoeConfiguration binary_response_doe;
    ClusterVariablesConfiguration cluster_variables;
    GlmThreeFactorConfiguration glm_three_factor;
    LifeDataRegressionConfiguration life_data_regression;
    ExpandedGageUnbalancedConfiguration expanded_gage_unbalanced;
    SplitPlotAnalyzeConfiguration split_plot_analyze;
    MixtureProcessVariableConfiguration mixture_process_variable;
    ManovaOneWayConfiguration manova_one_way;
    GeneralManovaConfiguration general_manova;
    MixedEffectsRemlConfiguration mixed_effects_reml;
    BinaryDoeProbitConfiguration binary_doe_probit;
    LifeDataLognormalConfiguration life_data_lognormal;
    SimpleCorrespondenceConfiguration simple_correspondence;
    MultipleCorrespondenceConfiguration multiple_correspondence;
    NonlinearRegressionConfiguration nonlinear_regression;
    SplitPlotDesignConfiguration split_plot_design;
    PlsRegressionConfiguration pls_regression;
    OrthogonalRegressionConfiguration orthogonal_regression;
    DefinitiveScreeningDesignConfiguration definitive_screening_design;
    AnalyzeDefinitiveScreeningConfiguration analyze_definitive_screening;
    MixtureExtremeVerticesDesignConfiguration mixture_extreme_vertices_design;
    ResponseSurfaceDesignConfiguration response_surface_design;
    DoeDOptimalConfiguration doe_d_optimal;
    GraphConfiguration graph;
    GraphGalleryConfiguration graph_gallery;
    ChiSquareMosaicLinkConfiguration chi_square_mosaic_link;
    std::vector<std::size_t> included_rows;
    bool leave_gaps_for_excluded = false;
    HistoricalT2Configuration historical_t2;
    MeanShiftConfiguration mean_shift;
};

struct DiagnosticMessage {
    enum class Severity {
        info,
        warning,
        error
    };

    Severity severity = Severity::info;
    std::string code;
    std::string message;
    std::vector<RowId> related_rows;
    std::vector<std::size_t> related_columns;
    std::string related_plot_id;
    std::string suggested_action;
};

enum class PlotKind {
    control,
    histogram,
    boxplot,
    pareto,
    probability,
    scatter,
    interval,
    correlation,
    bubble,
    ecdf,
    matrix,
    marginal,
    parallel,
    heatmap,
    time_series,
    area,
    contour,
    pie,
    surface,
    density,
    hexbin,
    violin,
    bar
};

enum class PlotSeriesRole {
    generic,
    actual,
    fitted,
    forecast,
    interaction_first,
    interaction_second,
    confidence_band,
    trend,
    seasonal,
    remainder,
    component
};

enum class PlotLineStyle {
    solid,
    dash,
    dot,
    dash_dot
};

enum class PlotPointStyle {
    none,
    circle,
    square,
    triangle,
    cross
};

struct PlotSeriesStyle {
    bool visible = true;
    std::string color = "#455a64";
    std::string fill_color;
    PlotLineStyle line_style = PlotLineStyle::solid;
    PlotPointStyle point_style = PlotPointStyle::none;
    double line_width = 1.8;
    double point_size = 3.5;
    double opacity = 1.0;
};

struct PlotReferenceStyle {
    bool visible = true;
    std::string label;
    std::string color = "#455a64";
    PlotLineStyle line_style = PlotLineStyle::dash;
    double line_width = 1.2;
};

struct PlotSeries {
    PlotSeriesRole role = PlotSeriesRole::generic;
    std::string label;
    std::vector<double> values;
    std::vector<double> x_values;
    std::vector<double> lower;
    std::vector<double> upper;
    double line_width = 1.8;
    bool show_points = false;
    PlotSeriesStyle style;
};

struct StatisticTable {
    std::string title;
    std::vector<std::string> headers;
    std::vector<std::vector<std::string>> rows;
    // Optional typed metadata for report interaction (backward compatible when empty).
    std::vector<std::string> column_kinds;  // text/number/percent/p_value/row_id/status/rule_id/timestamp
    std::vector<RowId> row_ids;
    std::vector<std::string> rule_ids;
    // 显示在表格下方的说明：该表所用的方法、口径。
    std::vector<std::string> footnotes;
};

// 用户写在控制图某个点上的备注（例如“换了刀具”）。
struct PlotPointNote {
    std::size_t point_index = 0;
    std::string text;
};

struct PlotSpec {
    int schema_version = 1;
    PlotKind kind = PlotKind::control;
    std::string title;
    std::string x_axis_title;
    std::string y_axis_title;
    std::string center_label = "CL";
    std::string subtitle;
    bool show_grid = true;
    bool show_legend = true;
    double line_width = 1.8;
    int legend_font_size = 8;
    int title_font_size = 11;
    int axis_font_size = 9;
    std::string theme_preset = "default";
    std::string grid_color = "#e3e7eb";
    PlotSeriesStyle value_style{
        true, "#1565c0", {}, PlotLineStyle::solid,
        PlotPointStyle::circle, 1.8, 3.5, 1.0};
    PlotReferenceStyle center_style{
        true, "CL", "#2e7d32", PlotLineStyle::dash, 1.2};
    PlotReferenceStyle lower_style{
        true, "LCL", "#d32f2f", PlotLineStyle::dash, 1.0};
    PlotReferenceStyle upper_style{
        true, "UCL", "#d32f2f", PlotLineStyle::dash, 1.0};
    std::vector<double> values;
    std::vector<double> x_values;
    std::vector<double> center;
    std::vector<double> lower;
    std::vector<double> upper;
    std::vector<PlotSeries> series;
    std::vector<std::size_t> source_rows;
    // Aggregated geoms (bar/interval/violin/…): selecting index i expands to all
    // worksheet rows in member_source_rows[i]. Present index (even empty) is
    // authoritative; fall back to source_rows[i] only when the index is absent
    // from member_source_rows.
    std::vector<std::vector<std::size_t>> member_source_rows;
    std::vector<std::vector<std::size_t>> special_cause_points;
    // special_cause_pattern_points[t-1]：构成检验 t 模式的全部点（含触发点），只用于图上高亮。
    std::vector<std::vector<std::size_t>> special_cause_pattern_points;
    std::vector<std::vector<int>> triggered_tests;
    std::vector<int> primary_test_by_point;
    std::vector<int> signal_direction;
    double sigma_z = 0.0;
    std::vector<double> histogram_edges;
    std::vector<double> histogram_counts;
    std::optional<double> lsl;
    std::optional<double> usl;
    std::optional<double> target;
    std::optional<double> process_mean;
    std::optional<double> within_sigma;
    std::optional<double> overall_sigma;
    std::vector<std::string> categories;
    std::vector<double> category_values;
    std::vector<double> cumulative_percent;
    std::vector<double> box_min;
    std::vector<double> box_q1;
    std::vector<double> box_median;
    std::vector<double> box_q3;
    std::vector<double> box_max;
    std::vector<std::string> box_labels;
    std::vector<double> interval_lower;
    std::vector<double> interval_upper;
    std::vector<std::size_t> interval_counts;
    std::vector<std::string> point_labels;
    std::vector<std::string> point_groups;
    std::vector<double> bubble_sizes;
    std::vector<std::string> matrix_labels;
    std::vector<std::vector<double>> matrix_values;
    std::vector<std::vector<std::size_t>> matrix_counts;
    std::vector<std::vector<double>> matrix_p_values;
    std::vector<double> histogram_edges_y;
    std::vector<double> histogram_counts_y;
    std::vector<double> contour_x;
    std::vector<double> contour_y;
    std::vector<double> contour_levels;
    std::optional<double> color_min;
    std::optional<double> color_max;
    std::optional<double> y_min;
    std::optional<double> y_max;
    std::optional<double> x_min;
    std::optional<double> x_max;
    std::string data_region_fill;
    double view_zoom_factor = 1.0;
    // 控制图是否显示 ±1σ / ±2σ 区域线（默认不显示）。
    bool show_sigma_zones = false;
    // 控制图是否在阶段分界处画分隔线并标注各阶段限值（默认显示）。
    bool show_stage_separators = true;
    // 第二阶段监控：前 estimation_point_count 个点用于估计控制限，图上在其后画一条分隔线。
    // 0 表示全部点都参与估计。
    std::size_t estimation_point_count = 0;
    // 控制图上的点备注，按 point_index 升序，每个点最多一条。随项目保存；
    // 重新运行分析会生成新的图，备注不会带过去。
    std::vector<PlotPointNote> point_notes;
    double view_pan_x = 0.0;
    double view_pan_y = 0.0;
    double view_reference_width = 0.0;
    double view_reference_height = 0.0;
};

struct InterpretationSection {
    std::string heading;
    std::vector<std::string> bullets;
    DiagnosticMessage::Severity severity = DiagnosticMessage::Severity::info;
};

struct AssumptionCheck {
    std::string name;
    std::string status = "not_verified";
    std::optional<double> statistic;
    std::optional<double> p_value;
    std::string evidence_summary;
};

struct RuleEvidence {
    std::string id;
    std::string status = "not_applicable";
    std::string message;
    std::vector<RowId> related_rows;
    std::string suggested_action;
    std::string name;
    std::string window;
    std::string threshold;
    std::string comparison_direction;
    std::vector<std::size_t> plotted_points;
    std::string not_applicable_reason;
    std::string not_verified_reason;
    std::string calculation_failed_reason;
};

struct CapabilityFacts {
    std::optional<double> cpk;
    std::optional<double> ppk;
    std::optional<double> cpm;
    std::optional<double> z_bench;
    std::string assumption_status = "not_verified";
    std::string specification_mode;
    std::string method;
    std::string johnson_family;
    std::optional<double> normality_p_value;
    std::optional<double> transform_p_value;
    std::optional<double> transform_anderson_darling;
    std::string nonnormal_distribution;
    std::optional<double> fitted_shape;
    std::optional<double> fitted_scale;
    std::optional<double> average_p;
    std::optional<double> percent_defective;
    std::optional<double> ppm_defective;
    std::optional<double> process_z;
    std::optional<double> mean_dpu;
    std::optional<double> cp;
    std::optional<double> pp;
    std::optional<double> cpk_lower;
    std::optional<double> cpk_upper;
    std::optional<double> ppk_lower;
    std::optional<double> ppk_upper;
    std::string capability_ci_method;
    // Phase 6 gate: Johnson stays research-preview until golden/tail review.
    // Stability prerequisite: default deny pass/fail until assumptions verified.
    bool pass_fail_judgment_allowed = false;
    bool research_preview = false;
    std::string gate_status = "stability_unverified";  // open | gated_research | blocked | stability_unverified | open_with_limits
    std::string evidence_type = "formula_reference";
    std::string stability_screen_status = "not_run";
    std::size_t stability_out_of_control_count = 0;
    std::string bimodality_screen_status = "not_run";
    std::size_t bimodality_peak_count = 0;
    std::string hartigan_dip_status = "not_run";
    double hartigan_dip_statistic = 0.0;
    std::optional<double> hartigan_dip_p_value;
    std::string mixture_status = "not_run";
    int mixture_k_selected = 1;
    int mixture_k_max = 4;
    double mixture_weight1 = 0.0;
    double mixture_mean1 = 0.0;
    double mixture_mean2 = 0.0;
    double mixture_sd1 = 0.0;
    double mixture_sd2 = 0.0;
    double mixture_delta_bic = 0.0;
    std::string mixture_algorithm_id = "gaussian_mixture_k_bic";
    std::string mixture_evidence_type = "formula_reference";
    struct MixtureComponentFacts {
        double weight = 0.0;
        double mean = 0.0;
        double sd = 0.0;
    };
    std::vector<MixtureComponentFacts> mixture_components;
};

struct BatchCapabilityFacts {
    std::size_t batch_count = 0;
    std::size_t skipped_batch_count = 0;
    std::size_t total_observations = 0;
};

struct RegressionFacts {
    std::optional<double> r_squared;
    std::optional<double> residual_normality_p;
    std::optional<double> residual_anderson_darling;
    std::size_t residual_plot_count = 0;
    std::size_t influential_count = 0;
    std::string assumption_status = "not_verified";
    std::size_t outlier_count = 0;
    std::size_t high_leverage_count = 0;
    std::optional<double> max_vif;
    std::optional<double> durbin_watson;
    std::optional<double> durbin_watson_dl;
    std::optional<double> durbin_watson_du;
    std::string durbin_watson_decision = "not_computed";
    std::optional<double> error_degrees_of_freedom;
    bool rank_deficient = false;
    std::vector<AssumptionCheck> assumptions;
    std::vector<RuleEvidence> rules;
};

struct AnovaFacts {
    std::optional<double> p_value;
    std::size_t error_degrees_of_freedom = 0;
    bool estimable = true;
    std::size_t not_estimable_term_count = 0;
    std::vector<std::string> significant_terms;
    std::optional<double> family_confidence_level;
    std::size_t tukey_significant_pairs = 0;
    std::string tukey_method;
    std::string tukey_interval_columns;  // "lower_upper" when split columns are used
    bool tukey_grouping_available = false;
    std::size_t grouping_letter_count = 0;
    std::string assumption_status = "not_verified";
    std::vector<AssumptionCheck> assumptions;
    std::vector<RuleEvidence> rules;
    std::optional<double> welch_f_statistic;
    std::optional<double> welch_denominator_df;
    std::optional<std::size_t> games_howell_significant_pairs;
};

struct SpcFacts {
    std::optional<std::size_t> out_of_control_count;
    std::optional<double> sigma_z;
    std::optional<double> sigma_within;
    std::optional<double> sigma_between;
    std::optional<double> sigma_between_within;
    std::string between_within_method;
    std::string rule_policy;
    std::vector<int> enabled_special_cause_tests;
    std::vector<std::string> enabled_special_cause_rule_ids;
    std::vector<RuleEvidence> rules;
    std::string sigma_method;
    bool use_nelson_estimate = false;
    std::size_t nelson_excluded_ranges = 0;
    std::optional<double> estimated_sigma;
    bool historical_parameters_used = false;
    std::size_t stage_count = 0;
    // 第二阶段监控：参与估计的点数（0 = 全部点都参与估计）和监控阶段里
    // 「单点超出 3σ 控制限」的点数（双图取两张图的并集）。
    std::size_t estimation_point_count = 0;
    std::size_t monitoring_out_of_control_count = 0;
    std::size_t monitoring_special_cause_count = 0;
};

struct MultivariateSpcFacts {
    std::string kind;  // hotelling_t2 | mewma | generalized_variance
    std::size_t observation_count = 0;
    std::size_t variable_count = 0;
    std::size_t subgroup_count = 0;
    std::size_t out_of_control_count = 0;
    std::optional<double> upper_control_limit;
    std::optional<double> lower_control_limit;
    std::optional<double> center_line;
    std::optional<double> lambda;
    std::string limit_method;
    std::string phase;
};

struct DoeFacts {
    std::vector<std::string> significant_terms;
    bool has_p_value = false;
    std::size_t response_count = 0;
    bool multi_response = false;
    std::optional<double> best_overall_desirability;
    std::vector<std::string> response_names;
    bool prediction_interval_available = false;
    std::string largest_standardized_effect_term;
    std::optional<double> pareto_reference;
    std::string pareto_method;
    std::size_t residual_count = 0;
    std::size_t factor_count = 0;
    bool cube_plot_available = false;
    bool contour_plot_available = false;
    std::string contour_x_factor;
    std::string contour_y_factor;
    std::vector<std::string> held_factor_names;
    std::vector<std::string> held_actual_values;
    std::vector<double> held_coded_values;
    std::string design_kind;
    std::size_t fraction_p = 0;
    int resolution = 0;
    std::size_t run_count = 0;
    std::string generator_text;
};

struct RsmFacts {
    std::size_t factor_count = 0;
    std::size_t term_count = 0;
    std::size_t residual_count = 0;
    std::optional<double> r_squared;
    std::optional<double> adjusted_r_squared;
    bool contour_plot_available = false;
    std::string largest_abs_t_term;
    std::string response_name;
    // Phase 4.4 design provenance / honesty fields
    std::string design_source_id;
    std::string design_kind;
    std::string coding_mode;  // minmax | design_bounds | already_coded
    std::size_t center_point_count = 0;
    bool surface_is_static = true;
    std::string evidence_type = "formula_reference";
    // Phase 4.4 LOF honesty fields (formula_reference; not vendor_oracle)
    bool pure_error_available = false;
    bool lack_of_fit_available = false;
    std::optional<double> lack_of_fit_f;
    std::optional<double> lack_of_fit_p;
    std::size_t pure_error_df = 0;
    std::size_t lack_of_fit_df = 0;
};

struct MultiVariFacts {
    std::size_t factor_count = 0;
    std::size_t valid_count = 0;
    std::size_t missing_count = 0;
    double combination_coverage = 0.0;
    std::vector<std::string> factor_names;
};

struct VariabilityFacts {
    std::size_t factor_count = 0;
    std::size_t valid_count = 0;
    std::size_t missing_count = 0;
    std::size_t cell_count = 0;
    std::optional<double> overall_mean;
    std::optional<double> mean_of_cell_sds;
    std::vector<std::string> factor_names;
};

struct ToleranceFacts {
    std::size_t valid_count = 0;
    std::size_t missing_count = 0;
    std::optional<double> mean;
    std::optional<double> standard_deviation;
    std::optional<double> coverage;
    std::optional<double> confidence_level;
    std::optional<double> lower;
    std::optional<double> upper;
    std::optional<double> k_factor;
    std::optional<double> achieved_confidence;
    std::string method;
    std::string method_family = "normal";
    std::string interval_type = "two_sided";
    std::string assumption_status = "not_verified";
};

struct MsaFacts {
    std::optional<double> slope;
    std::optional<double> bias_low;
    std::optional<double> bias_high;
    std::optional<double> p_value;
    std::optional<double> cgk;
    std::optional<double> tolerance_percent;
    std::optional<double> ndc;
    bool ndc_available = false;
    bool design_balanced = true;
    bool interaction_retained = true;
    std::optional<double> interaction_p_value;
    bool interaction_reduction_recommended = false;
    bool negative_variance_truncated = false;
    std::optional<double> gage_percent_study_variation;
    std::optional<double> gage_percent_contribution;
    std::optional<double> linearity;
    std::optional<double> percent_linearity;
    std::optional<double> slope_p_value;
    std::optional<double> intercept_p_value;
    std::optional<double> residual_s;
    std::optional<double> average_bias;
    std::optional<double> average_bias_p;
    std::optional<double> process_variation_used;
    bool ratings_are_ordinal = false;
    bool kendall_available = false;
    bool weighted_kappa_available = false;
    bool by_part_plot_available = false;
    bool interaction_plot_available = false;
    std::size_t plot_point_count = 0;
    std::optional<double> kendall_w;
    std::optional<double> kendall_w_p;
    std::optional<double> kendall_tau;
    std::optional<double> kendall_tau_p;
    std::string kappa_weight_scheme = "none";
    std::string assumption_status = "not_verified";
    std::vector<RuleEvidence> rules;
    // EMP Crossed (Wheeler)
    bool emp_available = false;
    std::optional<double> emp_icc_no_bias;
    std::optional<double> emp_icc_with_bias;
    std::optional<double> emp_icc_with_interaction;
    std::optional<double> emp_probable_error;
    std::string emp_classification;
};

struct ReliabilityModeFitFacts {
    std::string failure_mode;
    std::size_t failure_count = 0;
    std::size_t competing_failure_count = 0;
    std::size_t right_censored_count = 0;
    std::size_t valid_count = 0;
    bool identifiable = false;
    bool converged = false;
    std::optional<double> shape;
    std::optional<double> scale;
    std::optional<double> location;
    std::optional<double> rate;
    std::optional<double> median_life;
    std::optional<double> reliability_at_warranty;
    std::string not_computed_reason;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "cause_specific_right_censored_competing";
    std::vector<std::size_t> source_rows;
};

struct ReliabilityCifModeFacts {
    std::string failure_mode;
    std::size_t failure_count = 0;
    std::optional<double> cif_at_last_event;
    std::optional<double> cif_at_warranty;
    std::size_t point_count = 0;
};

struct ReliabilityFineGrayTermFacts {
    std::string name;
    std::optional<double> mean;
    std::optional<double> beta;
    std::optional<double> se;
    std::optional<double> hazard_ratio;
    std::optional<double> p_value;
};

struct ReliabilityLogRankGroupFacts {
    std::string label;
    int group_id = 0;
    std::size_t n = 0;
    std::size_t failures = 0;
    std::size_t censored = 0;
};

struct ReliabilityFacts {
    std::optional<double> shape;
    std::optional<std::size_t> censored_count;
    std::optional<std::size_t> failure_count;
    std::optional<std::size_t> valid_count;
    std::optional<double> median_life;
    bool identifiable = false;
    bool converged = false;
    std::string not_computed_reason;
    std::string event_encoding = "failure_suspension";
    std::string distribution;
    std::optional<double> location;
    std::optional<double> scale;
    std::optional<double> threshold;
    std::vector<RuleEvidence> rules;
    std::string evidence_type = "formula_reference";
    std::string time_unit;
    std::size_t exact_count = 0;
    std::size_t right_censored_count = 0;
    std::size_t left_censored_count = 0;
    std::size_t interval_censored_count = 0;
    std::vector<std::string> failure_modes;
    std::size_t failure_mode_distinct_count = 0;
    std::optional<double> total_exposure;
    std::size_t exposure_row_count = 0;
    std::string exposure_source;  // empty | scalar | column_sum
    // Cause-specific per-mode fits (competing modes censored). Empty = not run.
    std::string mode_fit_scheme;  // empty | cause_specific
    std::vector<ReliabilityModeFitFacts> mode_fits;
    // Aalen–Johansen CIF (competing risks). Empty = not run.
    std::string cif_algorithm_id;  // empty | aalen_johansen_cif
    std::string cif_evidence_type = "formula_reference";
    std::vector<ReliabilityCifModeFacts> cif_modes;
    // Fine–Gray subdistribution hazard. Empty algorithm = not run.
    std::string fine_gray_algorithm_id;  // empty | fine_gray_binary_ipcw | fine_gray_continuous_ipcw | fine_gray_multi_ipcw
    std::string fine_gray_evidence_type = "formula_reference";
    std::string fine_gray_kind;  // empty | binary | continuous | multi
    std::string fine_gray_target_mode;
    std::string fine_gray_covariate_name;
    std::string fine_gray_group0;
    std::string fine_gray_group1;
    bool fine_gray_converged = false;
    std::optional<double> fine_gray_covariate_mean;
    std::optional<double> fine_gray_beta;
    std::optional<double> fine_gray_se;
    std::optional<double> fine_gray_hazard_ratio;
    std::optional<double> fine_gray_p_value;
    std::string fine_gray_not_computed_reason;
    std::size_t fine_gray_target_failures = 0;
    std::size_t fine_gray_competing_failures = 0;
    std::vector<ReliabilityFineGrayTermFacts> fine_gray_terms;
    // K-group Log-rank (Kaplan-Meier stratified comparison). Empty groups = not run.
    std::optional<std::size_t> log_rank_group_count;
    std::optional<double> log_rank_chi_square;
    std::optional<double> log_rank_df;
    std::optional<double> log_rank_p_value;
    std::vector<ReliabilityLogRankGroupFacts> log_rank_groups;
    // Gray test for CIF group comparison (formula_reference; optional narrow gate).
    std::optional<double> gray_chi_square;
    std::optional<double> gray_df;
    std::optional<double> gray_p_value;
    std::optional<std::size_t> gray_group_count;
    std::string gray_not_computed_reason;
    std::string gray_algorithm_id;  // empty | gray_cif_group_test
};

struct WarrantyStratumFacts {
    std::string label;
    std::string kind;  // failure_mode | group
    double exposure = 0.0;
    std::size_t observed_failures = 0;
    std::size_t censored_count = 0;
    std::size_t valid_count = 0;
    double expected_failures = 0.0;
    double share_of_total_exposure = 0.0;
    std::string exposure_attribution;
    std::optional<double> reliability_at_warranty;  // mode-specific when fitted
    bool uses_mode_specific_reliability = false;
    std::vector<std::size_t> source_rows;
};

struct WarrantyFacts {
    double warranty_time = 0.0;
    std::string time_unit;
    double exposure = 0.0;
    double reliability_at_warranty = 0.0;
    double failure_probability = 0.0;
    double expected_failures = 0.0;
    double claims_per_1000 = 0.0;
    std::size_t observed_failures = 0;
    std::size_t censored_count = 0;
    std::size_t valid_count = 0;
    std::string model_name;
    std::string quantity_label = "prediction";
    std::string evidence_type = "formula_reference";
    std::string exposure_source;  // scalar | column_sum
    std::size_t exposure_row_count = 0;
    std::string stratum_kind;  // empty | failure_mode | group
    bool uses_pooled_reliability = true;
    bool uses_mode_specific_reliability = false;
    std::vector<WarrantyStratumFacts> strata;
};

struct ForecastFacts {
    std::optional<double> mape;
    std::optional<double> mase;
    std::optional<double> rolling_origin_mape;
    std::optional<double> rolling_origin_mase;
};

struct DescriptiveFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::optional<double> mean;
    std::optional<double> standard_deviation;
};

struct ChiSquareFacts {
    std::optional<double> statistic;
    std::optional<double> p_value;
    std::optional<double> degrees_of_freedom;
    bool expected_count_warning = false;
    std::size_t row_count = 0;
    std::size_t column_count = 0;
    std::size_t total_count = 0;
    std::size_t missing_count = 0;
    std::optional<double> likelihood_ratio_statistic;
    std::optional<double> likelihood_ratio_p_value;
    bool plot_available = false;
    std::optional<double> fisher_p_value;
    std::optional<double> odds_ratio;
    std::string method;  // empty=pearson association; fisher_exact when dedicated
    std::optional<double> max_abs_adjusted_residual;
    std::string largest_contribution_cell;
    bool residual_heatmap_available = false;
    bool percent_tables_available = false;
};

struct CrossTabFacts {
    std::size_t row_count = 0;
    std::size_t column_count = 0;
    std::size_t total_count = 0;
    std::size_t missing_count = 0;
    bool percent_tables_available = false;
};

struct ChiSquareGofFacts {
    std::optional<double> statistic;
    std::optional<double> p_value;
    std::optional<double> degrees_of_freedom;
    std::size_t category_count = 0;
    std::size_t total_count = 0;
    std::size_t missing_count = 0;
    bool expected_count_warning = false;
    std::size_t expected_below_five_count = 0;
    std::optional<double> minimum_expected_count;
    std::string validity_status = "ok";
    std::string recommendation;
    bool plot_available = false;
    std::string proportion_source = "equal";
    std::string method;  // empty=chi_square_gof; poisson=poisson_gof
    std::optional<double> lambda_hat;
};

struct McNemarFacts {
    std::size_t a = 0;
    std::size_t b = 0;
    std::size_t c = 0;
    std::size_t d = 0;
    std::size_t discordant = 0;
    std::size_t pair_count = 0;
    std::size_t missing_count = 0;
    std::optional<double> chi_square;
    std::optional<double> p_value;
    double degrees_of_freedom = 1.0;
    bool continuity_correction = true;
    std::string method = "edwards";
    bool computable = false;
};

struct CochranQFacts {
    std::size_t treatment_count = 0;
    std::size_t subject_count = 0;
    std::size_t missing_count = 0;
    std::optional<double> q_statistic;
    std::optional<double> p_value;
    double degrees_of_freedom = 0.0;
    bool computable = false;
    std::string approximation = "chi_square";
};

struct NonparametricFacts {
    std::string method;
    std::optional<double> statistic;
    std::optional<double> p_value;
    bool tie_correction = false;
    bool continuity_correction = true;
    std::string approximation = "normal";
    bool small_sample_warning = false;
    std::optional<double> effect_size;
    std::optional<double> p_value_unadjusted;
    std::size_t group_count = 0;
    std::size_t plot_point_count = 0;
    std::size_t missing_count = 0;
    std::optional<double> location_estimate;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    bool dunn_available = false;
    bool steel_dwass_available = false;
    bool nemenyi_available = false;
    std::string posthoc_method = "dunn";
    std::size_t posthoc_pair_count = 0;
    std::size_t grouping_letter_count = 0;
};

struct LogisticStepwiseStepFacts {
    std::size_t step = 0;
    std::string action;
    std::string term;
    std::optional<double> deviance;
    std::optional<double> aic;
    std::optional<double> aicc;
    std::optional<double> bic;
    std::optional<double> enter_p;
    std::optional<double> remove_p;
};

struct LogisticFacts {
    bool converged = false;
    bool complete_separation = false;
    std::optional<double> hosmer_lemeshow_statistic;
    std::optional<double> hosmer_lemeshow_p;
    std::optional<std::size_t> hosmer_lemeshow_df;
    std::size_t hosmer_lemeshow_groups = 0;
    std::string hosmer_lemeshow_status = "not_computed";
    std::size_t high_leverage_count = 0;
    std::optional<double> leverage_threshold;
    std::optional<double> maximum_leverage;
    std::optional<double> maximum_vif;
    std::size_t concordant_pairs = 0;
    std::size_t discordant_pairs = 0;
    std::size_t tied_pairs = 0;
    std::optional<double> pairs_concordance_percent;
    std::size_t true_positive = 0;
    std::size_t true_negative = 0;
    std::size_t false_positive = 0;
    std::size_t false_negative = 0;
    // Stepwise selection (Wave-4; empty method = not run)
    std::string stepwise_method;
    std::string stepwise_criterion;
    std::size_t stepwise_step_count = 0;
    std::size_t stepwise_selected_count = 0;
    std::size_t stepwise_best_step_index = 0;
    std::vector<LogisticStepwiseStepFacts> stepwise_steps;
    std::optional<double> stepwise_log_likelihood;
    std::optional<double> stepwise_aic;
    std::optional<double> stepwise_bic;
};

struct CoxRegressionCoefficientFacts {
    std::string term;
    std::optional<double> beta;
    std::optional<double> se;
    std::optional<double> z;
    std::optional<double> p_value;
    std::optional<double> hazard_ratio;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
};

struct CoxRegressionFacts {
    std::size_t n = 0;
    std::size_t events = 0;
    std::size_t censored = 0;
    bool converged = false;
    std::optional<double> log_likelihood;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "cox_ph_fixed_covariates";
    std::string ties_method = "breslow";
    std::vector<CoxRegressionCoefficientFacts> coefficients;
};

struct CoxCountingProcessFacts {
    std::size_t interval_count = 0;
    std::size_t subject_count = 0;
    std::size_t events = 0;
    std::size_t censored = 0;
    bool converged = false;
    bool robust_variance = true;
    std::optional<double> log_likelihood;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "cox_counting_process";
    std::string ties_method = "efron";
    std::vector<CoxRegressionCoefficientFacts> coefficients;
};

struct FineGrayRegressionTermFacts {
    std::string name;
    std::optional<double> mean;
    std::optional<double> beta;
    std::optional<double> se;
    std::optional<double> hazard_ratio;
    std::optional<double> p_value;
};

struct FineGrayRegressionFacts {
    std::string algorithm_id;
    std::string evidence_type = "formula_reference";
    std::string kind;
    std::string target_failure_mode;
    std::string covariate_name;
    std::string group_level_0;
    std::string group_level_1;
    bool converged = false;
    std::optional<double> covariate_mean;
    std::optional<double> beta;
    std::optional<double> se;
    std::optional<double> hazard_ratio;
    std::optional<double> p_value;
    std::string not_computed_reason;
    std::size_t n = 0;
    std::size_t target_failures = 0;
    std::size_t competing_failures = 0;
    std::vector<FineGrayRegressionTermFacts> terms;
};

struct PcaFacts {
    std::string mode = "covariance";
    std::size_t retained_component_count = 0;
    std::size_t anomaly_count = 0;
    std::size_t observation_count = 0;
    std::optional<double> t2_limit;
    std::optional<double> q_limit;
    std::optional<double> residual_ad_p;
    std::size_t diagnostic_plot_count = 0;
    bool converged = false;
};

struct KMeansFacts {
    std::size_t k = 0;
    std::size_t n = 0;
    std::size_t variable_count = 0;
    std::size_t iterations = 0;
    bool converged = false;
    bool standardized = false;
    std::optional<double> total_within_ss;
};

struct CartTreeFacts {
    std::string task = "classification";
    std::size_t n = 0;
    std::size_t predictor_count = 0;
    std::size_t max_depth = 0;
    std::size_t node_count = 0;
    std::size_t leaf_count = 0;
    std::optional<double> train_metric;
    std::string top_variable;
};

struct AdfFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::size_t lags = 0;
    std::size_t used_observations = 0;
    std::string regression = "drift";
    std::optional<double> tau;
    std::optional<double> critical_5;
    bool reject_unit_root_at_5 = false;
};

struct PoissonRegressionFacts {
    std::size_t n = 0;
    std::size_t predictor_count = 0;
    std::size_t iteration_count = 0;
    bool converged = false;
    std::optional<double> deviance;
    std::optional<double> aic;
};

struct IsolationForestFacts {
    std::size_t n = 0;
    std::size_t variable_count = 0;
    std::size_t tree_count = 0;
    std::size_t anomaly_count = 0;
    std::optional<double> score_threshold;
};

struct BootstrapMeanFacts {
    std::size_t n = 0;
    std::size_t replicates = 0;
    std::string method = "percentile";
    std::optional<double> sample_mean;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::optional<double> bca_z0;
    std::optional<double> bca_a;
    double confidence_level = 0.95;
};

struct TrendAnalysisFacts {
    std::string algorithm_id = "trend_analysis_linear_ols";
    std::size_t n = 0;
    bool used_sequential_time_index = false;
    bool mann_kendall_requested = false;
    std::optional<double> intercept;
    std::optional<double> slope;
    std::optional<double> slope_standard_error;
    std::optional<double> slope_t_statistic;
    std::optional<double> slope_p_value;
    std::optional<double> r_squared;
    std::optional<double> mann_kendall_s;
    std::optional<double> mann_kendall_z;
    std::optional<double> mann_kendall_p_value;
};

struct BootstrapTwoSampleFacts {
    std::size_t n_first = 0;
    std::size_t n_second = 0;
    std::size_t replicates = 0;
    std::string method = "percentile";
    std::optional<double> mean_first;
    std::optional<double> mean_second;
    std::optional<double> mean_difference;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::optional<double> bca_z0;
    std::optional<double> bca_a;
    double confidence_level = 0.95;
};

struct RandomizationTestFacts {
    std::size_t n_first = 0;
    std::size_t n_second = 0;
    std::size_t permutations = 0;
    std::size_t extreme_count = 0;
    bool exact_enumeration = false;
    std::string algorithm_id = "randomization_test_two_sample_mean";
    std::optional<double> mean_first;
    std::optional<double> mean_second;
    std::optional<double> mean_difference;
    std::optional<double> p_value;
};

struct ProbitReliabilityFacts {
    std::size_t n = 0;
    std::size_t iteration_count = 0;
    bool converged = false;
    std::string link = "logit";
    std::optional<double> intercept;
    std::optional<double> stress_coefficient;
    std::optional<double> ld50;
    std::optional<double> ld50_standard_error;
    std::optional<double> ld50_confidence_lower;
    std::optional<double> ld50_confidence_upper;
    std::optional<double> log_likelihood;
    std::optional<double> deviance;
    std::optional<double> aic;
};

struct HierarchicalClusterFacts {
    std::size_t n = 0;
    std::size_t variable_count = 0;
    std::size_t cluster_count = 0;
    std::size_t merge_count = 0;
    std::string linkage = "complete";
    bool standardized = false;
};

struct OrdinalLogisticFacts {
    std::size_t n = 0;
    std::size_t category_count = 0;
    std::size_t predictor_count = 0;
    std::size_t iteration_count = 0;
    bool converged = false;
    std::optional<double> log_likelihood;
    std::optional<double> aic;
};

struct NominalLogisticFacts {
    std::size_t n = 0;
    std::size_t category_count = 0;
    std::size_t logit_count = 0;
    std::size_t predictor_count = 0;
    std::size_t iteration_count = 0;
    bool converged = false;
    std::optional<double> log_likelihood;
    std::optional<double> aic;
    std::optional<double> g_p_value;
    std::string reference_category;
};

struct NonparametricCapabilityFacts {
    std::size_t n = 0;
    double tolerance_k = 6.0;
    std::optional<double> cnp;
    std::optional<double> cnpl;
    std::optional<double> cnpu;
    std::optional<double> cnpk;
    std::optional<double> median;
    std::optional<double> lower_percentile;
    std::optional<double> upper_percentile;
    std::optional<double> observed_ppm_below;
    std::optional<double> observed_ppm_above;
    std::optional<double> observed_ppm_total;
    std::vector<double> histogram_bin_edges;
    std::vector<double> histogram_bin_counts;
};

struct AcceleratedLifeFacts {
    std::size_t n = 0;
    std::size_t failure_count = 0;
    std::size_t censored_count = 0;
    std::size_t stress_level_count = 0;
    bool converged = false;
    std::string transform = "arrhenius";
    std::optional<double> shape;
    std::optional<double> log_likelihood;
    std::optional<double> use_stress_celsius;
    std::optional<double> b10_at_use_stress;
    std::optional<double> b50_at_use_stress;
    std::optional<double> b90_at_use_stress;
};

struct ClassificationScore {
    std::string method;
    double accuracy = 0.0;
    double balanced_accuracy = 0.0;
    double macro_f1 = 0.0;
    std::size_t errors = 0;
};

struct RegularizedRegressionFacts {
    std::size_t n = 0;
    std::size_t batches = 0;
    std::size_t nonzero = 0;
    double training_rmse = 0;
    double validation_rmse = 0;
    double validation_mae = 0;
    std::optional<double> validation_r_squared;
    std::optional<FittedRegularizedModel> fitted_model;
};

struct DiscriminantFacts {
    std::size_t n = 0;
    std::size_t class_count = 0;
    std::size_t predictor_count = 0;
    std::optional<double> train_accuracy;
    std::vector<ClassificationScore> validation;
};

struct CcfFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::size_t max_lag = 0;
    std::optional<double> band_half_width;
    std::optional<double> ccf_at_zero;
};

struct CorrelogramFacts {
    std::size_t variable_count = 0;
    std::string method = "pearson";
    std::size_t pair_count = 0;
};

struct StepwiseRegressionFacts {
    std::size_t n = 0;
    std::size_t candidate_count = 0;
    std::size_t selected_count = 0;
    std::size_t step_count = 0;
    std::size_t best_step_index = 0;
    std::string method = "stepwise";
    std::string criterion = "alpha";
    std::optional<double> r_squared;
    std::optional<double> adjusted_r_squared;
    std::optional<double> best_aicc;
    std::optional<double> best_bic;
};

struct BestSubsetsRegressionFacts {
    std::size_t n = 0;
    std::size_t candidate_count = 0;
    std::size_t model_count = 0;
    std::size_t models_per_size = 1;
    std::optional<double> best_r_squared;
    std::optional<double> best_adjusted_r_squared;
    std::optional<std::size_t> best_predictor_count;
};

struct KmIntervalFacts {
    std::size_t n = 0;
    std::size_t exact_count = 0;
    std::size_t left_censored_count = 0;
    std::size_t right_censored_count = 0;
    std::size_t interval_censored_count = 0;
    std::size_t iteration_count = 0;
    bool converged = false;
    bool identifiable = false;
    std::optional<double> median_life;
    // Simplified Turnbull NPMLE — formula_reference only; never vendor_oracle/golden.
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "turnbull_npmle_simplified_grid";
    std::string gate_status = "open_with_limits";  // not vendor-aligned
    bool research_preview = false;
    bool classic_km_equivalent = false;  // true only when all observations are exact
};

struct PlackettBurmanFacts {
    std::size_t factor_count = 0;
    std::size_t run_count = 0;
    std::size_t center_point_count = 0;
};

struct RandomForestFacts {
    std::string task = "classification";
    std::size_t n = 0;
    std::size_t predictor_count = 0;
    std::size_t n_trees = 0;
    std::size_t max_depth = 0;
    std::optional<double> train_metric;
    std::optional<double> oob_metric;
    std::string top_variable;
    std::string disclosure =
        "Bagging CART ensemble; NOT TreeNet / Minitab Random Forests aligned.";
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "bagged_cart_random_forest";
};

struct WeibayesFacts {
    std::size_t n = 0;
    std::size_t failure_count = 0;
    std::size_t censored_count = 0;
    double shape_prior = 2.0;
    std::optional<double> scale;
    bool zero_failure_bound = false;
    std::optional<double> b10;
    std::optional<double> b50;
    std::optional<double> b90;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "weibayes_fixed_shape";
};

struct TaguchiOrthogonalFacts {
    std::string array = "L8";
    std::size_t factor_count = 0;
    std::size_t run_count = 0;
    std::size_t levels_per_factor = 2;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "taguchi_orthogonal_l8_l9_l12";
};

struct DistributionCalculatorFacts {
    std::string distribution = "normal";
    std::string operation = "cdf";
    double param1 = 0.0;
    double param2 = 1.0;
    double param3 = 1.0;
    double value = 0.0;
    std::optional<double> result;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "distribution_calculator_reuse";
};

struct TaguchiAnalyzeFacts {
    std::string sn_type = "larger";
    std::size_t factor_count = 0;
    std::size_t response_count = 0;
    std::size_t run_count = 0;
    std::optional<double> top_delta;
    std::string top_factor;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "taguchi_analyze_static_sn";
};

struct MixtureDesignFacts {
    std::size_t component_count = 0;
    std::size_t degree = 2;
    std::size_t run_count = 0;
    std::string design_kind = "simplex_lattice";
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "mixture_simplex_lattice_m2";
};

struct NhppRepairableFacts {
    std::size_t failure_count = 0;
    double truncation_time = 0.0;
    std::optional<double> beta;
    std::optional<double> lambda;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "nhpp_crow_amsaa_mle";
};

struct ReliabilityTestPlanFacts {
    double shape_beta = 1.0;
    double target_reliability = 0.9;
    double confidence_level = 0.9;
    double test_time = 1.0;
    double mission_time = 1.0;
    double time_ratio_delta = 1.0;
    std::size_t allowed_failures = 0;
    std::optional<std::size_t> sample_size;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "reliability_demo_test_plan_weibull";
};

struct MixtureAnalyzeFacts {
    std::size_t component_count = 0;
    std::size_t observation_count = 0;
    std::string model_order = "linear";
    std::optional<double> r_squared;
    std::size_t term_count = 0;
    bool has_process_variable = false;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "mixture_scheffe_ols";
};

struct GlmTwoWayFacts {
    std::size_t observation_count = 0;
    bool include_interaction = true;
    bool design_balanced = true;
    std::optional<double> residual_normality_p;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "glm_two_way_type3";
};

struct AnalyzeVariabilityFacts {
    std::size_t run_count = 0;
    std::size_t factor_count = 0;
    std::size_t replicate_count = 0;
    std::string estimation_method = "lse";
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "analyze_variability_ln_sigma_lse";
};

struct FactorAnalysisFacts {
    std::size_t observation_count = 0;
    std::size_t variable_count = 0;
    std::size_t retained_factor_count = 0;
    bool varimax_applied = false;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "factor_analysis_pca_extraction";
};

struct BinaryResponseDoeFacts {
    std::size_t design_row_count = 0;
    std::size_t expanded_observation_count = 0;
    std::size_t factor_count = 0;
    std::size_t event_count = 0;
    std::size_t trial_count = 0;
    bool include_ab_interaction = true;
    bool converged = false;
    double deviance = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "binary_response_doe_logit_irwls";
};

struct ClusterVariablesFacts {
    std::size_t observation_count = 0;
    std::size_t variable_count = 0;
    std::size_t merge_count = 0;
    std::string linkage;
    double max_distance = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "cluster_variables_corr_hclust";
};

struct GlmThreeFactorFacts {
    std::size_t observation_count = 0;
    bool include_ab_interaction = true;
    bool include_ac_interaction = true;
    bool include_bc_interaction = true;
    bool design_balanced = true;
    std::optional<double> residual_normality_p;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "glm_three_factor_type3";
};

struct LifeDataRegressionFacts {
    std::size_t observation_count = 0;
    std::size_t failure_count = 0;
    std::size_t censored_count = 0;
    std::size_t covariate_count = 0;
    bool converged = false;
    double shape = 0.0;
    std::string distribution = "weibull";
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "life_data_regression_weibull_mle";
};

struct ExpandedGageUnbalancedFacts {
    std::size_t observation_count = 0;
    std::size_t part_count = 0;
    std::size_t operator_count = 0;
    bool design_balanced = true;
    bool has_additional_factor = false;
    double ndc = 0.0;
    bool ndc_available = false;
    double gage_rr_percent_study_var = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "expanded_gage_unbalanced_glm_varcomp";
};

struct SplitPlotAnalyzeFacts {
    std::size_t observation_count = 0;
    std::size_t whole_plot_count = 0;
    bool include_htc_etc_interaction = true;
    bool include_etc_interaction = true;
    double wp_r_squared = 0.0;
    double sp_r_squared = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "split_plot_analyze_wp_sp";
};

struct MixtureProcessVariableFacts {
    std::size_t component_count = 0;
    std::size_t observation_count = 0;
    std::string component_order = "linear";
    bool include_component_process_interaction = true;
    double r_squared = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "mixture_process_variable_scheffe_ols";
};

struct ManovaOneWayFacts {
    std::size_t observation_count = 0;
    std::size_t response_count = 0;
    std::size_t group_count = 0;
    bool wilks = true;
    bool pillai = true;
    bool lawley_hotelling = true;
    bool roy = true;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "manova_one_way_multivariate";
};

struct GeneralManovaFacts {
    std::size_t observation_count = 0;
    std::size_t response_count = 0;
    std::size_t effect_count = 0;
    bool has_covariate = false;
    bool has_interaction = false;
    bool wilks = true;
    bool pillai = true;
    bool lawley_hotelling = true;
    bool roy = true;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "general_manova_type3_sscp";
};

struct MixedEffectsRemlFacts {
    std::size_t observation_count = 0;
    std::size_t random_level_count = 0;
    std::size_t random_factor_count = 1;
    std::size_t fixed_term_count = 0;
    bool converged = false;
    double residual_variance = 0.0;
    double random_variance = 0.0;
    double random_variance_b = 0.0;
    std::string reml_method = "newton";
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "mixed_effects_reml_variance";
};

struct BinaryDoeProbitFacts {
    std::size_t design_row_count = 0;
    std::size_t expanded_observation_count = 0;
    std::size_t factor_count = 0;
    std::string link = "probit";
    bool converged = false;
    std::size_t iteration_count = 0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "binary_doe_probit_irwls";
};

struct LifeDataLognormalFacts {
    std::size_t observation_count = 0;
    std::size_t failure_count = 0;
    std::size_t censored_count = 0;
    std::size_t covariate_count = 0;
    bool converged = false;
    double log_sigma = 0.0;
    double log_likelihood = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "life_data_lognormal_mle";
};

struct SimpleCorrespondenceFacts {
    std::size_t observation_count = 0;
    std::size_t row_level_count = 0;
    std::size_t column_level_count = 0;
    std::size_t component_count = 0;
    double total_inertia = 0.0;
    double chi_square = 0.0;
    bool include_row_plot = true;
    bool include_column_plot = true;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "simple_correspondence_svd";
};

struct MultipleCorrespondenceFacts {
    std::size_t observation_count = 0;
    std::size_t variable_count = 0;
    std::size_t category_count = 0;
    std::size_t column_count = 0;
    std::size_t component_count = 0;
    double total_inertia = 0.0;
    double chi_square = 0.0;
    bool include_column_plot = true;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "multiple_correspondence_burt";
};

struct NonlinearRegressionFacts {
    std::size_t observation_count = 0;
    std::string model_id;
    std::string algorithm;
    bool converged = false;
    std::size_t iteration_count = 0;
    double sse = 0.0;
    double mse = 0.0;
    double s = 0.0;
    double r_squared = 0.0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "nonlinear_regression_gn_lm";
};

struct SplitPlotDesignFacts {
    std::size_t factor_count = 0;
    std::size_t run_count = 0;
    std::size_t whole_plot_count = 0;
    std::size_t htc_factor_index = 0;
    std::string htc_factor_name;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "split_plot_design_2level";
};

struct PlsRegressionFacts {
    std::size_t observation_count = 0;
    std::size_t predictor_count = 0;
    std::size_t response_count = 1;
    std::size_t selected_component_count = 0;
    double r_squared = 0.0;
    // Present only when leave-one-out cross-validation was run.
    std::optional<double> press;
    std::optional<double> r_squared_pred;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "pls_regression_nipals";
};

struct OrthogonalRegressionFacts {
    std::size_t observation_count = 0;
    bool fit_intercept = true;
    std::optional<double> slope;
    std::optional<double> intercept;
    std::optional<double> slope_standard_error;
    std::optional<double> slope_ci_lower;
    std::optional<double> slope_ci_upper;
    double s_xx = 0.0;
    double s_yy = 0.0;
    double s_xy = 0.0;
    double confidence_level = 0.95;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "orthogonal_regression_mle_equal_variance";
};

struct DefinitiveScreeningDesignFacts {
    std::size_t factor_count = 0;
    std::size_t run_count = 0;
    std::size_t center_replicates = 0;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "definitive_screening_design_conference";
};

struct AnalyzeDefinitiveScreeningFacts {
    std::size_t observation_count = 0;
    std::size_t factor_count = 0;
    std::size_t active_main_effect_count = 0;
    std::size_t active_second_order_count = 0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "analyze_definitive_screening_yme_y2nd";
};

struct MixtureExtremeVerticesDesignFacts {
    std::size_t component_count = 0;
    std::size_t vertex_count = 0;
    std::size_t run_count = 0;
    std::size_t degree = 2;
    std::size_t constraint_count = 0;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "mixture_extreme_vertices_xvert";
};

struct DoeDOptimalFacts {
    std::size_t factor_count = 0;
    std::size_t candidate_count = 0;
    std::size_t run_count = 0;
    std::size_t model_term_count = 0;
    bool include_interactions = false;
    double log_det = 0.0;
    std::size_t exchange_iterations = 0;
    std::size_t random_starts_used = 0;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "doe_d_optimal_fedorov";
};

struct DesignGenerationFacts {
    std::string design_kind;   // ccd | bbd | d_optimal
    std::string ccd_variant;   // ccc | cci | ccf | empty for BBD
    std::string design_source_id;
    std::size_t factor_count = 0;
    std::size_t run_count = 0;
    std::size_t cube_count = 0;
    std::size_t star_count = 0;
    std::size_t edge_count = 0;
    std::size_t center_count = 0;
    double alpha = 1.0;
    bool allow_beyond_range = false;
    bool beyond_range_detected = false;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string evidence_type = "formula_reference";
};

struct VarianceFacts {
    std::string method;
    std::optional<double> statistic;
    std::optional<double> p_value;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::size_t group_count = 0;
};

struct ProportionFacts {
    std::string kind = "one_sample";
    std::size_t events = 0;
    std::size_t trials = 0;
    std::optional<double> proportion;
    std::optional<std::size_t> second_events;
    std::optional<std::size_t> second_trials;
    std::optional<double> second_proportion;
    std::optional<double> difference;
    std::optional<double> hypothesized;
    std::string method;
    std::string ci_method;
    std::optional<double> p_value;
    std::optional<double> fisher_p_value;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::string assumption_status = "not_verified";
};

struct BoxCoxFacts {
    double lambda = 0.0;
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::optional<double> transformed_standard_deviation;
    bool rounded_lambda = true;
    std::string assumption_status = "not_verified";
};

struct PoissonRateFacts {
    std::string kind;
    std::size_t events = 0;
    double exposure = 0.0;
    std::optional<double> rate;
    std::optional<std::size_t> second_events;
    std::optional<double> second_exposure;
    std::optional<double> second_rate;
    std::optional<double> hypothesized;
    std::string method;
    std::string comparison = "difference";
    std::optional<double> ratio;
    std::optional<double> ratio_ci_lower;
    std::optional<double> ratio_ci_upper;
    std::optional<double> z_statistic;
    std::optional<double> p_value;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::string assumption_status = "not_verified";
};

struct EquivalenceFacts {
    std::string kind;
    std::optional<double> difference;
    std::optional<double> lower;
    std::optional<double> upper;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::optional<double> p_lower;
    std::optional<double> p_upper;
    std::optional<double> alpha;
    std::string ci_method = "tost_1_minus_alpha";
    bool within_limits = false;
    bool both_pvalues_below_alpha = false;
    std::string assumption_status = "not_verified";
};

struct TTestFacts {
    std::string kind;
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::optional<double> mean;
    std::optional<double> difference;
    std::optional<double> p_value;
    std::optional<double> ci_lower;
    std::optional<double> ci_upper;
    std::string variance_method;
    std::string assumption_status = "not_verified";
    // one_sample_z
    std::optional<double> z_statistic;
    std::optional<double> known_sigma;
    std::optional<double> sample_standard_deviation;
};

struct NormalityFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::string method = "anderson_darling";
    std::string decision = "not_computed";
    std::optional<double> p_value;
    std::optional<double> anderson_darling;
    std::optional<double> ryan_joiner_r;
    double alpha = 0.05;
    std::string assumption_status = "not_verified";
};

struct CorrelationFacts {
    std::string method = "pearson";
    std::size_t variable_count = 0;
    std::size_t n = 0;
    std::size_t missing_skipped = 0;
    std::string assumption_status = "not_verified";
    bool covariance_available = false;
    bool partial_available = false;
};

struct AcceptanceSamplingFacts {
    std::size_t sample_size = 0;
    std::size_t acceptance_number = 0;
    std::optional<std::size_t> lot_size;
    std::string model = "binomial";
    std::optional<double> aql;
    std::optional<double> rql;
    std::optional<double> pa_at_aql;
    std::optional<double> pa_at_rql;
    std::size_t oc_point_count = 0;
    bool designed = false;
    std::optional<double> alpha;
    std::optional<double> beta;
};

struct OcCurveFacts {
    std::string kind;  // xbar | p | c
    double sigma_multiplier = 3.0;
    std::optional<double> in_control_value;
    std::vector<std::size_t> subgroup_sizes;
    // 与 subgroup_sizes 一一对应（C 图只有一项）。
    std::vector<double> false_alarm_probabilities;
    std::vector<double> in_control_arls;
    std::size_t point_count = 0;
};

struct AnomFacts {
    double overall_mean = 0.0;
    double pooled_sd = 0.0;
    double udl = 0.0;
    double ldl = 0.0;
    double alpha = 0.05;
    std::size_t group_count = 0;
    std::size_t total_n = 0;
    std::size_t outside_count = 0;
    std::string decision_limit_method;
};

struct AnomAttributeFacts {
    std::string distribution;
    double center = 0.0;
    double scale = 0.0;
    double udl = 0.0;
    double ldl = 0.0;
    double alpha = 0.05;
    std::size_t group_count = 0;
    std::size_t equal_sample_size = 0;
    std::size_t outside_count = 0;
    std::string decision_limit_method;
    bool normal_approx_valid = true;
};

struct OutlierTestFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::optional<double> mean;
    std::optional<double> standard_deviation;
    std::optional<double> g_statistic;
    std::optional<double> p_value;
    std::optional<double> outlier_value;
    std::optional<std::size_t> source_row;
    std::string direction;
    std::string alternative = "two_sided";
    double alpha = 0.05;
    std::string assumption_status = "not_verified";
    std::string method = "grubbs";
    std::optional<double> dixon_r;
    std::optional<double> critical_value;
};

struct RunChartFacts {
    std::size_t n = 0;
    std::optional<double> median;
    std::size_t runs_about_median = 0;
    std::size_t runs_up_down = 0;
    std::optional<double> p_clustering;
    std::optional<double> p_mixtures;
    std::optional<double> p_trends;
    std::optional<double> p_oscillation;
    std::size_t missing_count = 0;
};

struct ZoneChartFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::optional<double> center;
    std::optional<double> sigma;
    double signal_threshold = 8.0;
    std::size_t signal_count = 0;
};

struct ZmrFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::size_t group_count = 0;
    bool used_sample_parameters = true;
    std::optional<double> average_mr;
    std::size_t z_out_of_control_count = 0;
};

struct MovingAverageChartFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    int window = 3;
    double limit_sigma = 3.0;
    std::optional<double> center;
    std::optional<double> sigma_within;
    std::size_t out_of_control_count = 0;
};

struct CauseEffectFacts {
    std::string effect;
    std::size_t category_count = 0;
    std::size_t cause_count = 0;
    std::size_t missing_count = 0;
};

struct DistributionIdentificationFacts {
    std::string best_distribution;
    std::optional<double> best_anderson_darling;
    std::optional<double> best_p_value;
    bool did_not_change_capability_defaults = true;
};

struct PowerFacts {
    std::optional<double> power;
    std::optional<double> effect_size;
    std::string mode;
    std::optional<std::size_t> sample_size;
    std::optional<double> target;
    std::optional<double> actual_power;
};

struct AcfPacfFacts {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    std::size_t max_lag = 0;
    std::string confidence_band_method = "white_noise_fixed";
    std::optional<double> band_half_width;
    std::optional<double> alpha;
    bool ljung_box_available = false;
    std::optional<double> ljung_box_statistic;
    std::optional<double> ljung_box_p_value;
};

struct GraphGalleryFacts {
    std::string gallery_kind;
    std::string delegated_command_id;
    std::size_t plot_count = 0;
    std::string evidence_type = "graph_reference";
    std::string algorithm_id = "graph_gallery";
};

struct ChiSquareMosaicLinkFacts {
    std::string algorithm_id = "chi_square_mosaic_link";
    std::string evidence_type = "orchestration";
    std::string delegated_chi_command = "chi_square";
    std::string delegated_mosaic_command = "mosaic_plot";
    std::size_t category_column_count = 0;
    std::size_t table_count = 0;
    std::size_t plot_count = 0;
    std::optional<double> chi_square_statistic;
    std::optional<double> chi_square_p_value;
    std::optional<double> max_abs_adjusted_residual;
    std::size_t mosaic_combination_count = 0;
    bool chi_square_available = false;
    bool mosaic_available = false;
    bool residual_heatmap_available = false;
    std::string table_mode;
};

struct EdaPlotFacts {
    std::string kind;
    std::size_t n = 0;  // display-side plotted / aggregated N
    std::optional<double> bandwidth;
    std::size_t category_count = 0;  // display-side
    std::size_t x_bins = 0;
    std::size_t y_bins = 0;
    bool sorted_by_count = false;
    bool has_cumulative_percent = false;
    // Phase 7 visibility contract
    std::size_t hidden_count = 0;
    std::size_t excluded_count = 0;
    std::size_t analysis_eligible_n = 0;
    std::size_t display_eligible_n = 0;
    bool hidden_excluded_distinct = true;
    // Dual-line persistence: analysis-side aggregates (include hidden, omit excluded)
    std::size_t analysis_n = 0;
    std::size_t analysis_category_count = 0;
    // Controlled facet orchestration (scatter first)
    bool facet_enabled = false;
    std::size_t facet_panel_count = 0;
    std::size_t facet_level_count = 0;
    std::size_t facet_truncated_levels = 0;
    int facet_max_panels = 0;
};

struct ParetoFacts {
    std::string largest_category;
    std::optional<double> largest_count;
    std::optional<double> largest_percent;
    std::optional<double> top_categories_percent;
};

struct QualityEvidence {
    std::string method_version = "1";
    std::size_t valid_count = 0;
    std::size_t missing_count = 0;
    std::size_t omitted_count = 0;
    std::vector<std::size_t> source_rows;
    std::string parameter_source = "estimated";
    std::string assumption_status = "not_verified";
    std::string not_computed_reason;
    std::optional<double> alpha;
    std::optional<double> confidence_level;
    std::optional<double> degrees_of_freedom;
};

struct MethodMetadata {
    std::string algorithm;
    std::string version = "1";
    std::string parameters;
    std::string missing_policy = "skip_missing";
    std::string estimation_method;
    std::vector<RowId> source_rows;
    std::vector<std::string> diagnostic_codes;
    std::string assumption_status = "not_verified";
    std::string parameter_source;
    std::size_t valid_count = 0;
    std::size_t missing_count = 0;
    std::string not_computed_reason;
};

struct HistoricalT2Facts {
    std::string model_id;
    std::size_t history_count = 0;
    std::size_t history_skipped = 0;
    std::size_t variable_count = 0;
    std::size_t monitored_count = 0;
    std::size_t skipped_count = 0;
    std::size_t alarm_count = 0;
    std::size_t first_alarm_row = 0; // Worksheet row, 1-based. Zero means none.
    double alpha = 0.0;
    double upper_limit = 0.0;
    double maximum = 0.0;
    bool imported = false;
};

struct MeanShiftFacts {
    std::size_t observation_count = 0;
    std::size_t minimum_length = 0;
    double penalty = 0.0;
    double residual_sse = 0.0;
    bool automatic = false;
    // First worksheet row of each new segment, 1-based. Never includes n+1.
    std::vector<std::size_t> starts;
};

struct InterpretationFacts {
    std::optional<HistoricalT2Facts> historical_t2;
    std::optional<MeanShiftFacts> mean_shift;
    std::optional<CapabilityFacts> capability;
    std::optional<BatchCapabilityFacts> batch_capability;
    std::optional<SpcFacts> spc;
    std::optional<MultivariateSpcFacts> multivariate_spc;
    std::optional<DoeFacts> doe;
    std::optional<RsmFacts> rsm;
    std::optional<MsaFacts> msa;
    std::optional<ReliabilityFacts> reliability;
    std::optional<WarrantyFacts> warranty;
    std::optional<ForecastFacts> forecast;
    std::optional<PowerFacts> power;
    std::optional<AcfPacfFacts> acf_pacf;
    std::optional<EdaPlotFacts> eda;
    std::optional<GraphGalleryFacts> graph_gallery;
    std::optional<ChiSquareMosaicLinkFacts> chi_square_mosaic_link;
    std::optional<ParetoFacts> pareto;
    std::optional<RegressionFacts> regression;
    std::optional<AnovaFacts> anova;
    std::optional<DescriptiveFacts> descriptive;
    std::optional<ChiSquareFacts> chi_square;
    std::optional<CrossTabFacts> cross_tab;
    std::optional<ChiSquareGofFacts> chi_square_gof;
    std::optional<McNemarFacts> mcnemar;
    std::optional<CochranQFacts> cochran_q;
    std::optional<NonparametricFacts> nonparametric;
    std::optional<LogisticFacts> logistic;
    std::optional<DistributionIdentificationFacts> distribution_identification;
    std::optional<PcaFacts> pca;
    std::optional<KMeansFacts> kmeans;
    std::optional<CartTreeFacts> cart_tree;
    std::optional<AdfFacts> adf;
    std::optional<PoissonRegressionFacts> poisson_regression;
    std::optional<IsolationForestFacts> isolation_forest;
    std::optional<BootstrapMeanFacts> bootstrap_mean;
    std::optional<TrendAnalysisFacts> trend_analysis;
    std::optional<BootstrapTwoSampleFacts> bootstrap_two_sample;
    std::optional<RandomizationTestFacts> randomization_test;
    std::optional<ProbitReliabilityFacts> probit_reliability;
    std::optional<HierarchicalClusterFacts> hierarchical_cluster;
    std::optional<OrdinalLogisticFacts> ordinal_logistic;
    std::optional<NominalLogisticFacts> nominal_logistic;
    std::optional<NonparametricCapabilityFacts> nonparametric_capability;
    std::optional<CoxRegressionFacts> cox_regression;
    std::optional<CoxCountingProcessFacts> cox_counting_process;
    std::optional<FineGrayRegressionFacts> fine_gray_regression;
    std::optional<AcceleratedLifeFacts> accelerated_life;
    std::optional<RegularizedRegressionFacts> regularized_regression;
    std::optional<DiscriminantFacts> discriminant;
    std::optional<CcfFacts> ccf;
    std::optional<CorrelogramFacts> correlogram;
    std::optional<StepwiseRegressionFacts> stepwise_regression;
    std::optional<BestSubsetsRegressionFacts> best_subsets_regression;
    std::optional<KmIntervalFacts> km_interval;
    std::optional<PlackettBurmanFacts> plackett_burman;
    std::optional<RandomForestFacts> random_forest;
    std::optional<WeibayesFacts> weibayes;
    std::optional<TaguchiOrthogonalFacts> taguchi_orthogonal;
    std::optional<DistributionCalculatorFacts> distribution_calculator;
    std::optional<TaguchiAnalyzeFacts> taguchi_analyze;
    std::optional<MixtureDesignFacts> mixture_design;
    std::optional<NhppRepairableFacts> nhpp_repairable;
    std::optional<ReliabilityTestPlanFacts> reliability_test_plan;
    std::optional<MixtureAnalyzeFacts> mixture_analyze;
    std::optional<GlmTwoWayFacts> glm_two_way;
    std::optional<AnalyzeVariabilityFacts> analyze_variability;
    std::optional<FactorAnalysisFacts> factor_analysis;
    std::optional<BinaryResponseDoeFacts> binary_response_doe;
    std::optional<ClusterVariablesFacts> cluster_variables;
    std::optional<GlmThreeFactorFacts> glm_three_factor;
    std::optional<LifeDataRegressionFacts> life_data_regression;
    std::optional<ExpandedGageUnbalancedFacts> expanded_gage_unbalanced;
    std::optional<SplitPlotAnalyzeFacts> split_plot_analyze;
    std::optional<MixtureProcessVariableFacts> mixture_process_variable;
    std::optional<ManovaOneWayFacts> manova_one_way;
    std::optional<GeneralManovaFacts> general_manova;
    std::optional<MixedEffectsRemlFacts> mixed_effects_reml;
    std::optional<BinaryDoeProbitFacts> binary_doe_probit;
    std::optional<LifeDataLognormalFacts> life_data_lognormal;
    std::optional<SimpleCorrespondenceFacts> simple_correspondence;
    std::optional<MultipleCorrespondenceFacts> multiple_correspondence;
    std::optional<NonlinearRegressionFacts> nonlinear_regression;
    std::optional<SplitPlotDesignFacts> split_plot_design;
    std::optional<PlsRegressionFacts> pls_regression;
    std::optional<OrthogonalRegressionFacts> orthogonal_regression;
    std::optional<DefinitiveScreeningDesignFacts> definitive_screening_design;
    std::optional<AnalyzeDefinitiveScreeningFacts> analyze_definitive_screening;
    std::optional<MixtureExtremeVerticesDesignFacts> mixture_extreme_vertices_design;
    std::optional<DesignGenerationFacts> design_generation;
    std::optional<DoeDOptimalFacts> doe_d_optimal;
    std::optional<VarianceFacts> variance;
    std::optional<MultiVariFacts> multi_vari;
    std::optional<VariabilityFacts> variability;
    std::optional<ToleranceFacts> tolerance;
    std::optional<ProportionFacts> proportion;
    std::optional<BoxCoxFacts> box_cox;
    std::optional<PoissonRateFacts> poisson_rate;
    std::optional<EquivalenceFacts> equivalence;
    std::optional<TTestFacts> t_test;
    std::optional<NormalityFacts> normality;
    std::optional<CorrelationFacts> correlation;
    std::optional<AcceptanceSamplingFacts> acceptance_sampling;
    std::optional<OcCurveFacts> oc_curve;
    std::optional<AnomFacts> anom;
    std::optional<AnomAttributeFacts> anom_attribute;
    std::optional<OutlierTestFacts> outlier_test;
    std::optional<RunChartFacts> run_chart;
    std::optional<ZoneChartFacts> zone_chart;
    std::optional<ZmrFacts> z_mr;
    std::optional<MovingAverageChartFacts> moving_average;
    std::optional<CauseEffectFacts> cause_effect;
};

// G9 Formula Substitution (Show Your Work): runtime bindings for an OutputPage.
struct FormulaBinding {
    std::string symbol;
    std::string label;
    std::string value;  // display string
    std::string role;   // input | intermediate | result
};

struct ComputationStep {
    int order = 0;
    std::string description;
    std::string expression_before;
    std::string expression_after;
    std::string value;
};

struct ComputationTrace {
    std::string formula_id;
    std::string title;
    std::string plain_formula;
    std::string substituted_text;
    std::vector<FormulaBinding> bindings;
    std::vector<ComputationStep> steps;  // B-class optional
    std::string result_symbol;
    std::string result_value;
    std::string evidence_type = "formula_reference";  // or display_summary
    std::string primary_url;
    std::string command_id;
};

// 产生某个结果页时，分析设置对话框里填的内容。
// 角色里存列名而不是列序号：删列或换工作表后序号会指到别的列上。
struct AnalysisDialogRecord {
    std::string command_id;
    std::map<std::string, std::vector<std::string>> role_columns;
    std::map<std::string, std::string> input_texts;
    bool advanced_expanded = false;
};

struct OutputPage {
    std::string id;
    std::string title;
    std::string method_name;
    std::string parameter_summary;
    // Stable analysis_commands id used by G9 attach / formula registry jump.
    std::string analysis_command_id;
    AnalysisConfiguration configuration;
    std::vector<StatisticTable> tables;
    std::vector<PlotSpec> plots;
    std::vector<DiagnosticMessage> diagnostics;
    std::vector<InterpretationSection> interpretation;
    InterpretationFacts facts;
    MethodMetadata method_metadata;
    // Optional worksheet payload for design generators (CCD/BBD) — UI may replace active sheet.
    std::optional<DataTable> worksheet_export;
    std::vector<ComputationTrace> computation_traces;
    // Empty on legacy results. Never infer a binding from row counts alone.
    std::string source_data_fingerprint;
    std::string source_worksheet_name;
    // 专用对话框产生的结果页若没有这项，此时不能“修改设置并重算”。
    std::optional<AnalysisDialogRecord> dialog_record;
};

}  // namespace datalab::domain
