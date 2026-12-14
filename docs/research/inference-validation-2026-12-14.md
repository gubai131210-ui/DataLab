# 公开数据与开源统计软件核对记录

2026-12-14 · DataLab 分析模块 · 比较基线 `bf0ce0b`

## 读数前先看范围

在 Windows 的独立目录中分别编译基线和本轮 C++ 源码，向两个版本输入相同的数据。逐行对齐了方法、样例、指标名和参考值。五套脚本一共检查 38,481 个字段，基线有 1,239 项超出要求，本轮全部满足相应比较规则。统计对象包括预测类别、分折编号、诊断、缺失端点和数值。多个单位、置信水平或组号下的同一条观测会重复参与比较。

| 脚本 | 用例 | 比较字段 | 基线不符 | 本轮不符 |
| --- | ---: | ---: | ---: | ---: |
| [推断和寿命](../../scripts/verify_inference_numeric.py) | 272 | 9,400 | 1,175 | 0 |
| [分类和判别](../../scripts/verify_classification_numeric.py) | 81 | 17,815 | 64 | 0 |
| [回归、方差分析、Tukey 和量具](../../scripts/verify_model_numeric.py) | 203 | 6,524 | 0 | 0 |
| [Welch 和多重比较](../../scripts/verify_welch_numeric.py) | 109 | 3,293 | 0 | 0 |
| [过程能力、控制图和描述统计](../../scripts/verify_quality_numeric.py) | 257 | 1,449 | 0 | 0 |

数值脚本调用生产域代码，[Qt 测试](../../tests/reliability_msa_power_test.cpp)另外检查输出表、均值区间图的数据、异常提示和解析解。未用现场数据，未连接 MES。没有执行商业软件，也未验证生产批次上线表现。

## 能改变结论的问题

| 场景 | 基线 | 本轮 | 独立核对 |
| --- | ---: | ---: | ---: |
| 大基准单样本 t 双侧 p | 1 | 0.4950253461 | SciPy 0.4950253461 |
| 六行寿命样例首点 99% 生存率区间 | [0.98627, 0.09029] | [0.09029, 0.98627] | SciPy [0.09029, 0.98627] |
| 六行样例第二组总失效数 | 1 | 2 | 逐行计数 2 |
| cancer 按 sex 分组，K 组接口取两组，Log-rank p | 0 | 0.00131116452036 | SciPy 0.00131116452036 |
| NIST 寿命整体乘 2⁶⁰⁰，Weibull 形状 | 1.660958 | 1.72079726 | SciPy 1.72079730 |
| 两批共同偏移，KNN 和高斯朴素贝叶斯各自正确数 | 4/8 | 8/8 | 按类内分布直接推导 8/8 |

### 均值、方差与输入精度

单样本取 `B = 2^53`，观测为 `B + [0, 2, 4, 6]`，假设均值为 `B + 2`。样本与假设均值之差为 1。保留均值低位后再相减，可避免把差值算成零。另用 `[1, 2, 3]` 和假设均值 10¹⁸ 检查输出。当已知总体标准差为 1，95% Z 均值区间约为 [0.868414, 3.131586]。报告直接用样本均值加减误差界。

对照 [SciPy 独立样本 t](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.ttest_ind.html) 和 [配对 t](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.ttest_rel.html)，覆盖 95% 和 99% 置信水平及三种备择方向。极端量级参照在常规单位下算出后再按量纲换算。单侧无穷端在域层用空值、在报告中用无穷符号表示。零标准误不输出 t 的 p 值。

单因素方差分析核对 [SiRstv](https://www.itl.nist.gov/div898/strd/anova/SiRstv.html)、AtmWtAg、SmLs01 至 SmLs09 和 [PlantGrowth](https://stat.ethz.ch/R-manual/R-devel/library/datasets/html/PlantGrowth.html)。11 份 NIST 数据各跑两遍。

- 认证路径在读入时用十进制数减去共同基准，再转成双精度。组间、组内平方和与 F 值使用原文件中的认证值。
- 原始路径把各观测直接转成双精度。参考程序对相同浮点输入做平移后调用 SciPy。两条路径的 p 值和以中位数为中心的 Levene 检验均独立核对。

[SmLs09](https://www.itl.nist.gov/div898/strd/anova/SmLs09.html) 的认证路径得到 F = 2001。原始路径中 DataLab 为 2001.1349262209505，SciPy 为 2001.1349262209603。导入后无法恢复已经舍掉的小数位。程序在输入分辨率可能干扰组内波动时给出提示，保留原始计算结果。

### 右删失寿命

按 [NIST 寿命示例](https://www.itl.nist.gov/div898/handbook/apr/section4/apr413.htm) 输入 10 次失效和 10 条 500 小时右删失记录。分配的交替组号仅用于构造 Log-rank 样例。

| 指标 | DataLab | SciPy | NIST 页面 |
| --- | ---: | ---: | ---: |
| Weibull 形状 | 1.720797261 | 1.720797295 | 1.7208 |
| Weibull 尺度，小时 | 606.527558 | 606.527546 | 606.5280 |
| Weibull 对数似然 | −75.13461816 | −75.13461816 | −75.135 |
| Weibull AIC | 154.26923633 | 154.26923633 | 154.27 |
| 对数正态 AIC | 154.39254156 | 154.39254156 | 154.39 |

拟合使用相对最大时间的对数，保留失效时间非常接近时的差异。对数正态密度换算回原时间单位时，每个失效项都要减去该时间的自然对数。删失项只使用生存概率。若所有失效时刻相同且没有更晚删失，拒绝报告不可识别的有限参数。

六行样例的时间为 `[1,2,3,4,5,6]`，事件为 `[1,1,0,1,1,1]`，组号为 `[0,0,1,1,0,1]`。按 [SciPy ecdf](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.ecdf.html) 的 log-log 区间和 [logrank](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.logrank.html) 核对。生存率等于 0 或 1 时变换无定义，SciPy 会警告。这些点另按本项目约定核对上下界均等于端点。

[lung 数据的 cancer 副本](https://vincentarelbundock.github.io/Rdatasets/doc/survival/lung.html) 将 status 为 2 的行标为失效，[veteran](https://vincentarelbundock.github.io/Rdatasets/doc/survival/veteran.html) 使用 1。该映射只在公开样例适配层执行。多组比较使用 [lifelines 多组 Log-rank](https://lifelines.readthedocs.io/en/latest/lifelines.statistics.html#lifelines.statistics.multivariate_logrank_test)，分别枚举三组的 6 种和四组的 24 种编号。54 次排列来自下列三个样例。

| 样例 | 行数 | 自由度 | DataLab 与 lifelines 的 χ²，保留 9 位小数 | p |
| --- | ---: | ---: | ---: | ---: |
| 三组依次失效，组内各两行同一时刻失效 | 6 | 2 | 6.666666667 | 0.03567399335 |
| veteran 按 celltype 分组 | 137 | 3 | 25.403700346 | 0.00001271245939 |
| cancer 按 ph.ecog 分组，跳过 1 条分组缺失 | 227 | 3 | 21.962131682 | 0.00006642535356 |

### 分类准确率与批次漂移

按 DataLab 的分折编号，逐折调用 scikit-learn，标准化参数只用训练折估计。表中为所有留出预测汇总后的结果。极端共同偏移样例有单独的解析依据。第二个特征在两类中的条件分布完全一致，同一距离层也同时包含两个类别，因此用第一特征构造参考预测，另交换特征顺序复核。

| 数据 | 行数和分折方法 | KNN | 高斯朴素贝叶斯 |
| --- | --- | ---: | ---: |
| [项目示例](../../samples/statistical_inference/classification_batches.csv) | 100 行，按批次五折 | 89.00% | 86.00% |
| [Iris](https://scikit-learn.org/stable/modules/generated/sklearn.datasets.load_iris.html) | 150 行，分层五折 | 96.00% | 95.33% |
| [Wine](https://scikit-learn.org/stable/modules/generated/sklearn.datasets.load_wine.html) | 178 行，分层五折 | 94.94% | 96.63% |
| 模拟批次漂移 | 180 行，每次留出一个完整批次，共 12 折 | 60.56% | 61.67% |

LDA 比较训练集预测与类别均值，单独解释。用 [scikit-learn LDA](https://scikit-learn.org/stable/modules/generated/sklearn.discriminant_analysis.LinearDiscriminantAnalysis.html) 默认 SVD 做初检时，1.7.2 的 15,293 个字段全部一致，1.10.0 有 18 个字段差异。已核对两个版本安装包内的协方差分母。DataLab 方法规定合并类内散布除以 N−C，N 为总行数，C 为类别数。基准脚本显式使用 LSQR 和同分母协方差估计器，两个版本分别核对 17,815 个字段，均通过。汇总只计一次。原始默认设置的差异不计入修复数量。

## Qt 集成检查

在独立目录以 Qt 6.11.1、Ninja 和 MinGW 配置 `DATALAB_ANALYTICS_ONLY=ON`，使用 Debug 构建和 `-O0 -g0`。九个程序的 Qt Test 日志合计 237 项通过，扣除 18 个初始化与清理项后有 219 条测试记录，未失败或跳过。覆盖质量统计、回归输出、非正态能力、分类、可靠性、双因素方差分析和控制图判异。只构建指定目标，未做完整桌面程序的人工操作验收。

可在上述配置的构建目录上按相同范围执行。以下 `$build` 指向已配置的目录。

```powershell
$targets = 'quality_statistics_test regression_output_test nonnormal_capability_phase6_test algorithm_wave5_track_test p3_batch3_ordinal_lda_ccf_correlogram_test reliability_msa_power_test reliability_phase5_test two_factor_anova_output_test special_cause_rule_test'.Split(' ')
cmake --build $build --parallel 3 --target @targets
if ($LASTEXITCODE) { throw "Build failed" }
$env:QT_QPA_PLATFORM = 'offscreen'
$pattern = '^(' + ($targets -join '|') + ')$'
ctest --test-dir $build --output-on-failure -j 2 -R $pattern
```

## 复现

本轮在 Python 3.13.11、NumPy 2.5.2、SciPy 1.18.1、scikit-learn 1.10.0、lifelines 0.30.3 和 MinGW GCC 13.1 下运行。使用能调用 `g++` 的 PowerShell，进入仓库根目录，在独立 Python 环境中安装依赖。

```powershell
python -m pip install numpy==2.5.2 scipy==1.18.1 scikit-learn==1.10.0 lifelines==0.30.3
$check = 'D:/DataLabNumericCheck'
New-Item -ItemType Directory -Force -Path $check | Out-Null
python scripts/verify_inference_numeric.py --temp-root $check --data-dir "$check/data" --download --lifelines --csv "$check/inference.csv"
if ($LASTEXITCODE) { throw "Inference comparison failed" }
foreach ($suite in 'classification','model','welch','quality') {
    python "scripts/verify_$($suite)_numeric.py" --temp-root $check --csv "$check/$suite.csv"
    if ($LASTEXITCODE) { throw "Comparison failed for $suite" }
}
```

首次加 `--download` 下载 14 个公开文件。脚本逐一校验 SHA-256，缓存齐全后可去掉该选项离线运行。去掉 `--lifelines` 后保留 218 个用例和 9,238 项核对。Windows 的编译临时目录使用纯英文路径。对比不同版本时保留同一份脚本、测试适配器和输入文件，仅替换生产源码。

推断套件通常使用相对误差 2×10⁻⁹、绝对误差 2×10⁻¹²。时间与计数等字段要求精确匹配。差值、标准误和区间等有量纲字段禁用固定绝对容差。迭代估计的寿命参数相对容差为 10⁻⁶。非常小的 p 值通过绝对误差检查时，不能据此推断其相对精度。其他四套的逐字段判据见各脚本。
