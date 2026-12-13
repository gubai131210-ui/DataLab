# 设计生成、测量系统、季节预测与主成分分析

[样例索引](../README.md) · [DOE 响应分析](../doe_response/README.md)

## 生成两水平设计

打开 **统计 → DOE → 2 水平析因设计生成**，响应列和已导入因子列留空。因子名填 `Temperature,Pressure`，低水平填 `180,20`，高水平填 `220,40`。设置部分析因 p 为 0，中心点数为 1，区组数为 1。检查标准顺序和运行顺序，设计中应包含四种低高水平组合和一个中心点。再把中心点数改为 0，其他设置不变，结果应只剩四种组合。

若要练习测完数据后如何解释效应，可使用[每组重复三次的模拟数据](../doe_response/temperature_pressure.csv)。

## 嵌套量具 R&R

1. 用 **数据 → 导入数据** 打开 [nested_gage_rr.csv](nested_gage_rr.csv)，选择 **质量工具 → MSA → Nested Gage R&R**。
2. 测量值选 `Measurement`，部件选 `Part`，操作者选 `Operator`。
3. 检查 3 名操作者各自测量 2 个部件，每件重复 2 次。这里的每个部件只属于一人。若各人测量同一批部件，请查看[交叉设计](../measurement_system/README.md)。

## 属性一致性

导入 [attribute_agreement.csv](attribute_agreement.csv)，选择 **质量工具 → MSA → 属性一致性分析**。评级、部件、评估者、标准分别选 `Rating`、`Part`、`Appraiser`、`Standard`。把同一人重复判断的一致性、不同人之间的一致性和各自与标准的一致性分开看。

## 季节性预测

导入 [seasonal_sales.csv](seasonal_sales.csv)，保持 `Period` 递增，打开 **统计 → 时间序列 → 季节性预测**。数值列选 `Sales`，季节周期填 4，误差模型选“加法”，预测期数填 4。16 个观测包含 4 个周期，比较预测与上个周期相同位置的数值。

## 主成分分析

导入 [pca_measurements.csv](pca_measurements.csv)，打开 **统计 → 多变量 → 主成分分析**。选 `Length`、`Width`、`Strength` 和 `Weight`，矩阵模式选“相关矩阵（标准化）”。先看各主成分解释的方差比例，再看哪些原始指标在同一成分上有较大载荷。
