# DataLab · 制造业质量分析工作站

[![Windows 构建、测试与打包](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml)

DataLab 是面向制造业质量工程师的 Windows 桌面软件。导入尺寸、缺陷或量具记录后，可以在同一个项目里检查测量系统、追踪过程波动、评估规格符合性，并把图表和分析依据整理成中文或英文 PDF。

[快速上手](#快速上手) · [界面截图](#界面截图) · [按问题选方法](#按问题选方法) · [数据与验证](#数据与验证) · [样例库](samples/README.md) · [开发与构建](#开发与构建)

![活塞环直径样例的直方图，规格下限 73.95，目标 74.00，上限 74.05，Pp 约 1.6342，Ppk 约 1.5957](docs/images/piston-ring.svg)

*数据示例图，按仓库中的 [125 条活塞环直径记录](samples/capability/PistonRingDiameter.csv)绘制。直方图组距为 0.005，右侧指标取自[公式参考值](tests/fixtures/minitab/expected/capability_ref_golden.tsv)。*

## 快速上手

拿到 Windows 便携包后，完整解压到新目录并运行 `DataLab.exe`。桌面分析无需安装 Python。试用和授权状态可在 **帮助 → 使用权限** 查看。

初次使用可从 **帮助 → 学习中心** 将演示数据导入新工作表，或跟着[第一次使用指南](samples/本批使用说明.md)，用 6 行汇总数据分析 480 次缺陷。已有测量数据的读者可直接[按工程问题选择样例](samples/README.md)。

### 用一列直径数据完成过程能力分析

1. **导入测量值。** 下载 [PistonRingDiameter.csv](samples/capability/PistonRingDiameter.csv) 的原始文件，在 **数据 → 导入数据** 中打开。保留原始行序，每连续 5 行为一个子组，共 25 组。
2. **查看过程波动。** 打开 **控制图 → 计量图 → Xbar-R 控制图**。变量选 `Diameter`，子组大小填 `5`，子组列留空。先看 R 图中的组内波动，再看均值图是否出现异常信号。
3. **核对分布。** 在 **统计 → 基础统计 → 正态性检验** 中选择同一列，结合概率图判断正态模型是否合适。若过程有异常信号，先排查原因再解释能力指数。
4. **输入规格。** 打开 **质量工具 → 过程能力 → 正态过程能力**，变量仍选 `Diameter`，子组大小填 `5`。下限 `LSL = 73.95`，上限 `USL = 74.05`，目标 `Target = 74.00`，变换选“正态”。
5. **核对结果。** 对完整样例，参考均值为 **74.001176**，总体能力指数 **Pp ≈ 1.6342，Ppk ≈ 1.5957**。均值略偏向规格上限，因此考虑偏移的 Ppk 略低于 Pp。

> **比较 Cp、Cpk 时，先核对组内标准差的估计方法。** 本例的[参考文件](tests/fixtures/minitab/expected/capability_ref_golden.tsv)使用平均极差法 `R̄/d₂`，当前应用对多件子组默认使用合并标准差。两种方法会影响 Cp、Cpk。上面的 Pp、Ppk 使用全部观测的样本标准差，便于逐项核对。

### 保存项目与交付报告

- **保留分析现场**　通过 **文件 → 保存项目** 将工作表、清洗记录和结果页保存到 SQLite 格式的 `.dlab` 项目。后续可通过 **文件 → 打开项目** 继续分析。
- **导出报告**　选择 **文件 → 导出 PDF**，选定语言和模板后预览。客户版聚焦结论与主图，工程师版保留参数、统计表和异常行，审计版补充输入快照、过滤条件和来源信息。导出时一并生成 `.audit.json` 和 `.manifest.json`，便于复核。

## 界面截图

在 **帮助 → 算法、公式与参考资料** 中搜索方法名，可以查看所需数据、缺失值处理、公式与来源。下方为应用内帮助页截图，点击可查看原图。不同版本收录的条目数可能不同。

| Xbar-R 控制图 | 正态过程能力 |
| --- | --- |
| [![Xbar-R 帮助页，显示均值图与极差图的控制限公式和判异规则](docs/images/help-xbar-r.png)](docs/images/help-xbar-r.png) | [![正态过程能力帮助页，显示组内和总体能力指数的公式、适用条件及置信区间](docs/images/help-capability.png)](docs/images/help-capability.png) |
| 过程波动有多大？查看控制限如何从各子组的极差估计。 | 过程离规格边界有多远？对照组内与总体波动的计算方式。 |

### 直接编辑结果图

双击图形进入编辑。双击坐标轴改标题和范围，选数据点或曲线改样式。面板跟随选择切换，窄窗口时移到图下方。撤销、重做和还原本次修改都在面板里。点击 **完成** 收起面板，保存项目后可保留修改。

| 修改标题和外观 | 检查、调整坐标范围 |
| --- | --- |
| [![散点图和图形编辑面板](docs/images/chart-quick-edit.png)](docs/images/chart-quick-edit.png) | [![用实际坐标范围作为手动修改的起点](docs/images/chart-axes.png)](docs/images/chart-axes.png) |

同一批报告需要统一风格时，先点 **复制样式**，再到目标图点 **套用样式**。不会把原图的标题、数值范围、数据或控制限带到另一张图。截图使用合成测量值。[编辑示例和设计依据](docs/research/editor-and-tuning-2026-12-15.md)

## 按问题选方法

| 工程问题 | 可用方法 | 跟着样例做 |
| --- | --- | --- |
| 换一位检验员，读数还一致吗？ | 交叉与嵌套量具 R&R、属性一致性分析 | [测量系统分析](samples/measurement_system/README.md) |
| 生产过程是否发生漂移？ | I-MR、Xbar-R/S、EWMA、CUSUM、P/NP/C/U 图 | [分组测量](samples/control_charts/variables_subgroups/README.md) · [小幅漂移](samples/control_charts/time_weighted/README.md) |
| 哪类缺陷最值得优先改善？ | Pareto 图、缺陷频数与累计占比 | [缺陷分类](samples/capability/pareto/README.md) |
| 哪些工艺参数影响尺寸？ | 假设检验、方差分析、回归诊断、试验设计 | [回归诊断](samples/regression_diagnostics/README.md) · [试验设计](samples/doe_response/README.md) |
| 有些零件还没失效，怎样分析寿命？ | Kaplan–Meier 生存分析、Weibull 与对数正态拟合 | [含删失记录的寿命数据](samples/reliability/README.md) |
| 新配方的强度能预测多准？ | 岭回归、Lasso、弹性网络、按批次验证 | [正则化回归实测](#正则化回归与公开数据对照) |
| 新批次中哪些样本容易误判？ | 线性判别、K 近邻、高斯朴素贝叶斯、按批次交叉验证 | [分类数据](samples/statistical_inference/classification_batches.csv) · [验证记录](docs/research/classification-validation-2026-12-12.md) |

### 升温能提高强度吗？

在这组[模拟试验](samples/doe_response/temperature_pressure.csv)中，升温后平均强度增加了 4。按压力拆开看，低压组增加 12，高压组反而减少 4。看懂这种交互作用，就能解释为什么同一个工艺调整在不同条件下会产生相反的结果。

![模拟试验的交互作用图，压力 20 时强度由 40 增至 52，压力 40 时由 50 降至 46](docs/images/doe-interaction.svg)

[跟着 12 条模拟记录做 DOE 响应分析，核对主效应和交互效应](samples/doe_response/README.md)

### 总体准确率 89%，漏掉了多少高电阻件？

1. 导入 [10 批模拟测量记录](samples/statistical_inference/classification_batches.csv)，打开 **统计 → 多变量 → 线性判别与分类验证**，把分析方法改为 **交叉验证 · K 近邻**。
2. 类别响应选 `Outcome`，数值预测变量选 `Thickness`、`Resistance`、`Temperature`，批次选 `Batch`。保留 5 折和 K = 5，让同一批次的样本一起进入验证集。
3. 对照[样例结果](docs/research/classification-validation-2026-12-12.md)，100 件中有 89 件预测正确，10 件高电阻样本中只识别出 6 件。混淆矩阵的 `HighR` 行、`OK` 列显示 **4 件漏判**。在 **误判记录** 中可以查到对应批次和原表行号。

### 新配方的强度能预测多准？

在 **统计 → 回归 → 正则化回归** 选择响应列、预测列和可选的批次列。重复试验同一配方时，把配方编号设为批次，确保同一配方的记录一起留出。先看**折外验证**误差，再查看误差最大的 50 条记录，选中记录可回查原始行。

**参数选择** 默认使用固定参数。已确定方法时选 **单一模型 · 自动调参**，希望同时评估岭回归、Lasso 和弹性网络时选 **三模型对比 · 自动调参**。内层选参数，外层评价选参流程。结果页列出各方法在相同留出行上的误差，以及每折和全量重训的选择。最终导出的模型由全量数据重新选定。

[分组调参对照和双语报告](docs/research/editor-and-tuning-2026-12-15.md)覆盖两份 UCI 数据的 3,968 项数值检查和 10 万行重复测试。在两份数据上，三模型自动选择的折外 RMSE 都略高于仅调弹性网络的结果。建议结合独立新批次判断是否适合部署。

| 选择模型和批次 | 检查各行的折外预测 |
| --- | --- |
| [![正则化回归设置，选择弹性网络、配方列和五折验证](docs/images/regularized-setup.png)](docs/images/regularized-setup.png) | [![混凝土抗压强度实测与折外预测的散点图，虚线表示两者相等](docs/images/regularized-predictions.png)](docs/images/regularized-predictions.png) |

两图来自公开混凝土数据的 Qt 离屏实测。右图每个点对应一条未参与该折训练的记录，虚线上方表示预测偏高，下方表示预测偏低。点击截图可查看原图。

### 怎样在下一批工件上复用模型？

1. 在正则化回归结果页点击 **导出模型**，保存 JSON。保存项目也会保留对应结果页的模型。
2. 打开目标工作表，选择 **统计 → 回归 → 使用回归模型批量预测**。同一项目切换已有工作表时，可直接选结果页中的模型。**重新导入文件会清空结果页**，请先导出 JSON，导入新表后再点 **从文件打开**。新表只需提供原来的预测变量，无需实测响应和批次编号。
3. 逐列核对单位和含义。唯一同名列会自动匹配，重名和缺失的列可双击手动指定。点击 **批量预测**，再用 **导出全部 CSV** 保存工作表位置、行号、预测值和状态。排除、缺失或无效的行会保留行号，预测值留空。如果整表都没有有效预测，可点 **导出状态 CSV** 排查原因。

导出时使用全部有效训练行拟合的参数。它和上图的折外预测用途不同。评估未来批次的效果，请保留独立的新批次，等取得实测值后再核对误差。[模型复用示例与验收步骤](docs/research/regularized-regression-2026-12-15.md#模型复用与批量预测)

## 数据与验证

- **导入格式**　支持 CSV、TXT 和 XLSX。旧版 `.xls` 请先另存为 `.xlsx`。工作表中的“隐藏”只影响显示，“排除”会让该行退出分析。复核样本数时请同时检查缺失值和排除标记。
- **方法依据**　[统计方法说明](docs/statistical-methodology.md)记录计算口径与适用条件。[质量分析数值对照](docs/research/quality-numeric-checks-2026-12-12.md)和[模型数值对照](docs/research/model-numeric-checks-2026-12-12.md)列出了具体样例、参考来源和误差。
- **部署范围**　[Windows 自动化流程](.github/workflows/build.yml)覆盖独立分析版构建、分层检查、测试和便携包生成。批量部署前还需按[发布验收清单](docs/release-readiness-2026-12-12.md)和[试用方案](docs/pilot-acceptance.md)核对目标电脑、真实批次及长时间运行表现。

### Windows 完整验证

2026 年 12 月 15 日，GitHub Actions 在 Windows Server 2022 上构建独立分析版。表中每个链接都指向对应提交的运行记录。后续提交可查看[主分支自动检查](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml?query=branch%3Amaster)。

| 程序版本 | Release 构建与分层检查 | CTest 目标 | 便携包验证 |
| --- | --- | --- | --- |
| [386a2ec · 模型复用与修复后](https://github.com/gubai131210-ui/DataLab/actions/runs/49420337187) | 通过 | **118 / 118 通过**，0 失败，0 跳过 | 通过 |
| [1ebf666 · 加入正则化回归时](https://github.com/gubai131210-ui/DataLab/actions/runs/49344155812) | 通过 | 116 / 118 通过，2 失败，0 跳过 | 跳过 |

原先失败的两项已通过。学习中心补齐了正则化回归练习，186 个教程标识与分析命令及帮助条目的并集一致。英文报告补译了非正态能力指数的置信区间说明，保留原有的双语检查。

[模型复用测试](tests/regularized_regression_test.cpp)覆盖三种回归方法的全量拟合、结果页序列化、独立 JSON 读写、预测列换序、重名列、缺失和排除行、CSV 行号、数值边界及取消后重新预测。下文的 41 项桌面专项、数值对照和长时间运行记录来自更早的独立验证。

<details>
<summary>展开 2026 年 12 月各轮验证结果，包括控制图、过程能力、回归、分类和寿命分析</summary>

下表按验证日期列出当时的结果。同一批样例会在后续复测中再次出现，**各轮和各脚本的计数不能直接相加**。一个字段可能是一个系数、一条预测、一项区间端点或一个应出现的异常提示。

| 日期 | 方法与原始记录 | 验证范围和结果 |
| --- | --- | --- |
| 12 月 12 日 | [过程能力、控制图和描述统计](docs/research/quality-numeric-checks-2026-12-12.md) | 257 组，提交版 **1,449 / 1,449** 项符合预期。覆盖 I-MR、X̄-S、分阶段、历史参数、组内和组间变差、能力指数及区间。大基数样例的 Cpk 从 0.6667 修正为 0.8333 |
| 12 月 12 日 | [方差分析、交叉 GR&R 与回归](docs/research/model-numeric-checks-2026-12-12.md) | 161 组，**4,519 / 4,519** 项符合预期。覆盖极端单位、奇异设计、不可估计的误差及 F 分布右尾 |
| 12 月 12 日 | [Welch 与 Games–Howell](docs/research/welch-numeric-checks-2026-12-12.md) | 109 组，**3,293 / 3,293** 项通过。核对不等方差下的总体检验、成对差值、调整后的 p 值和区间 |
| 12 月 12 日 | [判别分析与分类验证](docs/research/classification-validation-2026-12-12.md) | 75 组，**15,293 / 15,293** 项通过。K 近邻与高斯朴素贝叶斯分层五折准确率在 Iris 上为 96.00% 和 95.33%，在 Wine 上为 94.94% 和 96.63% |
| 12 月 14 日 | [推断、寿命和五套脚本复核](docs/research/inference-validation-2026-12-14.md) | 基线有 1,239 项不符，修正后 **38,481 / 38,481** 项符合预期。其中推断和寿命 9,400 项、分类 17,815 项、回归与方差分析等 6,524 项、Welch 3,293 项、质量统计 1,449 项。另有 9 个 Qt 测试程序共 237 项通过，覆盖控制图判异等场景 |
| 12 月 14 日 | [多元回归、共线性与分类泛化](docs/research/regression-generalization-2026-12-14.md) | **95,555 / 95,555** 项通过，含回归 10,127 项、80 位精度复核 4 项、分类 85,424 项。另有 8 个专项 CTest 目标通过，QtTest 共 182 项通过 |

**两项值得单独看的结果**

- 在 NIST Longley 数据上，回归 R² 达到 0.995479，标准化条件数约为 110.54，最大 VIF 约为 1,788.51。整体拟合度很高时，单个系数仍可能对输入变化敏感。
- UCI HAR 的 30 名受试者共 10,299 行数据。嵌套验证自动选 K 时，混合受试者按行分层的准确率为 87.75%，按受试者整体留出为 81.94%。评估新零件或新批次时，建议让同一来源的重复测量整组留出。

线性判别在 scikit-learn 1.10.0 默认 SVD 设置下曾有 18 项差异。明确统一类内协方差的分母为样本数减类别数后，1.7.2 和 1.10.0 分别通过 17,815 项对照。详见[版本和统计口径](docs/research/inference-validation-2026-12-14.md)。

</details>

### 正则化回归与公开数据对照

2026 年 12 月 15 日，在 Windows 11 独立分析版上验证[岭回归、Lasso 和弹性网络](docs/research/regularized-regression-2026-12-15.md)。下表是**五折合并的均方根误差（RMSE）**，越小越好。固定 λ = 0.1，弹性网络 L1 占比为 0.5。每折只使用训练数据标准化，DataLab 与 scikit-learn 对照时使用相同的验证行。

| 数据与分折方式 | 岭回归 | Lasso | 弹性网络 |
| --- | ---: | ---: | ---: |
| [UCI 混凝土抗压强度](https://archive.ics.uci.edu/dataset/165/concrete+compressive+strength) · 1,030 行、428 种配方 · DataLab 分组 | 10.695605 | 10.481396 | 10.596706 |
| 同一混凝土数据 · scikit-learn GroupKFold 分组 | 10.782945 | 10.592583 | 10.701897 |
| [UCI 建筑能效](https://archive.ics.uci.edu/dataset/242/energy+efficiency) · 768 行、12 组建筑几何特征 · 两种分组结果相同 | 4.201548 | 4.198132 | 4.167019 |

分组变化会改变预测难度。表中的 RMSE 反映模型预测误差，下表的逐行差值反映两套软件在相同条件下的计算一致性。按这些结果选模型后，仍需另用独立批次验证。

| 检查内容 | 实测结果 |
| --- | --- |
| [数值对照](scripts/verify_regularized_numeric.py) | 12 组公开数据实验和 60 组模拟实验，共 **54,104 项通过**，含逐行预测、系数、截距、分折指标和独立方程解。允许误差为 `1e-8 + 1e-8 × 参考值绝对值` |
| 与 scikit-learn 逐行核对 | 公开数据预测最大绝对差 ≤ **5.01×10⁻¹²**，全部样例 ≤ 5.61×10⁻¹⁰ |
| 项目保存与恢复 | 2 个项目、6 个结果页，保存前、重开后及按恢复配置复算的 **5,394 个预测值逐项一致** |
| 结果回查 | 误差表排序后逐条选中，**300/300** 次回传正确工作表行 |
| [数值与交互边界](tests/regularized_regression_test.cpp) | 42 行 × 10,000 列解析校验通过，另覆盖重复列、常数列、微小残差、批次隔离、无效输入及取消请求 |
| 桌面回归 | **41/41** 个选定 CTest 目标通过，其中 40 份 QtTest 日志共 573 项通过，含初始化和清理，0 失败、0 跳过。另一个目标运行桌面验收流程 |

完整测试的范围和修复前后结果见 [Windows 完整验证](#windows-完整验证)。

### 大数据与连续运行

[算法压力测试](tests/numeric/regularized_stress.cpp)使用 8 个预测变量，每 10 行为一批。单轮计时包括分折、五折验证和全量重拟合，文件读写与界面绘制另计。三种方法交替运行，126 轮均通过，同一方法的系数、逐行预测及 RMSE 均可精确复现。

| 每轮行数 | 三种方法合计轮数 | 岭回归中位数 | Lasso 中位数 | 弹性网络中位数 | 轮末私有内存最高采样值 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 100,000 | 120 | 291.85 ms | 282.57 ms | 287.06 ms | 19.39 MiB |
| 1,000,000 | 6 | 2.359 s | 2.675 s | 2.808 s | 168.20 MiB |

以上为本机 `-O2` 计算程序实测，百万行每种方法重复两次。十万行首尾各 24 轮私有内存中位数为 19.38 和 19.29 MiB。[复现命令和环境](docs/research/regularized-regression-2026-12-15.md#复现)列在验证记录中。

**桌面工作流**在加入正则化回归之前单独验证，使用 Qt 6.11.1、MinGW GCC 13.1、Debug 配置和离屏平台，覆盖导入、分析、项目保存与重开、工作表、图表和 PDF 导出。

| 桌面实测 | 结果 |
| --- | --- |
| 10 万、50 万、100 万行各运行完整一轮 | 分别用时 3.874、25.723、47.831 秒，峰值工作集分别为 118.4、410.1、773.9 MiB |
| 每轮 1,000 行，连续切换项目 | 服务流程和桌面组件流程各 1,000 轮，分别用时 90.527 和 188.642 秒 |
| 同一进程连续 **8 小时** | 28,800.034 秒完成 **96 轮 × 10 万行**，每轮 9 个阶段记录齐全，退出码 0，峰值工作集 124.59 MiB，轮末句柄数 252 至 270 |

> **仍需跟踪内存变化。** 8 小时测试中，首尾各 19 轮的私有内存中位数从 26.04 MiB 升至 72.50 MiB，桌面会话销毁后降至 14.90 MiB。暂时无法排除泄漏。该次长测未覆盖新增正则化模型，批量部署前仍需在目标电脑和实际生产数据上验收。

<details>
<summary>查看工作表、图表和上轮算法的对照结果</summary>

| 同机操作 | 优化前 | 优化后 |
| --- | ---: | ---: |
| 2 万行、2 列无匹配筛选 | 58.071 ms | 16.736 ms |
| 2 万行按数值排序 | 307.929 ms | 40.082 ms |
| 4 万个单元格映射并去重源行号 | 1,620.505 ms | 13.818 ms |
| 50 万点折线按视窗采样 | 73.297 ms | 65.029 ms |

交互计时不含点击、重绘或剪贴板传输。12,000 组折线采样的原始索引序列与基线完全一致。桌面交互专项 27 个 CTest 目标通过，其中 26 个 QtTest 程序共 330 项通过。各阶段 QtTest 计数均含初始化和清理。

[多元回归与嵌套分类的独立压力测试](docs/research/regression-generalization-2026-12-14.md)还记录了以下结果。

| 场景 | 实测结果 |
| --- | --- |
| 131,072 行 × 8 列多元回归 | 三次中位数从 3,633.36 ms 降至 173.83 ms，峰值工作集从 101.1 降至 45.5 MiB |
| 1,048,576 行 × 12 列多元回归 | 拟合 2.41 秒，峰值工作集 382.1 MiB |
| 65,536 行 × 4 列嵌套分类 | 7.83 秒，峰值工作集 27.7 MiB |
| 20 分钟交替运行 | 2,378 轮，7,134 / 7,134 次结果校验通过。原脚本退出时汇总报错，逐行复核 CSV 后重算 |
| 修复汇总脚本后另跑 5 分钟 | 607 轮，1,821 / 1,821 次结果校验通过，自动汇总完成 |

详见[桌面交互、资源曲线与长测记录](docs/research/desktop-workflow-2026-12-14.md)。

</details>

## 开发与构建

DataLab 使用 **C++17、Qt 6 Widgets 和 CMake**。统计计算位于 [domain](src/domain)，[application](src/application) 组织分析与报告，[reporting](src/reporting) 为桌面界面和 PDF 提供共用图表渲染。数据读写和窗口交互分别位于 [infrastructure](src/infrastructure) 与 [ui](src/ui)。详见[分层设计](docs/adr/0002-layer-targets.md)。

<details>
<summary>在 Windows 上构建独立分析版</summary>

工程要求 CMake 3.19+、Qt 6.5+。可在 Qt Creator 中打开 [CMakeLists.txt](CMakeLists.txt)，选择匹配的 MinGW 64 位套件，新建 Release 构建目录并设置 `DATALAB_ANALYTICS_ONLY=ON`。

命令行示例采用与 [CI](.github/workflows/build.yml) 相同的 Qt 6.8.3、MinGW 13.1 64 位和 Ninja。先将 `QT_ROOT_DIR` 指向 Qt 套件目录（包含 `bin` 和 `lib`），并将匹配的 MinGW、CMake、Ninja 加入 `PATH`。在仓库根目录打开 PowerShell。

```powershell
$env:Path = "$env:QT_ROOT_DIR\bin;$env:Path"
cmake -S . -B build/analytics-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DDATALAB_ANALYTICS_ONLY=ON `
  "-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR"
cmake --build build/analytics-release --parallel 2
```

完整测试中的 PDF 检查依赖 `pypdfium2==5.15.2`。默认使用 `python`，也可以用 `DATALAB_TEST_PYTHON` 指定已安装依赖的解释器完整路径。另行运行数值对照脚本时，可按需安装 [requirements.txt](requirements.txt) 中的开发依赖。

```powershell
python -m pip install pypdfium2==5.15.2
ctest --test-dir build/analytics-release --output-on-failure
```

需要便携包时，在同一 Release 目录构建 `package_dist` 目标。生成的 ZIP 和对应的 `.zip.sha256` 位于 `dist/releases/<批次号>/`。

```powershell
cmake --build build/analytics-release --target package_dist
```

</details>
