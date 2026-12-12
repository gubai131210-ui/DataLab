# 统计推断对照样例

## correlation.csv

DataLab 菜单：**统计 → 相关分析**。选择 `X`、`Y`、`Monotonic`。
方法可输入 `pearson` 或 `spearman`，默认置信水平为 95%。

Minitab 对照路径：`Stat > Basic Statistics > Correlation`。

## t_tests.csv

- **单样本 t**：选择 `Measurement`，假设均值输入 `10`。
- **双样本 t**：选择 `SampleA` 和 `SampleB`，默认使用 Welch 方法。

Minitab 对照路径：

- `Stat > Basic Statistics > 1-Sample t`
- `Stat > Basic Statistics > 2-Sample t`

## anova.csv

DataLab 菜单：**统计 → 单因素 ANOVA**，响应变量选择 `Response`，因子/分组列
选择 `Group`。

Minitab 对照路径：`Stat > ANOVA > One-Way`。

重点对照 Mean、StDev、SE、DF、P-Value、置信区间以及 ANOVA 表中的
SS、MS、F、P-Value。

## welch_machines.csv

这份模拟数据包含三台机的 18 条读数。机台 B 的波动较大，各机台样本量也不同。

在 **统计 → ANOVA → 单因素 ANOVA** 中选择响应变量 `Measurement`、因子 `Machine`，
分析方法选 **不等方差 · Welch + Games–Howell**，置信水平保留 95%。

- 总体检验应得到 F ≈ 49.66614，分母自由度 ≈ 7.82887，P < 0.001。
- 只有 A 与 C 的差值区间不含 0。A − C 约为 −0.62143，95% 同时区间约为 [−0.78381, −0.45904]。
- A 与 B、B 与 C 均未检出显著差异。不能据此认定三台机均值相同。
- 如只需总体判断，可选 **不等方差 · Welch 总体检验**，不计算两两比较。

## classification_batches.csv

100 行模拟测量，分成 10 批。类别为 OK、Thin（偏薄）和 HighR（高电阻）。

1. 打开 **统计 → 多变量 → 线性判别与分类验证**，选择 **交叉验证 · 比较两个模型**。
2. 类别响应选 `Outcome`，预测变量选 `Thickness`、`Resistance`、`Temperature`，批次选 `Batch`。
3. 保留 5 折和 K=5。K 近邻应误判 11 行，高斯朴素贝叶斯应误判 14 行。
4. 在混淆矩阵中找到 HighR 行、OK 列。两个模型都把 4 个高电阻样本判成 OK。对照误判表中的批次和原表行号。

详见[验证记录](../../docs/research/classification-validation-2026-12-12.md)。

## regression.csv

DataLab 菜单：**统计 → 线性回归**。第一列 `Response` 为响应变量，
`Temperature` 和 `Pressure` 为预测变量。

配对 t 检验从同一行的两列构造差值；列联表卡方需要两列分类变量。
两比例检验使用四个汇总计数列，每列选择一行有效的非负整数计数。

## 回归残差诊断（推荐）

更适合检查本批诊断增强的样例：

- `samples/regression_diagnostics/regression_diagnostics.csv`
- 说明：`samples/regression_diagnostics/README.md`

重点查看 Durbin-Watson、删除学生化残差、Cook's D、DFITS 和三张残差图。

## 双因素 ANOVA

见：

- `samples/anova_factorial/factorial_2x2.csv`
- `samples/anova_factorial/README.md`

## 其他批次样例

- `samples/nonparametric/`
- `samples/control_charts/time_weighted/`
- `samples/measurement_system/`
- `samples/time_series/`
- `samples/time_series/arima/`

总索引：`samples/README.md`  
本批逐步说明：`samples/本批使用说明.md`
