# 寿命分析 · 截止日仍未失效的零件怎么处理？

[样例索引](../README.md) · [寿命记录](reliability_survival.csv) · [手算样例](../phase0_baselines/reliability_km_handcalc.csv)

12 件零件中有 8 件发生失效，另外 4 件截至各自观察终点仍未失效。后者提供了存活时间信息，应保留为右删失记录。

1. 用 **数据 → 导入数据** 载入 [reliability_survival.csv](reliability_survival.csv)。
2. 打开 **统计 → 可靠性 → 可靠性分析（Kaplan-Meier / Weibull）**。寿命/时间选 `Time`，失效指示选 `Event`，本例先合并观察两组，分组列留空。
3. 先用 Kaplan–Meier 观察生存曲线，再分别用 Weibull 和对数正态模型比较参数及分位寿命。

| 字段 | 本例含义 |
| --- | --- |
| `Unit` | 零件编号 |
| `Time` | 失效或最后一次确认仍在工作的时间 |
| `Event` | `1` 表示失效，`0` 表示右删失 |
| `Group` | 样本所属组别 A 或 B |

## 读懂曲线的前三个时点

按时间顺序手算，时点 11 前有 12 件在观察中，发生一次失效后生存率为 11/12。时点 12 再失效一件，生存率降至 10/12。时点 14 对应 `U08`，记录为右删失，生存率仍为 10/12，后续风险集减少一件。

若曲线在时点 14 因这条记录下降，先核对 `Event` 的编码及所选列。参数模型的拟合结果还需结合样本量和删失比例解释。

[报告与人工复核步骤](reliability_survival_manual_phase5.md) · [其他寿命及保修案例](../phase0_baselines/README.md)
