# DataLab 控制图与过程能力实测对比

2026-12-12。范围为独立 C++ 数值计算，提交前基线为 `5833f16`。

## 结果

257 组数据共检查 1,449 个字段。修改前，工作区有 64 组数据的 235 项超出容差或缺少预期数值。修改后工作区与独立提取的提交版均有 257 组全部通过。多项检查可能来自同一次计算，例如 σ 的一处偏差会同时改变两个控制限。此处的失败数按字段计。

| 检查对象 | 总项数 | 修改前工作区通过 | 原 Git 基线通过 | 修改后工作区通过 | 修改后提交版通过 |
|---|---:|---:|---:|---:|---:|
| 描述统计、Pearson、Spearman | 368 | 368 | 368 | 368 | 368 |
| I-MR、MSSD、分阶段、剔除与历史参数 | 108 | 42 | 42 | 108 | 108 |
| X̄-S、I-MR-R/S | 177 | 70 | 59 | 177 | 177 |
| 组间与组内合并能力、自由度 | 54 | 33 | 26 | 54 | 54 |
| 正态能力、已知汇总量与原始观测 | 590 | 557 | 474 | 590 | 590 |
| 置信区间和失效后重新计算 | 152 | 144 | 44 | 152 | 152 |
| 合计 | 1,449 | 1,214 | 1,013 | 1,449 | 1,449 |

工作区原有尚未提交的统计代码，包括分组扩展、概率函数与区间计算辅助函数，两版分开取样和编译。1,449 项中，两版修改后的输出有 1,399 项文本一致，另 50 项在各自容差内。业务工程、界面和 MES 未参与编译。结果适用于下列样本和指标，无法替代整套 QtTest、现场测量系统确认或 Minitab 软件导出对比。

## 有代表性的偏差

| 输入与指标 | 修改前工作区 | 修改后工作区 | 参考值 |
|---|---:|---:|---:|
| 1、2、3、4、5 的 MSSD σ | 0.8702852692 | 0.7642563419 | 0.7642563419 |
| 两段分别为 0、2 和 100、104 的 MSSD σ | 3.5777087640 | 2.5231325220 | 2.5231325220 |
| 大基数、每组 10 点的 X̄-S 组内 σ | 6.9532363954 | 6.8197317761 | 6.8197317761 |
| B = 2⁵³，两组分别为 B 加 (0, 2)、(6, 8) 的合并 σ | 7.2021617062 | 5.4649060310 | 5.4649060310 |
| B 加 (0, 2, 4, 6)，规格 B−2 到 B+8，组内 σ 为 2 的 Cpk | 0.6666666667 | 0.8333333333 | 0.8333333333 |
| 标准正态、双侧规格 ±40 的 Z.Bench | 37.0470962994 | 39.9826783849 | 39.9826783849 |

大基数样例的真实均值为 B+3，不能直接用双精度存储。先把均值取整成 B+4，最近规格限的距离会从 5 变成 4。现在直接用中心化离差计算规格距离，均值显示仍受浮点精度限制。

置信区间检查包含 95%、99%、99.99% 和 2 到 1,000 的六种样本量。原 Git 基线部分高置信度区间上下限会颠倒。现在分别求解卡方分布左右尾，按较小尾概率计算正态分位数。再次计算时若置信水平无效，清空旧上下限。组间与组内合并能力另用一组四个子组的数据验证，量级缩放到 10⁻²⁰⁰ 和 10²⁰⁰ 后，自由度仍为 4.2033683634，Cp 区间仍为 [0.4065724777, 1.8597606579]。

## 参考数据和容差

- [NIST NumAcc4](https://www.itl.nist.gov/div898/strd/univ/certvalues/numacc4.html) 的 1,001 点样本均值为 10000000.2，样本标准差实测 0.10000000055879354。参考值分别为 10000000.2 和 0.1，绝对容差分别为 3×10⁻⁹ 和 10⁻⁹，计入十进制输入转双精度的舍入。
- 项目 [活塞环直径](../../tests/fixtures/minitab/converted/PistonRingDiameter.csv) 共 125 点，每 5 点一组。Cp 为 1.668101，Cpk 为 1.628867，Pp 为 1.634166，Ppk 为 1.595731。[分组厚度](../../tests/fixtures/minitab/converted/cap_between_within.csv) 共 100 点、20 组，Cp 为 2.112025，Cpk 为 1.731353，Pp 为 1.283793，Ppk 为 1.052402。共 15 项与项目保存的公式参考值对比，最大绝对差小于 3.5×10⁻¹⁴。来源等级见[验证矩阵](../../tests/fixtures/minitab/VALIDATION_MATRIX.md)。
- 对照实现使用 Python 的 Decimal、statistics、[SciPy 卡方分布](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.chi2.html)及[对数概率的正态逆函数](https://docs.scipy.org/doc/scipy/reference/generated/scipy.special.ndtri_exp.html)。随机样本固定种子 20261212。普通字段相对容差 2×10⁻¹⁰，均值与控制限通常用 2×10⁻¹²。大基数控制限按最多两个相邻可表示数的间距检查。接近零的无量纲 r、偏度、峰度和 Z.Bench 可使用 2×10⁻¹³ 绝对容差。预期缺失必须得到 NaN，实数参考值不接受无穷或 NaN。
- 公式依据包括 [NIST X̄-S 控制图](https://www.itl.nist.gov/div898/handbook/pmc/section3/pmc321.htm)、[NIST 过程能力](https://www.itl.nist.gov/div898/handbook/pmc/section1/pmc16.htm)、[Minitab 总体能力](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/capability-analysis/how-to/capability-analysis/normal-capability-analysis/methods-and-formulas/overall-capability/) 和 [NIST 不完全伽马函数连分式](https://dlmf.nist.gov/8.9)。

## 补充对比与适用边界

- 独立于上表，另以等步长序列逐项核对 [Minitab 单值图 c4′ 公开表](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/variables-charts-for-individuals/i-mr-chart/methods-and-formulas/methods-and-formulas-for-individuals-chart/)。在 2 到 500 的范围中读取到 497 个样本长度，410 和 456 未取得表值。2 到 100 直接使用表值，101 到 500 每 20 点取一个节点，节点之间按 1/N 插值。497 项 σ 的最大相对误差为 8.584×10⁻⁷，出现在 N = 421。
- 超过 500 点、部分重叠且存在中断的差分使用近似修正，保留提示。完全独立的多对差分按卡方自由度修正。没有对所有间断模式或 500 点以上的样本给出误差上界。
- 工作区已有的不等大小子组接口另测 12 项，组大小为 2、3、1、4，单点组不参与组内离差估计。合并标准差、平均极差、平均标准差各检查四种量级，修改前通过 6 项，修改后 12 项通过。该接口依赖工作区原有改动，未纳入提交版的通用探针。

## 复跑主对比

本次环境为 Windows、MinGW g++ 13.1.0、Python 3.13.11、NumPy 2.5.2、SciPy 1.18.1。脚本将统计源码复制到独立临时目录，再编译并运行计算探针，退出时清理本次临时副本。Windows 的 MinGW LTO 需要不含中文的临时父目录。下面命令在项目根目录执行，CSV 写入用户的临时目录。
```powershell
$report = Join-Path $env:TEMP 'DataLab-quality-numeric.csv'
python scripts/verify_quality_numeric.py --temp-root D:/ --csv $report
```
主脚本只复跑 257 组通用对比，返回码 0 表示这些字段通过。补充扫表与不等大小子组单列报告。
