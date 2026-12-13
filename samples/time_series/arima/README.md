# ARIMA 基础预测 · 用 16 期记录预测后 4 期

[样例索引](../../README.md) · [指数平滑](../README.md) · [候选模型与选模准则](../../../docs/statistical-methodology.md#arima-基础预测)

1. 用 **数据 → 导入数据** 打开 [arima_trend.csv](arima_trend.csv)。检查 `Period` 与 `Value` 逐行对应，时间顺序严格递增，间隔一致。
2. 选择 **统计 → 时间序列 → ARIMA 基础预测**。时间列选 `Period`，时间序列值选 `Value`，选模准则选 `AICc`，预测期数填 4。
3. 查看候选模型比较，找到可用候选中 AICc 较小的模型。再看预测值及上下界，并在图上区分已观测的 16 期和接下来的 4 期。

## 怎样比较结果

- AIC、AICc 和 BIC 对模型复杂度的惩罚不同。只换准则重新分析时，记录选中的阶数和预测差异。
- 程序在限定的阶数组合中搜索，候选数随数据和可拟合性变化。默认考虑零阶和一阶差分，跳过同时含 AR 与 MA 项的组合。
- 时间重复或倒序时先核实原始记录。程序不会自动补齐缺期。预测结果仍需用后续实际数据核对。

Minitab 对照入口为 `Stat > Time Series > ARIMA` 或 `Forecast with Best ARIMA Model`。比较前统一候选范围、估计方法和预测期数。
