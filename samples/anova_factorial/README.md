# 双因素 ANOVA 样例

[样例索引](../README.md) · [12 行交叉设计](factorial_2x2.csv) · [两水平 DOE 案例](../doe_response/README.md)

## 列说明

| 列名 | 角色 | 说明 |
|---|---|---|
| `Response` | 响应变量 | 数值 |
| `FactorA` | 因子 A | 分类水平 `A1` / `A2` |
| `FactorB` | 因子 B | 分类水平 `B1` / `B2` |

这是 2×2 交叉设计，每个因子组合都有重复观测。

## 导入与操作

1. 用 **数据 → 导入数据** 打开 [factorial_2x2.csv](factorial_2x2.csv)。
2. 打开 **统计 → ANOVA → 双因素 ANOVA**。响应变量选 `Response`，因子 A 选 `FactorA`，因子 B 选 `FactorB`。因子编码先选“参照”。
3. 先核对每个组合都有 3 条记录。手算均值为 A1/B1 组 10.0、A1/B2 组 12.1、A2/B1 组 11.0、A2/B2 组 13.1。

## 输出对照

| 区块 | 看什么 |
|---|---|
| ANOVA 表 | Seq SS、Adj SS、DF、MS、F、P-Value；来源含 Factor A、Factor B、A*B、Error |
| 因子 A 均值 | 各水平 N 与均值 |
| 因子 B 均值 | 各水平 N 与均值 |
| 交互均值 | 每个 A×B 组合的 N 与均值 |
| 诊断 | 缺失行、非平衡、空单元、秩亏提示 |

## 数据契约

- `Response` 必须是有限数值。
- 两个因子都至少要有 2 个水平。
- 同一行必须同时有响应、因子 A、因子 B；否则按 complete-case 排除。
- 因子组合重复数不一致时会出现非平衡警告，但仍可能给出 Adj SS。

## Minitab 对照

`Stat > ANOVA > General Linear Model > Fit General Linear Model`

- Responses：`Response`
- Factors：`FactorA` `FactorB`
- Model：包含主效应和交互项
