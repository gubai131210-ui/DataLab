# DataLab 样例库

[返回项目首页](../README.md) · [第一次使用](本批使用说明.md) · [统计口径](../docs/statistical-methodology.md)

选一个问题，打开对应的 CSV，下载原始文件，再从 **数据 → 导入数据** 载入。每个案例的操作说明都列出了需要选择的列。打开已保存的 `.dlab` 项目请用 **文件 → 打开项目**。

## 从三个小案例开始

| 想弄清的问题 | 数据 | 可以核对的结果 |
| --- | --- | --- |
| 哪类缺陷影响最大？ | [6 行缺陷汇总](capability/pareto/official_primary/data.csv) | [柏拉图](capability/pareto/README.md)中，前三类占总次数的 82.5% |
| 提高温度就能提高强度吗？ | [12 行模拟试验](doe_response/temperature_pressure.csv) | [交互作用图](doe_response/README.md)中，低压组增加 12，高压组减少 4 |
| 89% 的分类准确率够用吗？ | [10 批模拟记录](statistical_inference/classification_batches.csv) | [按批次验证](../docs/research/classification-validation-2026-12-12.md)发现 K 近邻把 4 件高电阻样本判成了 OK |

## 测量与过程控制

| 数据特征 | 选用方法与操作说明 | 示例文件 |
| --- | --- | --- |
| 反复测量一件已知参考值的样品 | [Type 1](measurement_system/README.md#单件重复测量) | [单件重复测量](measurement_system/msa_type1.csv) |
| 多人反复测量同一批零件 | [交叉量具 R&R](measurement_system/README.md) | [交叉设计](measurement_system/gage_rr_crossed.csv) |
| 每人测不同零件，或检验结论是合格与否 | [嵌套量具 R&R、属性一致性](doe_msa_forecasting_pca/README.md) | [嵌套设计](doe_msa_forecasting_pca/nested_gage_rr.csv) · [属性判定](doe_msa_forecasting_pca/attribute_agreement.csv) |
| 连续测量，每次抽取一组 | [Xbar-R、Xbar-S、正态性](control_charts/variables_subgroups/README.md) | [固定组长](control_charts/variables_subgroups/fixed_subgroups.csv) · [子组标签](control_charts/variables_subgroups/labelled_subgroups.csv) |
| 需要关注持续的小幅漂移 | [EWMA、CUSUM](control_charts/time_weighted/README.md) | [指数加权](control_charts/time_weighted/ewma.csv) · [累积和](control_charts/time_weighted/cusum.csv) |
| 按批统计不合格件数或缺陷次数 | [P、NP、C、U 图](control_charts/attribute_charts/README.md) | [件数](control_charts/attribute_charts/p_np_defectives.csv) · [次数](control_charts/attribute_charts/u_defects.csv) |
| 计数数据的离散程度与普通 P/U 图假设不符 | [Laney P′、U′ 图](control_charts/laney/README.md) | [不合格率](control_charts/laney/laney_p.csv) · [单位缺陷数](control_charts/laney/laney_u.csv) |
| 已有规格上下限，需要比较波动与公差 | [过程能力与规格设置](capability/README.md) | [活塞环直径](capability/PistonRingDiameter.csv) · [销长度](capability/PinLength.csv) |

## 差异、建模与预测

| 想解决的问题 | 操作说明 | 示例文件 |
| --- | --- | --- |
| 比较机台均值，兼顾方差不齐 | [t 检验、单因素 ANOVA、Welch](statistical_inference/README.md) | [三台机的读数](statistical_inference/welch_machines.csv) |
| 比较两个因子及其交互作用 | [双因素 ANOVA](anova_factorial/README.md) · [DOE 响应分析](doe_response/README.md) | [两因素交叉设计](anova_factorial/factorial_2x2.csv) |
| 用秩比较独立组或配对观测 | [Mann-Whitney、Wilcoxon、Kruskal-Wallis](nonparametric/README.md) | [独立组](nonparametric/mann_whitney.csv) · [配对观测](nonparametric/wilcoxon_paired.csv) |
| 找到对拟合影响大的记录 | [线性回归与残差诊断](regression_diagnostics/README.md) | [温度与压力](regression_diagnostics/regression_diagnostics.csv) |
| 提取多个相关指标的主要变化方向 | [主成分分析](doe_msa_forecasting_pca/README.md) | [四项测量](doe_msa_forecasting_pca/pca_measurements.csv) |
| 按时间顺序预测未来需求 | [指数平滑](time_series/README.md) · [ARIMA](time_series/arima/README.md) · [季节预测](doe_msa_forecasting_pca/README.md) | [趋势](time_series/arima/arima_trend.csv) · [季节性](doe_msa_forecasting_pca/seasonal_sales.csv) |
| 截止观察日仍有部分零件未失效 | [右删失与寿命分析](reliability/README.md) | [寿命与失效标记](reliability/reliability_survival.csv) |

需要逐项复核计算时，可查看[手算与边界样例](phase0_baselines/README.md)、[数值对照来源](../docs/research/VALIDATION_MATRIX.md)和[发布验收清单](../docs/release-readiness-2026-12-12.md)。样例中的数字对应各自的数据和参数，实际项目需另行核对规格、分组和判定要求。
