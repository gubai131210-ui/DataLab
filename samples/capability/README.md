# 过程能力 · 先确认样本、分组和规格

[样例索引](../README.md) · [统计方法](../../docs/statistical-methodology.md#正态过程能力) · [柏拉图](pareto/README.md)

## 用活塞环直径核对总体表现

从 **数据 → 导入数据** 载入 [PistonRingDiameter.csv](PistonRingDiameter.csv)。125 行按原始顺序每 5 行一组。先看 [Xbar-R 控制图与正态性](../control_charts/variables_subgroups/README.md)，再打开 **质量工具 → 过程能力 → 正态过程能力**。

| 变量 | 子组大小 | LSL | Target | USL | 变换 |
| --- | ---: | ---: | ---: | ---: | --- |
| `Diameter` | 5 | 73.95 | 74.00 | 74.05 | 正态 |

![活塞环直径分布及总体能力参考值](../../docs/images/piston-ring.svg)

按[仓库公式参考文件](../../tests/fixtures/minitab/expected/capability_ref_golden.tsv)，均值为 74.001176，总体样本标准差约为 0.01019888。用未舍入数值计算，再按需要显示小数位。

| 核对项 | 使用的波动估计 | 本例读法 |
| --- | --- | --- |
| Pp、Ppk | 全部有效观测的样本标准差 | Pp 约 1.6342，Ppk 约 1.5957。均值略高于规格中心，上限一侧余量较小。 |
| Cp、Cpk | 组内标准差 | 先看结果页里的 `Within σ 来源`。多件子组默认用经 c4 修正的合并标准差。参考文件使用平均极差法 `R̄/d₂`，两者的 Cp、Cpk 不能直接互作验收值。 |

不要把控制限填进规格栏。控制限根据过程波动估计，规格来自产品要求。能力指数的解释还要考虑稳定性、分布假设和测量系统。

## 其他规格与边界案例

| 数据 | 用法 |
| --- | --- |
| [PinLength.csv](PinLength.csv) · [中文列名版](PinLength_unicode.csv) | 100 行。测量值选 `Length` 或 `长度μm`，LSL 为 13、USL 为 25。`Machine` 是机台标识，合并分析前先检查机台差异。[报告复核步骤](pinlength_manual_s7.md) |
| [CableWires.csv](CableWires.csv) | `Diameter` 是测量值，`Subgroup` 是分组标识，可用于 Xbar-R/S 的子组列。 |
| [Box-Cox 样例](box_cox_spec_gate_s6.csv) | [检查规格限倒置和变换定义域](box_cox_spec_gate_manual_s6.md) |
| [Johnson 样例](johnson_gated_s6.csv) | [检查变换适用条件和规格越界提示](johnson_gated_manual_s6.md) |
