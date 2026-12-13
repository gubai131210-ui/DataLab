# 统计推断对照样例

[样例索引](../README.md) · [第一次使用](../本批使用说明.md)

从 **数据 → 导入数据** 打开下列 CSV，按实际问题选择方法。

## [相关分析](correlation.csv)

打开 **统计 → 基础统计 → 相关分析**。选择 `X`、`Y`、`Monotonic`，分别选择 Pearson 和 Spearman 比较结果，置信水平填 95。

Minitab 对照路径：`Stat > Basic Statistics > Correlation`。

## [t 检验](t_tests.csv)

打开 **统计 → 基础统计**，根据样本数选择检验。

- **单样本 t**：选择 `Measurement`，假设均值输入 `10`。
- **双样本 t**：选择 `SampleA` 和 `SampleB`，默认使用 Welch 方法。

Minitab 对照路径：

- `Stat > Basic Statistics > 1-Sample t`
- `Stat > Basic Statistics > 2-Sample t`

## [单因素 ANOVA](anova.csv)

打开 **统计 → ANOVA → 单因素 ANOVA**，响应变量选择 `Response`，因子/分组列
选择 `Group`。

Minitab 对照路径：`Stat > ANOVA > One-Way`。

重点对照 Mean、StDev、SE、DF、P-Value、置信区间以及 ANOVA 表中的
SS、MS、F、P-Value。

## [三台机的均值比较](welch_machines.csv)

这份模拟数据包含三台机的 18 条读数。机台 B 的波动较大，各机台样本量也不同。

在 **统计 → ANOVA → 单因素 ANOVA** 中选择响应变量 `Measurement`、因子 `Machine`，
分析方法选 **不等方差 · Welch + Games–Howell**，置信水平保留 95%。

- 总体检验应得到 F ≈ 49.66614，分母自由度 ≈ 7.82887，P < 0.001。
- 只有 A 与 C 的差值区间不含 0。A − C 约为 −0.62143，95% 同时区间约为 [−0.78381, −0.45904]。
- A 与 B、B 与 C 均未检出显著差异。不能据此认定三台机均值相同。
- 如只需总体判断，可选 **不等方差 · Welch 总体检验**，不计算两两比较。

## [按批次比较分类模型](classification_batches.csv)

100 行模拟测量，分成 10 批。类别为 OK、Thin（偏薄）和 HighR（高电阻）。

1. 打开 **统计 → 多变量 → 线性判别与分类验证**，选择 **交叉验证 · 比较两个模型**。
2. 类别响应选 `Outcome`，预测变量选 `Thickness`、`Resistance`、`Temperature`，批次选 `Batch`。
3. 保留 5 折和 K=5。K 近邻应误判 11 行，高斯朴素贝叶斯应误判 14 行。
4. 在混淆矩阵中找到 HighR 行、OK 列。两个模型都把 4 个高电阻样本判成 OK。对照误判表中的批次和原表行号。

详见[验证记录](../../docs/research/classification-validation-2026-12-12.md)。

## [线性回归](regression.csv)

打开 **统计 → 回归 → 线性回归**。第一列 `Response` 为响应变量，
`Temperature` 和 `Pressure` 为预测变量。

要检查异常点和影响观测，请使用[回归诊断样例](../regression_diagnostics/README.md)。比较两个分类因子及其交互作用时，可转到[双因素 ANOVA](../anova_factorial/README.md)。
