# Laney P' / U' 对照样例

[样例索引](../../README.md) · [不合格品数据](laney_p.csv) · [缺陷数据](laney_u.csv)

先用 **数据 → 导入数据** 打开相应文件。对比两次分析时，保持阶段列和特殊原因检验设置一致。

## P′ 图

### Minitab

1. 打开 CSV。
2. 选择 `Stat > Control Charts > Attributes Charts > Laney P′`。
3. 不合格品列选择 `Defectives`，检验数列选择 `Inspected`。
4. 对照 `Sigma Z`、P' 控制限、Test 1 和阶段标签。

### DataLab

打开 **控制图 → 计数图 → Laney P' 图**。

设置不合格品数列、检验数列和可选的 `Stage` 阶段列。
需要额外的判异规则时，在特殊原因测试中勾选。默认只启用 Test 1。

## U′ 图

### Minitab

选择 `Stat > Control Charts > Attributes Charts > Laney U′`，缺陷数列选择
`Defects`，单位数列选择 `Units`。

### DataLab

打开 **控制图 → 计数图 → Laney U' 图**。

设置缺陷数列、单位数列和可选阶段列。

## 对照重点

- `Sigma Z = 1`：Laney 图与传统 P/U 图的控制限基本一致。
- `Sigma Z > 1`：过度离散，Laney 控制限更宽。
- `Sigma Z < 1`：欠离散，Laney 控制限更窄。
- 表格会列出每个子组的 Z、MR、控制限和 Test 1–4 状态。
