# 回归残差诊断样例

[样例索引](../README.md) · [回归样例数据](regression_diagnostics.csv)

## 导入与操作

1. 用 **数据 → 导入数据** 打开 [regression_diagnostics.csv](regression_diagnostics.csv)，保留 26 行记录的原始顺序。
2. 打开 **统计 → 回归 → 线性回归**。按顺序选择 `Response`、`Temperature`、`Pressure`。第一列作为响应变量，后两列作为预测变量。
3. “置信水平 (%)”填 `95`。在结果页先读系数与拟合摘要，再按原表行核对残差和影响统计量。

## 输出重点

1. **模型摘要**
   - S、R-sq、R-sq(adj)、R-sq(pred)、PRESS、F、P-Value
   - Durbin-Watson
   - 异常 / 高杠杆 / 影响观测计数
2. **系数表**
   - Coef、SE Coef、T、P-Value、置信区间、VIF
3. **回归方差分析**
4. **拟合与诊断表**
   - 标准化残差、删除学生化残差、杠杆值、Cook 距离、DFITS、诊断标记
5. **诊断图**
   - 残差与拟合值
   - 残差与观测顺序
   - 残差与预测变量（第一预测变量）

## 预期现象

- `Temperature` 与 `Pressure` 高度相关，VIF 可能偏高。
- 最后一行刻意偏高，可能触发影响观测或异常标记。
- Durbin–Watson 接近 2 表示残差自相关不明显；远离 2 时注意顺序自相关。

## 数据契约

- 使用 complete-case：响应或任一预测变量缺失的行会被跳过。
- 至少需要：1 个响应 + 1 个预测变量，且有效行数大于预测变量数 + 1。
- 设计矩阵秩亏时返回诊断，不虚构系数。

Minitab 对照：`Stat > Regression > Regression > Fit Regression Model`
然后查看 Residual Plots、Fits and Diagnostics。
