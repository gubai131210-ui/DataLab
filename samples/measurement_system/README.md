# 测量系统分析 · 先确认谁测了哪些零件

[样例索引](../README.md) · [交叉量具 R&R 计算口径](../../docs/statistical-methodology.md#crossed-gage-rr)

| 现场安排 | 选用方法 |
| --- | --- |
| 每位操作员都测同一批零件 | [交叉量具 R&R](gage_rr_crossed.csv) |
| 每个零件只由一名操作员测量 | [嵌套量具 R&R](../doe_msa_forecasting_pca/README.md) |
| 对同一件样品反复给出合格或不合格的判定 | [属性一致性](../doe_msa_forecasting_pca/README.md) |
| 用一个已知参考值检查一台量具的重复性和偏倚 | [Type 1](msa_type1.csv) |

## 交叉量具 R&R

用 **数据 → 导入数据** 载入 [gage_rr_crossed.csv](gage_rr_crossed.csv)。5 个零件、2 名操作员，每人对每个零件测 3 次，共 30 条。打开 **质量工具 → MSA → Crossed Gage R&R**。

| 测量值 | 零件 | 操作员 | LSL | USL |
| --- | --- | --- | ---: | ---: |
| `Measurement` | `Part` | `Operator` | 9.5 | 12.5 |

1. 先看摘要中的零件数、操作员数、重复次数及可区分类别数 `ndc`。交叉设计要求每位操作员都测到每个零件，且各组合重复次数相同。
2. 检查交互项 P 值和摘要中的方差分量模型。默认仅在 P 值可估计且 **P > 0.25** 时将交互项并入重复性。选择“始终保留交互项”可比较两种口径。ANOVA 表始终展示完整模型。
3. 查看方差分量表。`%Contribution` 按方差占比计算，`%Study Var` 按研究变差占比计算，`%Tolerance` 的分母是公差宽度，本例为 3。未提供有效公差时 `%Tolerance` 显示 `*`，表示无法计算。

与其他软件对照时，统一 ANOVA 方法、交互项处理和公差。Minitab 对照入口为 `Stat > Quality Tools > Gage Study > Gage R&R Study (Crossed)`。

## 单件重复测量

载入 [msa_type1.csv](msa_type1.csv)，打开 **质量工具 → MSA → MSA Type 1 / Bias / Stability**，选 Type 1。测量值选 `Measurement`，参考值输入数字 `10`。若要练习 Cg、Cgk，可展开 **高级选项**，在本例中另设公差宽度为 `1`，实际项目请使用产品公差。

`Reference` 列全部相同，无法据此估计量具偏倚随参考值变化的趋势。这 5 次读数用于熟悉输入和结果页。

[可靠性与失效指示](../reliability/README.md) · [更多统计检验](../statistical_inference/README.md)
