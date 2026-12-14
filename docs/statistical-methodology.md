# 品质工作站统计方法规范

本文档定义 DataLab 品质工作站的计算口径。实现和测试必须以本文档为准；界面显示的小数位不影响内部精度。

对照来源：

- [I-MR Estimate options](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/variables-charts-for-individuals/i-mr-chart/perform-the-analysis/i-mr-options/specify-estimation-options/)
- [Xbar-R methods](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/variables-charts-for-subgroups/xbar-r-chart/methods-and-formulas/r-chart/)
- [Normal Capability Analysis](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/capability-analysis/how-to/capability-analysis/normal-capability-analysis/before-you-start/overview/)
- [Display Descriptive Statistics](https://support.minitab.com/en-us/minitab/help-and-how-to/statistics/basic-statistics/how-to/display-descriptive-statistics/before-you-start/overview/)
- [Laney P' methods and formulas](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/attributes-charts/laney-p-chart/methods-and-formulas/methods-and-formulas/)
- [Laney U' methods and formulas](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/attributes-charts/laney-u-chart/methods-and-formulas/methods-and-formulas/)
- [Overdispersion and underdispersion](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/supporting-topics/understanding-attributes-control-charts/overdispersion-and-underdispersion/)
- [Tests for special causes](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/supporting-topics/basics/using-tests-for-special-causes/)
- [Analyze Factorial Design ANOVA methods](https://support.minitab.com/en-us/minitab/help-and-how-to/statistical-modeling/doe/how-to/factorial/analyze-factorial-design/methods-and-formulas/analysis-of-variance/)
- [Nested Gage R&R ANOVA methods](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/measurement-system-analysis/how-to/gage-study/nested-gage-r-r-study/methods-and-formulas/anova-table/)
- [Attribute Agreement Analysis overview](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/measurement-system-analysis/supporting-topics/attribute-agreement-analysis/what-is-an-attribute-agreement-analysis-also-called-attribute-gage-r-r-study/)
- [Principal Components Analysis methods](https://support.minitab.com/en-us/minitab/help-and-how-to/statistical-modeling/multivariate/how-to/principal-components/methods-and-formulas/methods-and-formulas/)

## 缺失值

空单元格、`*`、`NA`、`N/A`、`NaN` 视为缺失。描述统计中：

- `N`：非缺失数值个数
- `N*` 统计本列或本组无法参与数值计算的单元格，包括缺失、非法文本和非有限值。已排除的行不计入 `N` 或 `N*`。
- 分析默认跳过缺失，不从原始数据删除

## 描述统计

对于有效观测 `x_1 ... x_n`：

- Mean = `sum(x_i) / n`
- StDev = 样本标准差 `s = sqrt(sum((x_i-mean)^2) / (n-1))`，`n >= 2`
- SE Mean = `s / sqrt(n)`
- 四分位由描述统计与箱线图共用。使用相邻次序统计量线性插值，超出端点时取最小或最大值。

分组时，以未排除的工作表行中各水平首次出现的顺序排列各组。每个测量列分别统计，有效值为零的组不画点，其无效单元格仍计入跳过总数。个体值图沿用原始行号。

计算中心矩时，先按 2 的幂缩放，数据集中在同一大基数附近时另存均值偏移量，累加采用补偿求和。标准差在缩放域开方后还原。单个有效观测的样本方差和样本标准差均无定义。相关分析中，若离差的量级差异可能导致乘积下溢，则按二进制指数分组累加。超出 double 数值范围或还原后下溢为零的非零方差、协方差标为不可用。

补充输出：

- Variance = `s²`
- IQR = `Q3 - Q1`
- Range = `Maximum - Minimum`
- Sum = `Σx_i`
- Skewness 和 Excess Kurtosis 在 `n` 足够且样本方差大于零时使用有限样本修正；
  `n` 不足或常量列显示为不可用，不填充 0。
- 输出表同时回显 `N`、`N*` 和缺失处理口径。

## 相关分析

相关分析默认使用 Pearson，也可选择 Spearman。工作表的相关分析和相关热图使用所选列共同有效的行，先剔除已排除行，再跳过任一列缺失、非法或非有限的行。矩阵散点图和两列散点图保留原始行映射。图形生成器按显示行绘制相关图，隐藏行仍计入分析样本，单元格的 N 对应实际绘图样本。

领域函数 `correlation_matrix` 可直接接收含缺失值或长度不同的列，逐对取共同有效行，Spearman 在各自的有效样本内重新排秩。偏相关只使用所有列共同有效的行，要求 Pearson、变量数至少为 3、完整行数至少为变量数加 2，且相关矩阵可逆。

### Pearson 相关

```text
r = Σ[(x_i-x̄)(y_i-ȳ)] / sqrt(Σ(x_i-x̄)² * Σ(y_i-ȳ)²)
t = r * sqrt((n-2)/(1-r²))
DF = n - 2
```

相关性检验为 `H0: ρ = 0`，默认双侧 p 值为 t 分布尾概率。
置信区间使用 Fisher z 变换：

```text
z = atanh(r)
SE(z) = 1 / sqrt(n-3)
z_L/U = z ± z_(1-alpha/2) * SE(z)
r_L/U = tanh(z_L/U)
```

样本协方差使用 n−1 作分母，至少需要两个有效配对。DataLab 要求相关系数至少有三个有效配对，且两列都有变异。未定义的结果在表格标为 `*`，图中留空。有效样本内的常量列协方差仍为零。相关系数矩阵的对角线不显示 p 值。置信水平必须为有限数且在 (0, 1) 内，Fisher 区间要求 n > 3 且 |r| < 1。

### Spearman 秩相关

先将每列转换为秩；并列值使用平均秩，然后对秩执行 Pearson 公式。
这使 Spearman 能够检测单调关系，而不要求关系是线性的。协方差使用秩的尺度。双侧 p 值使用 t 近似，小样本或大量并列秩应谨慎解读。详细比较和边界样例见[统计计算与交互对比](research/quality-statistics-and-interaction-2026-12-12.md)。

## t 检验

[公开数据核对报告与复现步骤](research/inference-validation-2026-12-14.md)涵盖均值推断、方差分析、删失寿命和分类模型。

默认置信水平为 95%，默认备择假设为双侧。输出 Mean、StDev、SE Mean、
t、DF、P-Value 和均值差置信区间。

### 单样本 t

```text
d = x̄ - μ₀
SE = s / sqrt(n)
t = d / SE
DF = n - 1
```

双侧置信区间为 `d ± t_(1-alpha/2, DF) * SE`。单侧检验使用对应方向的
t 分布尾概率和单侧置信界限。有效样本少于 2 个或标准误为 0 时无法计算 t 统计量，
即使均值恰好等于假设均值也不报告 p 值。配对 t 对完整配对的差值应用同一规则。
单样本 t、Z 的均值区间图直接由样本均值与标准误计算，避免假设均值过大时发生相消。

### 双样本 t

Welch 方法默认不假设两组方差相等：

```text
d = x̄₁ - x̄₂
SE = sqrt(s₁²/n₁ + s₂²/n₂)
DF = (s₁²/n₁ + s₂²/n₂)²
     / [(s₁²/n₁)²/(n₁-1) + (s₂²/n₂)²/(n₂-1)]
t = d / SE
```

选择 pooled 时：

```text
s_p² = [(n₁-1)s₁² + (n₂-1)s₂²] / (n₁+n₂-2)
SE = s_p * sqrt(1/n₁ + 1/n₂)
DF = n₁ + n₂ - 2
```

两种方法的原假设均为 μ₁−μ₂ = 0，并输出差值的置信区间。Welch 自由度计算先将每组的均值标准误
除以差值标准误，再使用比值的四次方。这样可减少极大或极小测量单位带来的溢出和下溢。

## 单因素 ANOVA

当均值附近相邻浮点数的间距达到残差标准差的万分之一时，程序提示 `anova_input_resolution`。
这是提醒用户检查原始小数位的经验阈值，不改变 F 检验。可在导入前以十进制原始精度对所有组减去同一基准。

### 经典等方差方法（默认）

设有 `k` 个组，第 `j` 组样本量为 `n_j`、均值为 `ȳ_j`，总样本量为 `N`，
总均值为 `ȳ`：

```text
SS_Between = Σ_j n_j(ȳ_j-ȳ)²
SS_Error   = Σ_j Σ_i (y_ij-ȳ_j)²
SS_Total   = SS_Between + SS_Error

DF_Between = k - 1
DF_Error   = N - k
DF_Total   = N - 1
MS_Between = SS_Between / DF_Between
MS_Error   = SS_Error / DF_Error
F          = MS_Between / MS_Error
```

总体检验的原假设为所有组均值相等。经典方法使用 `F(k−1, N−k)` 分布的右尾概率。
总体结果显著只能说明至少一组不同。具体组对需看后续比较的调整 P 值与同时区间。

### Welch 单因素检验和 Games–Howell 比较

各组独立、组内近似正态且波动可能不同时，可在单因素 ANOVA 中直接选择 Welch。
每组至少需要两个有效读数且样本方差大于零。程序按所选方法计算，遇到不满足条件的组会给出诊断。
置信水平 `CL` 在界面按百分数输入，下式中按比例使用，`α = 1 − CL`。

设组数为 k，组 i 的样本均值为 mᵢ，样本方差为 sᵢ²。Welch 以均值方差的倒数加权。

```text
vᵢ = sᵢ² / nᵢ                     wᵢ = 1 / vᵢ
uᵢ = wᵢ / Σwᵢ                     μw = Σuᵢmᵢ
L  = [Σ (1 − uᵢ)² / (nᵢ − 1)] / (k² − 1)
ν₁ = k − 1                         ν₂ = 1 / (3L)
F  = Σwᵢ(mᵢ − μw)² / [(k − 1)(1 + 2(k − 2)L)]
P  = Pr(F(ν₁, ν₂) ≥ F观测)
```

保留非整数自由度，表中权重为 `100uᵢ%`。均值图展示每组自身的 t 区间
`mᵢ ± t(1−α/2, nᵢ−1)√vᵢ`。仅选 Welch 时不计算组对。

选择 Games–Howell 时，所有组对沿用总组数 k，每对分别计算标准误和自由度。
令 Q 表示学生化极差分布，`Q⁻¹` 表示其分位数。

```text
dᵢⱼ  = mᵢ − mⱼ                    SEᵢⱼ = √(vᵢ + vⱼ)
νᵢⱼ  = (vᵢ + vⱼ)² / [vᵢ²/(nᵢ − 1) + vⱼ²/(nⱼ − 1)]
qᵢⱼ  = √2 |dᵢⱼ| / SEᵢⱼ
调整 P = Pr(Q(k, νᵢⱼ) ≥ qᵢⱼ)
同时区间 = dᵢⱼ ± Q⁻¹(1−α, k, νᵢⱼ) SEᵢⱼ / √2
```

差值按表中 A 减 B 的方向计算。用未舍入的同时区间判定，包含零时不标记显著。
组均值图的个体区间是否重叠不能代替这项检验。详见[独立数值对照及机台示例](research/welch-numeric-checks-2026-12-12.md)。

## I-MR

默认移动极差长度 `w = 2`。

- 单值中心线：`X̄`
- 移动极差：窗口 `w` 内 `max - min`（`w=2` 时即 `|x_i - x_{i-1}|`）
- `MR̄`：用于估计的移动极差平均值（可选中位数）
- `σ_within = MR̄ / d2(w)`，`d2(2) = 1.128`
- I 图控制限：`X̄ ± 3 σ_within`
- MR 图中心线：`MR̄`；UCL = `D4(w) * MR̄`；LCL = `D3(w) * MR̄`
- Test 1：点落在控制限外

### MSSD 估计

设参与估计的相邻差分有 m 对，平方和为 S，组内 σ 为 √(S/(2m)) 除以修正常数。跨阶段和涉及剔除行的差分不参与估计。连续样本 N = m+1，N ≤ 100 采用公开 c4′ 表值，101 到 500 按 1/N 在相邻节点间插值。多对差分互不共享观测时采用 c4(m+1)。超过 500 点或中断后仍有部分重叠时，用共享一个观测的相邻差分对数 k 计算一阶近似 1−(2m+k)/(8m²)。插值和近似结果带提示，指定历史 σ 时沿用历史值。

## Xbar-R

以下公式适用于等组长、未指定历史参数的情形。常数表支持 2 至 25，独立 Xbar-R 分析要求各组有效观测数不超过 8。

- `σ_within = R̄ / d2(n)`
- Xbar：`X̿ ± A2(n) * R̄`，其中 `A2 = 3 / (d2 * sqrt(n))`
- R 图：中心线 `R̄`，LCL = `D3 * R̄`，UCL = `D4 * R̄`
- `D3 = max(0, 1 - 3 d3/d2)`，`D4 = 1 + 3 d3/d2`

数据可按固定子组大小切分，或按子组标识列聚合。

## P 图

- `p̄ = 总不合格品数 / 总检验数`
- 第 i 个子组：`UCL/LCL = p̄ ± 3 sqrt(p̄(1-p̄)/n_i)`，并截断到 `[0, 1]`
- Test 1：点出限

## Xbar-S

对每个等大小子组计算均值 `x̄_i` 和样本标准差 `s_i`：

- `S̄ = mean(s_i)`
- `c4(n) = sqrt(2/(n-1)) * Γ(n/2) / Γ((n-1)/2)`
- `σ_within = S̄ / c4(n)`
- Xbar 控制限：`X̿ ± A3(n) * S̄`，`A3 = 3/(c4*sqrt(n))`
- S 图控制限：`B3*S̄`、`B4*S̄`
- `B3 = max(0, 1 - 3*sqrt(1-c4²)/c4)`，`B4 = 1 + 3*sqrt(1-c4²)/c4`

### 独立 Xbar-R 和 Xbar-S 如何处理不等长子组

固定组长时，按原始行位置划分。缺失、非数值或排除只会减少所在组的有效观测数，后续组的行不会前移补位。按子组列分组时，按有效观测中标签首次出现的顺序汇总同一标签。有效测量缺少子组标签会返回诊断。

若未指定历史 σ，使用估计范围内至少含两个有效观测的子组。下表中的量按对应权重求加权平均，组长相同时退化为上面的等组长公式。

| 分析 | 第 i 组的 σ 估计 | 权重 |
| --- | --- | --- |
| Xbar-R | `Rᵢ / d₂(nᵢ)` | `d₂(nᵢ)² / d₃(nᵢ)²` |
| Xbar-S | `sᵢ / c₄(nᵢ)` | `c₄(nᵢ)² / (1 − c₄(nᵢ)²)` |

均值图的控制限为阶段中心线加减 `3σ / √nᵢ`。只剩一个有效观测的子组仍可显示均值，R 或 S 图对应位置留空。没有有效观测的子组不生成统计点。参见[分组样例](../samples/control_charts/variables_subgroups/README.md)、[子组构造](../src/application/column_assembly.cpp)和[控制限计算](../src/domain/statistics/control_charts.cpp)。

## 正态性检验与正态概率图

正态性检验使用 Anderson-Darling。设有效样本量为 `n`，样本均值为 `x̄`，
样本标准差为 `s`，排序后观测为 `x_(1) ≤ ... ≤ x_(n)`：

```text
z_i = (x_(i) - x̄) / s
F_i = Φ(z_i)
A²  = -n - (1/n) Σ_{i=1..n} [(2i-1) ln(F_i) + (2n+1-2i) ln(1-F_i)]
```

其中 `Φ` 为标准正态 CDF。计算前对 `F_i` 做极小值裁剪以避免 `ln(0)`。
DataLab 同时输出原始 `A²` 与 Stephens 修正 `A²*`，并用分段近似求 p 值。
判定为 `reject` / `fail_to_reject` / `not_computed`：`p < alpha` 时拒绝正态假设；
`p ≥ alpha` 时输出“未拒绝正态假设”，不得写成“数据服从正态分布”。
契约：`n < 3` 或 `s = 0` 不计算 AD；`3 ≤ n < 8` 仍计算但发出 `sample_size_warning` /
`assumption_not_verified`。默认 `alpha = 0.05`。p 值限制在 `[0,1]`。

正态概率图默认使用 Blom 作图位置（代码中 `index` 从 0 起算，等价于 1-based 的
`i - 0.375`）：

```text
p_i = (i + 0.625) / (n + 0.25)     （i = 0,1,...,n-1）
y_i = Φ⁻¹(p_i)
```

Minitab 概率图位置方法可配置为 median rank，手工对照时必须保持位置方法一致。

## NP、C、U 图

- NP 图：中心线 `n_i * p̄`，控制限 `n_i*p̄ ± 3*sqrt(n_i*p̄*(1-p̄))`，LCL 截断到 0
- C 图：中心线 `c̄ = mean(c_i)`，控制限 `c̄ ± 3*sqrt(c̄)`，LCL 截断到 0
- U 图：`u_i = c_i/n_i`，中心线 `ū = Σc_i/Σn_i`，控制限 `ū ± 3*sqrt(ū/n_i)`，LCL 截断到 0

P、NP 图把观测对象分为合格/不合格两类，遵循二项分布；C、U 图统计一个
单位中可以重复出现的缺陷数，遵循泊松分布。P 图显示不合格品率，NP 图显示
不合格品数；U 图显示单位缺陷数，C 图显示每个固定大小样本的缺陷数。

四种图均默认使用 Test 1：当绘制点低于 LCL 或高于 UCL 时标记为超限点。
P、U 图的控制限可以随子组分母变化；NP 图的中心线和控制限也随子组大小变化；
C 图要求各子组单位数相同。输出页除控制图外，还提供逐子组表格，包含原始计数、
分母、绘制值、中心线、LCL、UCL 和 Test 1 状态。

严格输入：计数与分母必须是非负整数；分母不能为 0；P/NP 要求
`defectives ≤ inspected`。非法输入返回诊断，不静默修正。

## Laney P' / U' 图

Laney 图在传统 P/U 图基础上，用标准化点的相邻移动极差估计额外离散
（overdispersion / underdispersion）。无偏常数 `d2(2) = 1.128`。

### Laney P'

设第 `i` 个子组不合格品数为 `d_i`、检验数为 `n_i`：

```text
p_i = d_i / n_i
p̄   = Σd_i / Σn_i          （或由历史中心线指定）
Z_i = (p_i - p̄) / sqrt(p̄(1-p̄)/n_i)
MR_i = |Z_i - Z_(i-1)|     （i ≥ 2）
MR̄  = mean(MR_i)
Sigma Z = MR̄ / 1.128       （或由历史 Sigma Z 指定）

LCL_i = max(0, p̄ - 3 * SigmaZ * sqrt(p̄(1-p̄)/n_i))
UCL_i = min(1, p̄ + 3 * SigmaZ * sqrt(p̄(1-p̄)/n_i))
```

### Laney U'

设第 `i` 个子组缺陷数为 `c_i`、单位数为 `n_i`：

```text
u_i = c_i / n_i
ū   = Σc_i / Σn_i          （或由历史中心线指定）
Z_i = (u_i - ū) / sqrt(ū/n_i)
MR_i = |Z_i - Z_(i-1)|
MR̄  = mean(MR_i)
Sigma Z = MR̄ / 1.128       （或由历史 Sigma Z 指定）

LCL_i = max(0, ū - 3 * SigmaZ * sqrt(ū/n_i))
UCL_i = ū + 3 * SigmaZ * sqrt(ū/n_i)
```

### 离散解释

- `Sigma Z ≈ 1`：Laney 控制限与传统 P/U 图接近。
- `Sigma Z > 1`：过度离散，传统控制限偏窄，易产生过多误报。
- `Sigma Z < 1`：欠离散，传统控制限偏宽。
- 移动极差只取同一阶段的相邻有效子组。阶段首行的 MR 显示为 `*`，不进入平均值。相邻 Z 相等产生的零极差仍计入分母。
- 没有有效相邻对时，须提供有限且非负的历史 Sigma Z 才能绘图，此时平均极差显示为 `*`。各阶段共用总体中心或指定历史中心。P' 中心为 0 或 1、U' 中心为 0 时无法计算 Z，给出诊断并停止绘图。

### 输出口径

Laney 输出包含：`p̄/ū`、`Sigma Z`、`MR̄(Z)`、逐子组 `p_i/u_i`、`Z_i`、`MR_i`、
中心线、LCL、UCL、阶段标签、Test 1–4 失败状态，以及“历史参数 / 估计”方法回显。

## 特殊原因测试（Test 1–4）

默认启用 Test 1；Test 2–4 由分析配置显式启用。结果模型分别记录每个测试失败
的点集，而不是只保留合并后的异常点。

| 测试 | 规则 |
|------|------|
| Test 1 | 一点超出控制限：`y_i < LCL_i` 或 `y_i > UCL_i` |
| Test 2 | 连续 9 点在中心线同侧（严格大于或严格小于中心线） |
| Test 3 | 连续 6 点持续上升或持续下降 |
| Test 4 | 连续 14 点上下交替 |

图面显示策略与 Minitab 一致：同一点触发多个测试时，点标签使用**最小测试编号**；
悬停与统计表列出完整失败测试集合。

## 阶段与历史参数

- **阶段列**：可选文本/分类列。阶段标签缺失时报告原始行号并中止分析。
- **阶段切换**：图上可在阶段边界显示分隔线；参数表按阶段回显中心线/控制限来源。
- **历史中心线** / **历史 Sigma Z**：只替代估计，不改写原始计数；未提供时自动估计。
- **行筛选**：`included_rows` 与 `excluded_rows` 互斥；排除只影响估计与绘图，不修改工作表。
- **保留空位**：`leave_gaps_for_excluded = true` 时图上保留空位，源行号不重排。

## 正态过程能力

未变换时，Cp、Cpk 使用组内标准差，Pp、Ppk 使用全部有效观测的样本标准差。比较两次分析时请核对结果页的 `Within σ 来源`。

- 子组大小为 1 时，默认用移动极差均值除以对应的 d₂，与默认 I-MR 的估计方法相同。
- 子组大小大于 1 时，默认使用合并标准差 `Sp / c₄(ν+1)`。对各个至少含两条有效观测的子组，`ν = Σ(nᵢ−1)`，`Sp² = Σ[(nᵢ−1)sᵢ²] / ν`。只有一个有效值的子组可贡献总体观测，但不贡献组内自由度。
- 分析配置也支持用极差或标准差的加权方法估计组内波动。等组长时分别为 `R̄/d₂` 和 `S̄/c₄`。[活塞环对照样例](../samples/capability/README.md)的参考文件选用前者。

规格限 LSL/USL/Target 由工程输入，不从样本推导。每个存在的限必须为有限数。

- 双侧规格要求 `LSL < USL`；`LSL = USL` 返回 `invalid_specification`，不输出指数。
- 仅 LSL 时只计算 CPL/PPL；仅 USL 时只计算 CPU/PPU；另一侧保持空值。
- Within/Overall sigma 必须有限且 `> 0`，禁止输出无限 Cp/Cpk/Pp/Ppk。
- 观测先筛选有限值；观测 PPM 分母为有效 N；恰好等于规格限的值不计入超规。
- Target 缺失不计算 Cpm；Target 非有限返回 `invalid_target`，不能静默跳过。
- 有原始观测时，Cpm 分母使用 3 倍目标均方根偏差，均方使用有效 N 作分母，分子是目标到最近有效规格限的距离。只有汇总量时，均方根偏差按总体 σ 与均值偏差平方和的平方根估算。
- 正态 Z.Bench 使用两侧总超规概率反算，单侧直接使用该侧 Z。原始观测参与计算时，规格距离保留中心化均值偏移。能力指数或置信限超出可表示范围时留空。
- 组间和组内合并能力的 Cp 与 Cpk 区间使用组间、组内均方及各自自由度估算有效自由度。实测数据、公式来源、误差与适用边界见[数值对比报告](research/quality-numeric-checks-2026-12-12.md)。
- 领域层不假设过程已经稳定或正态，结果带 `assumption_status = not_verified`。
- 诊断码包括 `invalid_specification`、`invalid_target`、`invalid_within_sigma`、
  `invalid_overall_sigma`、`assumption_not_verified`。
- 双侧指数置信区间：Cp/Pp 为 χ² 尺度
  `C·√(χ²_{α/2,ν}/ν)` 至 `C·√(χ²_{1-α/2,ν}/ν)`；Cpk/Ppk 为 Bissell 近似
  `C ± z_{1-α/2} √(1/(9N)+C²/(2ν))`。缺规格侧保持空值。不是 Kushler–Hurwitz 全套。
  见 [`docs/adr/0008-capability-index-confidence-intervals.md`](adr/0008-capability-index-confidence-intervals.md)。

单值数据使用同一套移动极差跨度、组内 σ 估计方法和 Nelson 选项生成能力指数、I 图和 Sixpack 的 I-MR 图。稳定性初筛统计 I 图中超出控制限的点。初筛通过并不能证明过程稳定。

## Johnson 变换过程能力

Johnson 族与定义域见 [`docs/research/johnson-sarima-lognormal-formulas.md`](research/johnson-sarima-lognormal-formulas.md)。DataLab 用 Chou et al. (1998) 分位匹配，并在变换后用 Anderson–Darling p 值选择 **p 最大且 p > 0.10** 的 SB/SL/SU 变换。找不到合格变换时输出 `johnson_transform_not_found`，不填写伪造 Pp。规格限可变换时，对变换后数据按正态 overall 公式计算 Pp/Ppk；不报告 within Cp/Cpk（`within_not_applicable_after_johnson`）。规格限越出定义域时输出 `johnson_spec_outside_support`。数值是公式参考，不是 Minitab 导出。解释层不得写成「已正态」或「过程合格」。

## 非正态过程能力（ISO 百分位法与 Z 值法）

Weibull 和对数正态拟合使用有限正观测。非正值剔除数量单独提示。样本均值、样本数、实测 PPM、直方图和稳定性检查均取这批数据。Johnson 和非正态分析保留原始单位的直方图和规格线，避免把变换后的矩或非正态拟合的矩画成正态密度。

默认 ISO 百分位法使用拟合分布的分位数 `Q(p)`。令 `L=Q(0.00135)`、`M=Q(0.5)`、`U=Q(0.99865)`。

```text
Pp  = (USL − LSL) / (U − L)
PPL = (M − LSL) / (M − L)
PPU = (USL − M) / (U − M)
Ppk = min(PPL, PPU)
```

选择 Z 值法时用拟合分布的累积分布函数 `F` 换算到标准正态尺度。

```text
Z.LSL = −Φ⁻¹(F(LSL))
Z.USL =  Φ⁻¹(F(USL))
Pp    = (Z.USL + Z.LSL) / 6
PPL   = Z.LSL / 3
PPU   = Z.USL / 3
Ppk   = min(PPL, PPU)
```

单侧规格只计算可用的一侧，Ppk 取该侧的指数。两种方法仅报告整体能力点估计。根据 [NIST 能力指数区间的正态前提](https://www.itl.nist.gov/div898/handbook/pmc/section1/pmc16.htm)，直接拟合非正态分布时不套用 χ² 或 Bissell 区间。上下限列留空并给出说明。

不报告 Cp/Cpk。期望 PPM 由 `F(LSL)` 与 `1−F(USL)` 得到。不做 Gamma 或三参数分布。拟合未拒绝假设不等于已证明过程服从该分布。

## 过程能力 Sixpack

Sixpack 对个体数据同时展示 I 图、MR 图、能力直方图、正态概率图、最近 25 个观测趋势图和能力指标表。

- 正态概率图按排序后的观测值 `x_(i)` 与 Blom 作图位置
  `p_i = (i + 0.625) / (n + 0.25)` 计算。
- 理论分位数为标准正态分布分位数 `z_i = Φ⁻¹(p_i)`。
- 图中相关系数为 `corr(z_i, x_(i))`，用于辅助判断正态关系，不能替代正式正态性检验。
- I 图的 `σ_within` 必须与能力分析的 Within StDev 使用同一 MR-bar/d2 估计。
- 结论卡默认以 `Cpk/Ppk = 1.33` 作为调查提示阈值，不是已验证的过程合格结论。

Sixpack 的指数沿用[正态过程能力](#正态过程能力)的计算方法。多件子组时，Sixpack 中的 Xbar-R 图仅绘制完整子组。未画出的不完整子组中，有效值仍参与总体统计，至少含两个有效观测的子组也参与组内估计。图中使用极差不代表能力表也使用极差估计组内 σ。

```text
CPL = (mean - LSL) / (3 * sigma_within)
CPU = (USL - mean) / (3 * sigma_within)
Cpk = min(CPL, CPU)
Cp  = (USL - LSL) / (6 * sigma_within)

PPL/PPU/Ppk/Pp 将 sigma_within 换成 sigma_overall。
```

PPM（正态假设）：

- 期望低于 LSL：`1e6 * Φ((LSL-mean)/sigma)`
- 期望高于 USL：`1e6 * (1-Φ((USL-mean)/sigma))`
- 观测 PPM：有效样本中严格低于 LSL 或严格高于 USL 的比例 × 1e6。等于规格限不计超规。

`Φ` 使用 `0.5 * (1 + erf(z / sqrt(2)))`。

## 配对 t 检验、Tukey 和比例推断

配对 t 检验先对完整配对计算 `d_i = x_{1i} - x_{2i}`，再对差值执行单样本
t 检验：

```text
d̄ = Σd_i / n
s_d = sqrt(Σ(d_i-d̄)²/(n-1))
SE = s_d / sqrt(n)
t = d̄ / SE
DF = n - 1
```

两比例检验默认报告 separate-estimates 的正态近似；当样本计数适用时同时报告
Fisher 精确检验。列联表卡方输出 Pearson χ²、似然比 χ²、期望频数、原始残差、
标准化残差、调整残差和单元贡献。期望频数小于 1 时不显示近似 P 值。

单因素 ANOVA 的 Tukey–Kramer 多重比较复用总体误差均方与自由度。均值差标准误为 √[MSE × (1/nᵢ + 1/nⱼ)]，学生化极差统计量为 √2 × |均值差| / 标准误。
不等方差的 Games–Howell 比较使用各组自身的样本方差及每对的自由度，公式见上文。
两种情形均需结合调整 P 值、同时区间与工程容差解读。

## 线性判别与分类验证

同一个 `discriminant` 命令可运行线性判别，或对 K 近邻和高斯朴素贝叶斯进行交叉验证。类别响应、数值特征和可选批次列必须彼此独立选列。先排除指定行，跳过不完整记录后再建立类别。批次只用于分折。

### 线性判别

设 C 为类别数、N 为有效样本数，π_c = n_c/N，μ_c 为类均值。合并类内协方差的分母为 N−C。
计算 `g_c(x) = log π_c − (x−μ_c)ᵀΣ⁻¹(x−μ_c)/2`，选取得分最高的类。求差时保留类均值的浮点舍入余量。各列先按二进制量级缩放，再按类内标准差归一化，从相关矩阵求逆，减小单位和仪器零点变化的影响。类内零波动或协方差奇异时给出诊断。

线性判别表的准确率是训练准确率。如果只有一个有效方向，得分图横轴显示原表行号。没有可用多类方向时跳过投影。

### 分类交叉验证

折数范围为 2 至 20，默认 5。未选择批次时按类别分层，保持每类记录在工作表中的相对顺序。每类有效行数至少等于折数。指定批次时将批次按行数降序分配给当前行数最少的折，大小相同的批次按首次出现顺序排列，折负载相同时优先选较小的折号。训练折缺类时停止，避免将不完整结果混入指标。

K 近邻在比较平方距离时保留求和舍入余量。高斯朴素贝叶斯会跳过在各类别上均值和方差都相同的特征，
因为该特征在每一类得分中贡献相同的加数。两项处理可降低整批数据漂移对分类结果的影响。

每折仅使用训练行估计总体标准差（分母为该折训练行数）与均值，按 `z = (x−μ)/σ` 标准化。训练折中的常量列在本折忽略，所有特征均为常量时停止。两个模型使用相同分折与标准化。

- **K 近邻**按标准化欧氏距离选 K 个样本，等权投票。默认 K=5，范围为 1 至各折训练行数的最小值。第 K 位同距时按原表行顺序取舍。
- **高斯朴素贝叶斯**假定类内特征条件独立且近似正态。每个类别的先验为训练行占比。`v_cj` 为该类别标准化特征 j 的总体方差加 10⁻⁹。计算 `log π_c − ½Σ_j[log v_cj + (z_j−μ_cj)²/v_cj]`，选最大值。
- 候选类别票数或得分相同，按固定的类别名称 UTF-8 字节顺序取首项。所有指标先汇总每行唯一的留出预测。实际类别按行、预测类别按列显示。热图为行内百分比，类别超过 24 个时只列出非零计数，避免生成巨大的空矩阵。

```text
准确率       = 正确分类总数 / N
每类精确率   = 该类正确数 / 该类预测数
每类召回率   = 该类正确数 / 该类实际数
每类 F1      = 2 × 该类正确数 / (该类预测数 + 该类实际数)
平衡准确率   = 各类召回率的算术平均
宏平均 F1    = 各类 F1 的算术平均
```

未预测出某类时，该类精确率显示为横线，召回率和 F1 为零。按批次验证可隔离同批记录，无法替代未来时间段的独立验证。参阅[样本、对照与适用范围](research/classification-validation-2026-12-12.md)。

“各折验证结果”列出每折的训练和验证行数、类别覆盖、错误数与准确率。验证折缺少任一类别时，全类别平衡准确率显示为 `*`。总体指标按所有折外预测合并计算，折大小不同时每条记录仍只占一次权重。

### 嵌套交叉验证与自动选 K

选择“嵌套交叉验证 · 自动选 K”后，界面隐藏手动邻居数。固定 K 和双模型比较仍使用原有设置。
外层用于评估，内层只接收当前外层的训练行。内外层分别在各自训练行上重新估计标准化参数、识别常量列。
指定批次后，两层均按完整批次留出。同一个零件多次测量时，建议将零件号指定为批次列。

内层最多 3 折，受训练集内最小类别样本数和批次数限制。候选集合为 1、3、5、9、15、25，
去掉大于任一内层训练集行数的候选。每个内层验证样本只做一次最近邻搜索，
按距离从近到远累积候选的票数。合并内层各行的留出预测后比较平衡准确率，差距不超过 10⁻¹⁴ 时取较小 K。
内层无法分成两折、任一内层训练集缺类或所有特征均为常量时，报告无法选参，不转用外层验证数据。

每个外层训练集使用自己选定的 K 预测留出行，K 值列在“各折验证结果”中。
这些 K 值服务于本次泛化评估，不代表可直接部署的单个模型。详见[公开样本和批次隔离对照](research/regression-generalization-2026-12-14.md)。

### CART 与随机森林

CART 按特征排序，在相邻不同值之间比较分裂收益。分类按 Gini 下降选切分，回归按误差平方和下降选切分。阈值采用左侧包含等号的规则。两数之间没有可表示的中点时可直接使用左值。预测相同时不强行切分。

随机森林在每个节点独立抽取候选特征。分类默认 `floor(sqrt(p))`，回归默认 `max(1, floor(p/3))`，参考 [R randomForest 的 mtry 设置](https://search.r-project.org/CRAN/refmans/randomForest/html/randomForest.html)。袋外预测仅汇总没有抽到该行的树。没有袋外票数的行显示为 `*`，袋外指标分母取实际覆盖行数。按行抽样无法隔离同批次记录，跨批次应用应另做独立验证。参见[随机森林说明](research/p5_random_forest.md)。

## 线性回归

DataLab 的线性回归模型包含截距：

```text
y = Xβ + ε
β̂ = argminβ ||y-Xβ||²
SSE = Σ(y_i-ŷ_i)²
MSE = SSE / (n-p-1)
R² = 1 - SSE/SST
R²(adj) = 1 - [SSE/(n-p-1)]/[SST/(n-1)]
```

先平移并按二进制量级缩放输入。按原列顺序做一次 Householder QR 分解并拒绝数值秩亏设计。
系数、标准误、协方差及平方和还原至输入单位。设缩放后设计矩阵为 QR，第一列是截距，
w 是缩放后的响应，u 为 Qᵀw，C 为 R⁻¹R⁻ᵀ。每个预测变量对应一个自由度。

- 第 j 项顺序平方和为 uⱼ²。对非截距项求和得到回归平方和，直接用 SSR/SST 算 R²，避免弱信号被相减舍去。
- 第 j 项调整平方和为缩放系数的平方除以 Cⱼⱼ。顺序平方和随列顺序改变，调整平方和用于检验控制其他变量后的贡献。
- VIF 等于 Cⱼⱼ 乘以该预测变量的中心化平方和。容差为 1/VIF，越接近零，该列越能被其他列解释。
- 标准化条件数为去掉截距后，各列中心化并归一为单位长度的矩阵的最大与最小奇异值之比。程序对 R 的对应小矩阵做单边 Jacobi 迭代。它反映全模型的共线性，VIF 用于定位具体列。

在缩放响应单位下，若残差平方和不超过 (8ε)² × 参数个数 × ‖w‖²，将残差视为舍入级误差。ε 是双精度机器精度。
此时不提供 t、F、p 和 Durbin-Watson 检验结论。常量响应的 R² 留空。
计算示例和压测方法见[多元回归与泛化验证记录](research/regression-generalization-2026-12-14.md)。

`error_df = N-p-1`；当
`error_df ≤ 0` 时仍可给出系数点估计，但不输出 t/F/P。内部标准化残差为
`e_i / (s√(1-h_ii))`；学生化残差为 `e_i / (s_(i)√(1-h_ii))`，其中 `s_(i)` 为
删除第 i 个观测后的残差标准差；删除学生化残差为 `(e_i/(1-h_ii)) / s_(i)`。
Durbin-Watson 只按用户输入顺序计算，不静默按时间重排。α=0.05 近似 dL/dU（15≤n≤100，1≤k'≤5）给出判定区；范围外标 `not_computed`。VIF>5 只作为共线性调查提示，不自动删列。
解释层不得只看 R² 或残差 AD p 值判定模型合格。

### 留一预测和最佳子集

每个响应与候选预测列都有效的行只计一次。各子集共用同一批完整记录。`PRESS = Σ[eᵢ/(1−hᵢᵢ)]²`，`R²(pred) = 1−PRESS/SST`。删除某行会导致秩亏或杠杆值过于接近 1 时，这两项显示为 `*`，保留仍可估计的拟合指标。

同样大小的子集按 R² 降序保留。含截距时 `Mallows Cp = SSE_subset/MSE_full − N + 2(k+1)`，k 为子集预测变量数。全模型秩亏、无误差自由度或残差接近数值舍入误差时，Cp 留空。筛选逻辑参考 [Minitab 最佳子集回归](https://support.minitab.com/en-us/minitab/help-and-how-to/statistical-modeling/regression/how-to/best-subsets-regression/methods-and-formulas/methods-and-formulas/)。同一份数据用于选模和指标估计，最终预测效果仍需独立样本确认。

## Box-Cox 变换

Box-Cox 仅接受严格正值。令 `G` 为几何均值，标准化变换为：

```text
W = G ln(Y)                         λ = 0
W = (Y^λ - 1)/(λ G^(λ-1))           λ ≠ 0
```

DataLab 在 `[-5, 5]` 网格搜索使变换后样本标准差最小的 λ，并可将结果圆整到
常用的 `-2、-1、-0.5、0、0.5、1、2`。输出保留 lambda 搜索序列和变换后数据，
零值或负值返回诊断而不自动修正。

## 控制图特殊原因判异规则

规则定义参阅 [Minitab 特殊原因检验](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/supporting-topics/basics/using-tests-for-special-causes/)。Test 4 要求连续 14 点上下交替。每个转折点直接比较相邻值，等值中断，避免微小差值相乘下溢漏判。切换阶段时重新开始计数。同一模式可有多个触发点，窗口中的点仅用于高亮。

支持分区检验的控制图还可启用以下规则。

- Test 5：连续 3 点中至少 2 点位于同侧 2σ 外。
- Test 6：连续 5 点中至少 4 点位于同侧 1σ 外。
- Test 7：连续 15 点均位于中心线 1σ **内**，使用 `|y-CL| < σ`，等于 1σ 不计入。
- Test 8：连续 8 点均在中心线任一侧的 1σ 外（不要求上下交替）。

每个测试独立保留失败点集；同一点触发多个测试时，图面仍显示最小测试编号，
表格和悬停信息保留完整测试集合。

## 柏拉图图

类别按缺陷计数从高到低排序。设类别 `i` 的计数为 `Count_i`，总计数为
`Total = ΣCount_i`：

```text
Percent_i = 100 * Count_i / Total
CumPct_k  = 100 * Σ(i=1..k) Count_i / Total
```

累计百分比线用于判断前几个类别贡献了多少问题；它不是新的缺陷计数。
可选的 `Other` 阈值会**保留**累计百分比首次超过阈值的那一类，并将其后剩余类别合并为
`Other`，且 `Other` 固定显示在最后。

## 数据治理

- 原始数据永不修改。
- 排除行只作用于分析配置，工作表用底色标记。
- 报告必须回显方法、列、规格限和 σ 估计方法。

## 非参数检验

Mann–Whitney 检验将两组观测合并排序，并列值使用平均秩。第一组秩和为 `W`：

```text
E(W) = n1(n1+n2+1)/2
Var(W) = n1*n2(n1+n2+1)/12
Var_ties = n1 n2 / 12 · [N+1 − Σ(t³−t)/(N(N−1))]
Z = (W − E(W) − c) / √Var     c = ±0.5 连续性修正
```

存在 ties 时同时输出调整 P 与未调整 P。Wilcoxon signed-rank 对非零配对差值的绝对值排序并分别累计正负秩；结用 midrank，方差减去 `Σ(t³−t)/48`。统计量保持 W+/W-，不改写成 Walsh 显示。单样本 Wilcoxon 对 \(x_i-\eta_0\) 使用同一符号秩核，并报告 Walsh 估计中位数与正态近似 CI（公式参考）。Kruskal–Wallis 对所有组联合排序，输出 `H` 和 ties 修正后的 `H(adj)`，组 Z 为

```text
Z_j = (R̄_j − (N+1)/2) / sqrt( (N+1)(N−n_j)/(12 n_j) )
```

Mann–Whitney / Wilcoxon / Sign / Mood / Kruskal–Wallis / Friedman / McNemar / Cochran Q 服务层输出相应表与（适用时）箱线/个体值图，`source_row` 可追溯。Friedman 可选 `posthoc=nemenyi`（默认无后比较）。Sign 主 P 为二项精确。Mood 用总体中位数 2×k Pearson χ²（N≤ 含等于 M）。McNemar 使用 Edwards 连续性校正；Cochran Q 用于 k≥3 配对二元宽表，且不改列联表卡方命令。

## EWMA 与 CUSUM

EWMA 递推为：

```text
Z_t = λx_t + (1-λ)Z_(t-1)
SE(Z_t) = σ sqrt[ λ/(2-λ) * (1-(1-λ)^(2t)) ]
UCL/LCL = μ ± k SE(Z_t)
```

Tabular CUSUM 使用：

```text
C+_t = max(0, C+_(t-1) + x_t - μ0 - K)
C-_t = max(0, C-_(t-1) + μ0 - x_t - K)
```

当 `C+ > hσ` 或 `C- > hσ` 时分别报告上侧或下侧信号。

## Crossed Gage R&R

新分析默认仅在交互项 P 值可估计且严格大于 0.25 时合并。也可选择始终保留交互项。合并时重复性均方为
(SS交互 + SS重复) / (DF交互 + DF重复)，交互方差置零，操作员和零件的方差估计也改用该合并均方作误差项。
ANOVA 表保留完整模型，摘要列出实际使用的方差分量模型。重算沿用已保存的交互项处理选项。

Crossed Gage R&R 要求每个零件×操作员组合具有相同重复次数。ANOVA 方差分量
包含 Part、Operator、Part×Operator 和 Repeatability：

```text
Total Gage R&R = Repeatability + Reproducibility
Total Variation = Total Gage R&R + Part-To-Part
%Contribution = VarComp / Total Variation * 100
Study Var = 6 * SD
%Study Var = SD_component / SD_total * 100
%Tolerance = Study Var / (USL - LSL) * 100
ndc = floor(1.41 * SD_part / SD_gage_rr)
```

`ndc < 1` 时报告为 1；`ndc < 5` 只作为调查提示。负方差分量截断为 0 时保存
截断前值并发出 `negative_variance_component`。公差为 NaN/无穷/负数返回
`invalid_tolerance`；公差为 0 时不计算 %Tolerance。

非平衡设计、组合缺失、重复次数不足或总变异为 0 时返回诊断。

## 时间序列平滑

单指数平滑使用：

```text
S_t = αY_t + (1-α)S_(t-1)
```

双指数平滑使用 level/trend：

```text
L_t = αY_t + (1-α)(L_(t-1)+T_(t-1))
T_t = γ(L_t-L_(t-1)) + (1-γ)T_(t-1)
F_(t+m) = L_t + mT_t
```

输出 MAD、MSD、MAPE 和基于 `1.96 * 1.25 * MAD` 的预测区间。

## 双因素/因子 ANOVA

因子模型使用设计矩阵 `X` 表示主效应和交互效应：

```text
y = Xβ + ε
β̂ = argminβ ||y - Xβ||²
SS_Total = Σ(y_i - ȳ)²
SS_Error = Σ(y_i - ŷ_i)²
MS_term = SS_term / DF_term
F_term = MS_term / MS_Error
```

顺序平方和（Seq SS）按模型项加入顺序计算；调整平方和（Adj SS）在控制其余
模型项后计算。线性回归多预测变量时，每项输出 Seq SS 与 Adj SS；
秩亏或共线项不输出伪造 F/P。交互项由两个因子的编码列逐列相乘得到。设计矩阵秩亏、因子
水平不足或组合缺失时不强行产生 F 检验，并在输出中标记诊断。

Minitab 参考：[Regression ANOVA](https://support.minitab.com/en-us/minitab/help-and-how-to/statistical-modeling/regression/how-to/fit-regression-model/methods-and-formulas/analysis-of-variance/)

## 回归残差诊断

回归残差定义为：

```text
e_i = y_i - ŷ_i
DW = Σ(i=2..n)(e_i - e_(i-1))² / Σ(i=1..n)e_i²
VIF_j = 1 / (1 - R²_j)
```

残差图按 Minitab 语义分别检查：残差与拟合值的随机性和等方差性、残差与
观测顺序的独立性、残差正态概率图的线性，以及残差与预测变量的非随机模式。
Cook's D、DFITS、杠杆值和删除学生化残差用于标记可能影响模型的观测。

## ARIMA 基础预测

先选定差分阶数 d，再按 AIC、AICc 或 BIC 比较同一差分序列上的候选。界面默认 d = 1，另可选原序列和二阶差分。已平稳的序列可选 d = 0。程序不自动检验平稳性。选择数值时间列后，两列有效观测须来自相同原始行，时间须严格递增且等间隔。省略时间列时按有效观测的顺序编号，需自行确认缺失记录没有造成断期。

候选包含带截距的 AR(1) 至 AR(3)、MA(1) 以及 d > 0 时的常数差分模型。AR 使用中心化、缩放后的 QR 最小二乘，MA(1) 固定样本均值，在 −0.99 至 0.99 之间按 0.01 步长搜索。混合 ARMA 和季节项不在此入口内。d = 2 时常数二阶差分允许二次趋势，外推前需判断是否符合实际过程。

~~~text
W_t = (1-B)^d Y_t
AR(p)    W_t = c + Σ φ_j W_(t-j) + ε_t
MA(1)    W_t = c + ε_t + θ ε_(t-1)
k = p + q + 2
-2 log(L) ≈ n [log(2π) + 1 + log(评分 SSE / n)]
AIC  = -2 log(L) + 2k
AICc = AIC + 2k(k+1)/(n-k-1)
BIC  = -2 log(L) + k log(n)
~~~

- **拟合 N** 等于有效观测数减去 d 和 max(p,q)。每阶单独拟合，SSE 包含该阶全部可估计的单步残差。用于初始化的行在拟合和残差栏显示 *。
- **评分 N** 是本轮候选共同拥有残差的末尾连续观测数 n。评分 SSE 仅累加这 n 行残差的平方。各候选使用同一评分区间，换算测量单位时各信息准则增加相同的常数。残差方差为零或小于可表示的正规正数下限时，对数项使用该下限并给出提示。
- **AICc** 的 k 包含滞后系数、常数或漂移以及创新方差。选择 AICc 时先剔除自身拟合 N 不大于 k+1 的候选，再确定共同区间。全都不可用时提示增加样本或改用其他准则。选择 AIC 或 BIC 时保留可拟合候选，无法计算的 AICc 显示 *。
- **预测区间** 使用各模型全部拟合残差估计创新方差 σ² = SSE / 拟合 N。令 ψ 为模型冲击响应，逐阶反差分后，h 步近似 95% 区间半宽为 1.959964 × σ × √(ψ₀² + … + ψₕ₋₁²)。区间未包含参数估计的不确定性。
- **误差** 仅对可估计单步残差统计。MAPE 跳过实际值为零的行。MASE 用这些残差的平均绝对值除以完整训练序列一阶差分的平均绝对值。分母为零时不给出 MASE。两项均为样本内指标，还需用留出数据评价预测能力。

参数计数、差分阶数与预测区间参见 [Forecasting: Principles and Practice 第 9 章](https://otexts.com/fpp3/arima.html)，误差尺度见[第 5 章](https://otexts.com/fpp3/toolbox.html)。这里使用条件残差的高斯近似，不保证与其他软件的迭代估计数值相同。[预测样例](../samples/time_series/arima/README.md)对应的公式参考表位于 [arima_trend_golden.tsv](../tests/fixtures/minitab/expected/arima_trend_golden.tsv)，只列出 AR 和漂移候选，尚待用 Minitab 导出结果独立对照。

回归 ANOVA 的 Seq SS / Adj SS 与 Minitab Type I/III 对照见
`tests/fixtures/minitab/expected/regression_golden.tsv`（容差：系数/SS 相对 ≤1e-4，
AICc 绝对 ≤0.01，Forecast 绝对 ≤0.05）。

## 二元 Logistic 回归

二元响应使用 logit link：

```text
p_i = 1 / (1 + exp(-x_i'β))
logit(p_i) = log[p_i/(1-p_i)] = x_i'β
W_i = p_i(1-p_i)
β_new = β_old + (X'WX)^(-1)X'(y-p)
OddsRatio_j = exp(β_j)
```

模型使用 IRLS 迭代最大化二项分布似然。输出 Coef、SE Coef、Z、P、Odds Ratio
及其置信区间，并报告 Log-Likelihood、Deviance、AIC 和 BIC。完全分离、
准完全分离、概率溢出、设计矩阵秩亏或不收敛时返回诊断，不将发散系数解释为
稳定结果。

## 一方差与两方差检验

一方差检验的正态假设方法使用：

```text
χ² = (n-1)s² / σ0²
DF = n-1
```

两方差 F-test 使用：

```text
F = s1² / s2²
DF1 = n1-1
DF2 = n2-1
```

Levene/Brown–Forsythe 方法将每个观测转换为相对于组中位数的绝对偏差：
`Z_ij = |Y_ij - median(group_j)|`，再对 Z 做单因素方差分析。菜单方法 `levene`
使用该中位数口径；`levene_mean` 保留 1960 均值版。缺 JSON 字段仍默认 `f`。
F-test 只在近似正态时作为主要结论；Levene 用于更稳健的非正态比较。
k 组等方差使用测量列加分组列。Levene（中位数）为稳健默认。两样本可选 Bonett（Banga–Fox 修正峰度，SD 比区间；公式参考）。k≥2 可选 Bartlett（正态敏感 χ²）。单因素 Tukey 输出下限/上限列、差值区间图与 Grouping Information 字母。
未拒绝原假设不得写成已证明方差相等。零组内偏差只诊断，不伪造 F=1。

## 时间序列分解

固定季节周期 `m` 时，分解模型为：

```text
Additive: Y_t = Trend_t + Seasonal_t + Error_t
Multiplicative: Y_t = Trend_t * Seasonal_t * Error_t
Trend_t = b0 + b1*t
```

先用长度为 `m` 的中心移动平均提取趋势，再对加法模型计算
`Y_t - MovingAverage_t`，对乘法模型计算 `Y_t / MovingAverage_t`。按季节位置
取 raw seasonal 的中位数，并分别归一化到均值 0 或 1。预测值由趋势项和季节
指数重新组合得到。乘法模型要求响应值严格为正，周期不足两个完整季节时返回诊断。

## 2 水平全因子设计

每个因子使用编码水平 `-1` 和 `+1`。`k` 个因子的完整设计包含：

```text
N = 2^k
```

主效应使用高、低水平响应均值之差：

```text
Effect(A) = Mean(Y | A=+1) - Mean(Y | A=-1)
Coefficient(A) = Effect(A) / 2
```

交互项使用编码列乘积，例如 `AB = A * B`，并按同样方式计算效应。
随机运行顺序使用可复现种子；区组只改变运行分配，不改变标准设计顺序。
中心点不参与二水平效应估计，用于检查曲率和提供重复中心响应。

## Nested Gage R&R

嵌套设计要求每个部件只属于一个操作者，且各操作者下的部件数和重复数一致。
ANOVA 方差分量按嵌套模型的均方差估计，负的抽样方差分量截断为零，并在诊断中
报告。输出包括：

```text
%Contribution = 100 * VarianceComponent / TotalVariance
StudyVariation = 6 * sqrt(VarianceComponent)
%StudyVariation = 100 * StudyVariation / TotalStudyVariation
ndc = floor(1.41 * PartVariation / GageRRVariation)
```

公差百分比仅在输入 tolerance 大于零时计算。非平衡嵌套数据不强行套用平衡
ANOVA 公式。

## 属性一致性分析

评级数据按部件和评估者对齐。观察一致率为完全相同评级的比例；Kappa 使用：

```text
Kappa = (P_observed - P_expected) / (1 - P_expected)
SE(Kappa) 由渐近方差估计
CI = Kappa ± z_(1-alpha/2) * SE(Kappa)
```

报告评估者内一致性、评估者间两两 Cohen Kappa、与标准的一致性，以及在评估者不少于 3 人时的
Fleiss overall Kappa。空评级不进入分母，但缺失数量必须在诊断中显示。`P_expected = 1` 时
Kappa 不可识别，不计算无限标准误。重复次数不一致返回 `unbalanced_replicates`，不静默截断。
`kappa_weight_scheme` 默认 `none`（未加权 Cohen/Fleiss）。为 `linear` / `quadratic` 时两两
Cohen 与 vs-standard 使用 Cohen (1968) 加权 Kappa（`cohen_linear` / `cohen_quadratic`）；
Fleiss overall **保持未加权**并诊断 `fleiss_remains_unweighted`。评级须可映射为有序数值
等级，否则诊断 `ordinal_ratings_unranked` 并回退。这是 DataLab 可选加权 Cohen，**不是**
Minitab Attribute Agreement 默认输出（有序路径仍走 Kendall）。`ratings_are_ordinal` 默认
false；为 true 且互异数值等级不少于 3 时，另输出 Kendall W（无标准）和 Kendall τ_b（有标准）。
两水平返回 `kendall_requires_three_ordinal_levels`。拒绝 Kappa=0 或 Kendall 系数=0 不得写成
「已证明评估者一致」。临界值使用标准正态分位数。公式参考见
[`docs/research/p1_weighted_kappa_cohen.md`](research/p1_weighted_kappa_cohen.md)、
[`docs/research/kendall-exp2-lognormal3-formulas.md`](research/kendall-exp2-lognormal3-formulas.md)。

## Holt-Winters 季节性预测

加法误差模型使用：

```text
l_t = α(Y_t - s_(t-m)) + (1-α)(l_(t-1)+b_(t-1))
b_t = β(l_t-l_(t-1)) + (1-β)b_(t-1)
s_t = γ(Y_t-l_t) + (1-γ)s_(t-m)
```

乘法模型把减法项改为除法项。预测区间基于残差尺度和置信水平；滚动起点验证
只使用预测起点之前的数据，避免未来信息泄漏。准确度指标包括 MAD、MSD、MAPE、
RMSE 和相对朴素基线的 MASE。季节预测的 SARIMA 候选使用乘法多项式
`φ(B) Φ(B^s) ∇^d ∇_s^D Y_t = θ(B) Θ(B^s) ε_t` 的条件最小二乘（CSS），允许混合
p/q 与 P/Q（网格 p/q≤2、P/Q≤1）。这不是 Minitab 的迭代最小二乘 + back forecast。
固定参数 SARIMA 接口在参数不可容纳时必须返回诊断，禁止输出伪造预测。

## PCA 主成分分析

协方差 PCA 使用中心化矩阵 `S`，标准化 PCA 先按变量标准差缩放：

```text
S v_j = λ_j v_j
Coefficient_j = v_j
Loading_j = v_j * sqrt(λ_j)
Score = X_centered * v_j
Proportion_k = λ_k / Σ_{i=1}^p λ_i
```

Minitab 系数是特征向量 V；相关载荷 `v√λ` 另表输出，不得冒充官方系数。解释率分母为全部 p 个特征值，不得在截断后再求和。特征值按降序排列，得分图使用前两个保留主成分。Hotelling T² 和 Q 残差用于辅助识别多变量异常，阈值为本样本经验分位（诊断 `empirical_anomaly_quantile`），不是 Minitab T² 控制图 UCL，也不替代工艺专家确认。T²/Q 超限不得写成过程合格或失控。常量列、完整行不足和特征分解不收敛必须作为明确诊断输出。

## DOE 响应分析

二水平因子使用编码值 `x_j ∈ {-1,+1}`。含主效应和二因子交互项的模型为：

```text
Y_i = β0 + Σ β_j x_ij + Σ β_jk x_ij x_ik + ε_i
β̂ = (X'X)^-1 X'Y
```

残差为 `e_i = Y_i - Ŷ_i`，误差平方和为 `SSE = Σe_i²`，模型平方和为
`SSR = Σ(Ŷ_i - Ȳ)²`，总平方和为 `SST = Σ(Y_i - Ȳ)²`。ANOVA 使用
`MS = SS / df` 和 `F = MS_term / MS_error`。主效应按
`Mean(Y|x_j=+1)-Mean(Y|x_j=-1)` 输出，交互作用图使用各组合水平的均值。
缺失运行、重复编码运行和 `rank(X) < columns(X)` 必须作为诊断输出。

## Type 1 Gage、偏倚/线性与稳定性

Type 1 Gage 以参考值 `μ0` 为基准：

```text
Bias = ȳ - μ0
Repeatability = s
t = Bias / (s / sqrt(n))
```

偏倚置信区间为 `Bias ± t_(1-α/2,n-1) s/sqrt(n)`。线性研究把不同参考值
`r_j` 的估计偏倚拟合为 `Bias_j = a + b r_j + ε_j`，并报告截距、斜率及其
置信区间。稳定性按时间顺序绘制观测值、中心线和控制限，并保留异常点位置。

## Kaplan-Meier 与寿命分布

Kaplan-Meier 生存函数处理右删失指示 `δ_i`：

```text
Ŝ(t) = Π_(t_i≤t) (1 - d_i / n_i)
Var(Ŝ(t)) = Ŝ(t)^2 Σ d_i / (n_i (n_i-d_i))
```

其中 `d_i` 是时点 `t_i` 的失效数，`n_i` 是风险集数量。Weibull 分布使用形状
参数 `β`、尺度参数 `η`：

```text
R(t) = exp(-(t/η)^β)
t_p = η[-ln(1-p)]^(1/β)
```

指数分布是 `β=1` 的特例，`R(t)=exp(-t/η)`。删失观测只进入风险集，不计入
失效数。寿命必须为有限正数。事件列只接受明确的失效/删失编码（如 `1/0`、
`fail/censored`）；`yes`、`unknown`、`2` 等未知值进入 `invalid_event_value`
并关联原始 RowId。同一时刻的失效与删失均计入该时刻风险集，随后一起移除。
Kaplan-Meier 区间采用 log-log 变换，生存率等于 0 或 1 时上下界均显示该端点。
生存曲线未降至 0.5 时不报告中位寿命。最后一条为删失并不自动排除参数拟合。拟合结果回显 `converged`、
迭代次数和参数边界命中。
Log-rank 检验按每个失效时点比较观测失效数与风险集期望失效数：

```text
U = Σ(O_1i - E_1i)
V = Σ[d_i n_1i n_2i (n_i-d_i) / (n_i^2(n_i-1))]
χ² = U² / V,    p = P(χ²_1 ≥ χ²)
```

K 组比较使用 K−1 个独立对比，统计量为 UᵀV⁻¹U，自由度为 K−1。
首次失效时若某组已全部退出风险集，完整比较不可估计。末条失效仍计入组内失效总数。
两组和多组均用卡方分布的右尾概率。

右删失 Weibull 的对数似然为
`ℓ(β,η)=Σδ_i[lnβ-βlnη+(β-1)ln t_i]-Σ(t_i/η)^β`；
参数通过数值求解似然方程得到，AIC=`2k-2ℓ`，BIC=`k ln(n)-2ℓ`。

三参数 Weibull 增加阈值 λ，`R(t)=exp(-((t-λ)/α)^β)`（t>λ），
`t_p=λ+α[-ln(1-p)]^(1/β)`，AIC 的 k=3。实现用剖面似然（固定 λ 后复用二参数 MLE），
只接受形状 β>1 的内点。似然无界时输出 `weibull3_likelihood_unbounded`，不伪造参数。
这不是 Minitab 的 Lockhart–Stephens bias-correction。菜单 `model=weibull3`；
默认 `weibull` 仍为二参数。分布比较表不把三参数混进 AIC。
数值是公式参考，不是 Minitab 导出。解释层不得写成「寿命服从三参数 Weibull」。

两参数对数正态 `ln(T)~N(μ,σ)` 的右删失对数似然为

```text
ℓ = Σ_δ=1 [−ln t − ln σ − ½ ln(2π) − (ln t − μ)²/(2σ²)]
  + Σ_δ=0 ln(1 − Φ((ln t − μ)/σ))
t_p = exp(μ + σ Φ⁻¹(p))
```

失效密度中的 −ln t 将似然还原到寿命单位，删失概率无需此项。无删失时尺度为对数时间的总体标准差。
对二参数 Weibull 和对数正态，少于两条失效或失效时间全相同且无更晚删失时不报告拟合。
三参数对数正态用剖面似然估计阈值 λ，
`t_p = λ + exp(μ + σ Φ⁻¹(p))`，AIC 的 k=3，菜单 `model=lognormal3`；似然无界时
`lognormal3_likelihood_unbounded`。默认 `lognormal` 仍为二参数。两参数指数
`R(t)=exp(-(t-λ)/θ)`，`t_p=λ-θ ln(1-p)`，菜单 `model=exponential2`；无界时
`exponential2_likelihood_unbounded`。默认 `exponential` 仍为一参数。分布比较表输出
Weibull、指数与对数正态的 AIC/BIC，不把阈值模型混进 AIC。数值是公式参考，不是 Minitab 导出。
解释层不得写成「寿命服从该分布」。

## 二元 Logistic 拟合优度

Hosmer–Lemeshow：按拟合概率排序分约 10 组等计数，χ² = Σ(O−E)²/[n_k π̄_k(1−π̄_k)]，DF = g−2。
n&lt;20、未收敛、完全分离、有效组&lt;6 或组方差过小 → `not_computed`。
影响点：杠杆 h_ii &gt; 2(p+1)/n。解释只能写「在 α 下拒绝/未拒绝拟合不足」，未拒绝 ≠ 模型已充分。

## 个体分布识别

Anderson-Darling 公共核 A² = −n − (1/n)Σ[(2i−1)ln Z_(i)+(2n+1−2i)ln(1−Z_(i))]。
本轮四族二参数：Normal（Stephens p）、Lognormal（ln(x) 复用正态 p）、Weibull/Exponential（A² 排序，p 可为 not_computed）。
数据含非正值时后三族 not_computed。排序最优 ≠ 已证明服从该分布；不自动改写 `capability_method`。

## 组间/组内过程能力

σ_within = R̄/d2(n)；σ_X̄ = MR̄(子组均值)/d2(2)；σ²_B = max(0, σ²_X̄ − σ²_within/n)；σ_BW = sqrt(σ²_B + σ²_within)。
Cp/Cpk 用 σ_BW；Pp/Ppk 用样本标准差。需要子组标识列；σ²_B 截断为 0 时诊断 `between_variance_truncated`。
formula_reference，非 Minitab golden。

## t 检验功效与样本量

单样本 t 检验的非中心参数为 `δ = |μ1-μ0|/(σ/√n)`；双样本等方差设计使用
`δ = |μ1-μ2|/(σ√(1/n1+1/n2))`。给定显著性水平 `α` 和效应量后，使用
非中心 t 分布计算功效；样本量取满足目标功效的最小整数。标准差、效应量和
目标功效必须为正且目标功效小于 1。

One-Way ANOVA 使用非中心 F 分布，`df1=k-1`、`df2=N-k`，非中心参数
`λ=N f²`，其中 `f` 为 Cohen 方差效应量；功效为超过临界值
`F_(1-α;df1,df2)` 的非中心 F 尾概率。单比例和双比例分别使用原假设方差
与备择方差计算标准误，明确单侧/双侧方向以及 pooled/unpooled 选项；样本量
通过逐个整数搜索返回达到 Target Power 的最小样本量，并同时回显 Actual Power。
服务层输出「功效与样本量」表与功效曲线，并填充 `PowerFacts`。解释只陈述假设功效与实际功效，不写样本量足够。

## 卡方拟合优度

Pearson `χ²=Σ(O−E)²/E`，`E_i=p_i N`，`DF=k−1`。默认等比例。类别按首次出现顺序。
命令 `chi_square_gof` 与列联表独立性检验分离。

## G 图与 T 图

G 图：输入为非负数值间隔，`p̂=1/(x̄+1)`，控制限为几何分布分位减 1。T 图：间隔全为正时 Weibull MLE；含 0 间隔则排除后 log-log 回归并诊断 `zero_interval_regression_used`。默认仅 Test 1。不解析事件日期。
