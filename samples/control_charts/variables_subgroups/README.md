# Xbar-R / Xbar-S 与正态性对照样例

[样例索引](../../README.md) · [控制限与组长](../../../docs/statistical-methodology.md#xbar-s)

通过 **数据 → 导入数据** 打开下列 CSV。控制图入口为 **控制图 → 计量图 → Xbar-R 控制图** 或 **Xbar-S 控制图**。

## [固定子组大小](fixed_subgroups.csv)

`Measurement` 是测量值。原始 20 行每 5 行一个子组，共 4 组。

### Minitab

- `Stat > Control Charts > Variables Charts for Subgroups > Xbar-R`
- 测量列选 `Measurement`，子组大小填 `5`
- 再用 `Xbar-S` 重复一次
- 先检查 R/S 图，再解释 Xbar 图；对照 CL、LCL、UCL 和 Test 1。

### DataLab

- 选择“Xbar-R”或“Xbar-S”
- 测量值列选择 `Measurement`
- 子组大小填 `5`
- 不选择子组标识列

## [按子组标签分组](labelled_subgroups.csv)

列 `Subgroup` 是子组标识，`Measurement` 是测量值。按标签首次出现的顺序分组，A、B、C 各 4 条。对比含缺失值的 [CableWires.csv](../../capability/CableWires.csv) 时，测量列需改选 `Diameter`，按各组的有效观测数检查控制限。

- Minitab：选择“所有观测值在一列”，测量列为 `Measurement`，子组大小选择
  `Subgroup` 列。
- DataLab：测量值列选择 `Measurement`，子组列选择 `Subgroup`。

## [正态性检验](normality_measurements.csv)

打开 **统计 → 基础统计 → 正态性检验**，变量选 `Measurement`。

- Minitab：`Stat > Basic Statistics > Display Descriptive Statistics`，
  或 `Stat > Basic Statistics > Normality Test`。
- DataLab：分别选择“显示描述性统计”和“正态性检验”。

正态性重点对照 N、Mean、StDev、AD 和 P-Value。概率图 plotting position
需要保持一致：DataLab 默认使用 Blom 位置公式，Minitab 可在概率图选项中设置。
