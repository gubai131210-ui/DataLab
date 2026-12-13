# DataLab：柏拉图统一操作

[返回柏拉图样例](README.md) · [样例索引](../../README.md)

## 共同设置

1. 选择 **数据 → 导入数据**，打开对应 CSV。
2. 打开 **质量工具 → 质量图 / 规划 → 柏拉图**。
3. **先点击右侧角色框**（蓝框高亮），再在左侧选列，点 **选择 >** 或双击列名。
4. 完成后记录：
   - 参数摘要中的总计数
   - 结果表：`类别 / 计数 / Percent / Cum %`
   - 图：柱顺序是否与表一致；累计线是否单调升到 100%
   - 诊断/解释卡（若有）

## [汇总表](official_primary/data.csv)（ClothingDefect）

| 字段 | 填什么 |
|---|---|
| 缺陷类别 | `Defect` |
| 计数列 | `Count` |
| Other 合并阈值 | 留空 |

对照：总计数应为 **480**；第一类 `Missing button`，计数 217。

## [逐条记录](alternate_layout/data.csv)（PaintFlaws）

| 字段 | 填什么 |
|---|---|
| 缺陷类别 | `Flaws` |
| 计数列 | 不选（原始观测） |
| Other 合并阈值 | 留空 |

对照：总计数应为 **40**；第一类 `Peel`=15，第二类 `Scratch`=13。  
同频 `Other` 与 `Smudge`（均为 6）时，DataLab 按类别名字母序：`Other` 在前。若 Minitab 顺序不同，在报告中注明为同频排序差异。

## [缺失与低频类别](edge_case/data.csv)（Other = 90）

| 字段 | 填什么 |
|---|---|
| 缺陷类别 | `Defect` |
| 计数列 | `Count` |
| Other 合并阈值 | `90` |

对照：

- 缺失行应被跳过（类别 `*`、计数 `*`）。
- 有效总计数 **490**。
- 保留到累计首次超过 90% 的类别后，其余合并为 `Other`。
- 预期保留：Missing button, Stitching errors, Loose thread, Hemming errors, Fabric flaws；`Other` 计数 **28**。

[填写对照记录](verification_report.md)
