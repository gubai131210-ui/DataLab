# DataLab数据分析

[![Windows 构建、测试与打包](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml)

**DataLab数据分析** 是面向制造业质量、工艺和研发人员的 Windows 桌面软件。最初我为了公司同事开发了这套工具，让大家可以从MES上直接批量拉取数据，整理测量数据、追查过程异常、验证工艺改进效果，并导出中英文报告。

DataLab 现作为开源项目向公众开放，包含可离线使用的独立分析版和可选的 MES 模块。接入 MES 时需要适配所在工厂的接口并单独配置，仓库不含现场连接参数。欢迎用[示例数据](samples/README.md)体验，也欢迎通过 [Issues](https://github.com/gubai131210-ui/DataLab/issues) 提交建议或附上脱敏后的复现样例。

[项目功能](#项目功能) · [技术框架](#技术框架) · [计算准确性验证](#计算准确性验证) · [内存泄漏与稳定性测试](#内存泄漏与稳定性测试) · [图表参考](#图表参考)

## 项目功能

可以从 CSV、Excel（`.xlsx`）或数据库导入数据，在工作表中排序、筛选、计算新列，标记需要排除的记录。下面是常见的分析场景。

| 想解决的问题 | 可以用哪些功能 | 示例 |
| --- | --- | --- |
| 如何汇总一批工件在多个工站的测量值？ | 在含 MES 的版本打开 **MES 工具**，按 SN 批量或跨站查询，核对过站时间，重试未完成项，将长表或宽表导入工作表或导出 XLSX | [离线验证与容量边界](docs/research/mes-and-worksheet-validation-2026-12-26.md#容量边界) |
| 如何找出测量序列里的孤立尖峰？ | **数据 → 局部异常筛查** 可以标记 Hampel 异常、计算滑动中位数，或将替换结果写入可撤销的新列 | [操作与判定规则](docs/research/mes-and-worksheet-validation-2026-12-26.md#如何使用) |
| 同一件产品，为什么不同人量出来的数值不同？ | 用量具 R&R 分析重复性和再现性，用属性一致性分析检查判定结果 | [测量系统分析](samples/measurement_system/README.md) |
| 生产过程从哪一批开始偏移？ | 用 I-MR、Xbar-R、Xbar-S 等控制图定位异常，用 EWMA、CUSUM 观察小幅持续变化 | [子组控制图](samples/control_charts/variables_subgroups/README.md) · [小幅漂移](samples/control_charts/time_weighted/README.md) |
| 新批次的多项尺寸一起漂移了吗？ | **控制图 → 多元 / 稀有事件 → 历史基准监控 T²** 用已确认稳定的数据建立固定基准，可保存后用于其他批次，逐个定位超限行并查看峰值贡献 | [基准文件与判读](docs/research/monitoring-validation.md#历史基准监控) |
| 换刀后，过程均值从哪一件开始变化？ | **统计 → 时间序列 → 均值变点检测** 以原工作表顺序分段，列出前段末行、新段首行、两段均值和变化量 | [行范围与惩罚选择](docs/research/monitoring-validation.md#均值变点检测) |
| 哪类缺陷最值得优先改善？ | 用柏拉图比较频数和累计占比，用 P、NP、C、U 图跟踪不合格品或缺陷 | [柏拉图](samples/capability/pareto/README.md) · [计数型控制图](samples/control_charts/attribute_charts/README.md) |
| 尺寸能否稳定满足公差要求？ | 比较 Cp、Cpk 和 Pp、Ppk，区分组内波动、总体波动和均值偏移 | [过程能力](samples/capability/README.md) |
| 工艺调整后，强度变化有多大？ | 用假设检验和方差分析比较组间差异，用试验设计（DOE）分析多个因素的交互作用 | [温度与压力试验](samples/doe_response/README.md) |
| 新配方的强度能预测多准？ | 用多元回归和方差膨胀因子（VIF）检查共线性，按批次自动调参并比较岭回归、Lasso 和弹性网络 | [回归诊断](samples/regression_diagnostics/README.md) · [模型对比](docs/research/editor-and-tuning-2026-12-15.md#自动调参与三模型对比) |
| 哪类工件最容易漏判？ | 用线性判别、K 近邻或高斯朴素贝叶斯分类，通过混淆矩阵追查误判 | [高电阻件识别](docs/research/classification-validation-2026-12-12.md) |
| 下一期的需求量会如何变化？ | 用指数平滑或 ARIMA 分析时间序列，查看预测值和区间 | [指数平滑](samples/time_series/README.md) · [ARIMA 预测](samples/time_series/arima/README.md) |
| 寿命试验结束时，还有产品未失效怎么办？ | 保留删失记录，用 Kaplan–Meier 生存曲线或 Weibull 分布分析寿命 | [可靠性分析](samples/reliability/README.md) |

**从分析到交付**

- **编辑图表**　双击图题、坐标轴或数据系列即可修改。支持预览、撤销、重做和跨图复用样式。隐藏控制线不会改变统计判异结果。
- **复用项目和模型**　将工作表、清洗记录和结果页保存为 `.dlab` 项目。正则化回归模型可单独保存为 JSON，载入新批次后导出逐行预测值。
- **生成报告**　通过 **文件 → 导出 PDF** 选择中文或英文。客户版突出结论和主图，工程师版保留参数与统计表，审计版补充数据来源和筛选记录。

### 把分析结果做成公司报告

在 **PDF 版式** 中，把本地图片拖到 **选择页眉 LOGO** 和 **选择页脚图标** 上。填写单位、报告标题、编号和页脚说明，选好强调色后翻页检查。可以将图片放在每一页，也可以只在首页使用。报告超过 8 页时预览前 8 页，导出保留全部页面。

![DataLab 中文 PDF 版式编辑器，左侧设置企业标识，右侧预览轴径过程能力报告](docs/images/pdf-reports/editor-zh.png)

| 想先试什么 | 示例与说明 |
| --- | --- |
| 套用样式 | 下载[通用样式](docs/examples/pdf-reports/DataLab-teal.dlstyle)，在 **载入样式** 中打开，替换示例图片后另存。文件内含图片和填写的文字，分享前请核对编号和保密说明。 |
| 看实际导出效果 | 同一组模拟轴径数据的[客户版](docs/examples/pdf-reports/DataLab-customer-zh-CN.pdf)、[中文工程师版](docs/examples/pdf-reports/DataLab-shaft-zh-CN.pdf)、[英文工程师版](docs/examples/pdf-reports/DataLab-shaft-en-US.pdf) |
| 核对计算和版式 | [直方图改进前后对照、跨页表格与中英文验证](docs/research/pdf-branding-2026-12-26.md) |
| 看监控与变点报告 | [固定基准 T² 报告](docs/examples/monitoring/historical-t2-zh-CN.pdf) · [均值分段报告](docs/examples/monitoring/mean-shift-zh-CN.pdf) · [公开数据复算和英文样本](docs/research/monitoring-validation.md) |
| 了解后续算法方向 | 时间前推验证和预测区间仍在[离线实验阶段](docs/research/monitoring-roadmap-2026-12-26.md)。 |

<details>
<summary>第一次使用 · 用 125 条活塞环直径记录做一次过程能力分析</summary>

1. 运行 `DataLab.exe`，在 **数据 → 导入数据** 中打开 [PistonRingDiameter.csv](samples/capability/PistonRingDiameter.csv)。保留行序，每连续 5 件为一组，共 25 组。
2. 打开 **控制图 → 计量图 → Xbar-R 控制图**，变量选 `Diameter`，子组大小填 `5`。先看极差图，再看均值图。遇到异常信号时先查明原因。
3. 在 **统计 → 基础统计 → 正态性检验** 中结合概率图检查分布。若正态模型合适，打开 **质量工具 → 过程能力 → 正态过程能力**，输入规格下限 `73.95`、目标 `74.00`、上限 `74.05`，子组大小仍为 `5`。
4. 对照[参考值](tests/fixtures/minitab/expected/capability_ref_golden.tsv)核查均值、Pp 和 Ppk。需要了解公式和适用条件时，打开 **帮助 → 算法、公式与参考资料**。

还可以在 **帮助 → 学习中心** 导入演示数据，或跟随[第一次使用指南](samples/本批使用说明.md)分析缺陷记录。

</details>

## 技术框架

桌面端采用 **C++17、Qt 6 Widgets 和 CMake**，运行分析功能无需安装 Python。统计方法可以脱离界面单独验证，屏幕和 PDF 共用图表绘制代码。

| 模块 | 技术与职责 |
| --- | --- |
| [统计计算](src/domain) | 纯 C++ 实现统计、质量工程和机器学习算法，不依赖 Qt |
| [应用服务](src/application) | 组织数据处理、分析任务、模型训练和结果生成 |
| [桌面交互](src/ui) | Qt Widgets 提供工作表、参数对话框和结果页，Qt Concurrent 用于后台任务 |
| [图表绘制](src/reporting) | 用 Qt GUI 和 QPainter 处理图表布局、坐标转换与绘制 |
| [数据与文件](src/infrastructure) | 读写数据文件，通过 Qt SQL 访问数据库，将项目存入 SQLite，生成 PDF 报告 |
| [可选 MES 模块](Mes_For_Q) | Qt Network 管理并发读取，表格按需显示，Qt Concurrent 在后台导入和导出，XLSX 逐行写入 |

[分层设计](docs/adr/0002-layer-targets.md) · [构建配置](CMakeLists.txt) · [Windows 自动构建与测试](.github/workflows/build.yml)

<details>
<summary>在 Windows 上构建、测试和打包独立分析版</summary>

需要 CMake 3.19 及以上和 Qt 6.5 及以上。可在 Qt Creator 中打开 `CMakeLists.txt`，选择匹配的 MinGW 64 位套件，创建 Release 构建目录并设置 `DATALAB_ANALYTICS_ONLY=ON`。

以下 PowerShell 示例采用与自动构建相同的 Qt 6.8.3、MinGW 13.1 和 Ninja。将 `QT_ROOT_DIR` 指向包含 `bin` 和 `lib` 的 Qt 套件目录，将匹配的 MinGW、CMake 和 Ninja 加入 `PATH`，在仓库根目录运行以下命令。

```powershell
$env:Path = "$env:QT_ROOT_DIR\bin;$env:Path"
cmake -S . -B build/analytics-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DDATALAB_ANALYTICS_ONLY=ON `
  "-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR"
cmake --build build/analytics-release --parallel 2
```

PDF 测试使用 `pypdfium2`。需要指定 Python 解释器时，可设置 `DATALAB_TEST_PYTHON`。另行复算参考值时请查看[开发依赖](requirements.txt)和对应实验记录。

```powershell
python -m pip install pypdfium2==5.15.2
ctest --test-dir build/analytics-release --output-on-failure
cmake --build build/analytics-release --target package_dist
```

便携包和校验文件位于 `dist/releases/<批次号>/`。完整解压后运行 `DataLab.exe`，可在 **帮助 → 使用权限** 中查看当前状态。

</details>

含 MES 的构建使用 `DATALAB_ANALYTICS_ONLY=OFF`，可先运行[本机离线测试](docs/research/mes-and-worksheet-validation-2026-12-26.md#复现步骤)。项目级许可证尚未指定。

## 计算准确性验证

验证程序直接调用 DataLab 的 C++ 计算代码，再用相同输入、分组方式和参数与参考结果逐项核对。下表按实验列出已通过的检查。每项对应一个数值、分类结果或诊断字段，同一观测可能参与多项比较，各行覆盖范围有重叠。

| 验证内容与记录 | 对照方法 | 通过项 / 检查项 |
| --- | --- | ---: |
| [历史基准 T² 的逐点超限判定](docs/research/monitoring-validation.md#公开数据对照) | 用 R 的 qcc、NumPy QR 分解和 SciPy 分位数分别复算锅炉温度、红酒理化指标 | 606 / 606 |
| [均值变点的最小代价与分段数](docs/research/monitoring-validation.md#变点检测的交叉验证) | 枚举长度 8 的三值序列、3 种最短段长、4 种惩罚，逐一对照无剪枝整数动态规划 | 78,732 / 78,732 |
| [活塞环内径的变点位置](docs/research/monitoring-validation.md#汽车活塞环内径的变点) | 对 200 次内径测量和 40 个组均值分别改变最短段长和惩罚，和 ruptures、skchange 逐项核对 | 18 / 18 |
| [单点与整批误报、变点的适用范围](docs/research/monitoring-validation.md#单点与整批的误报风险) | 模拟在控批次、相邻读数相关及不同大小的阶跃，独立复算 T² 判定和变点位置 | 80 万个评分、1 万条序列 |
| [工作表公式、滑动中位数与 Hampel 筛查](docs/research/mes-and-worksheet-validation-2026-12-26.md#工作表计算与异常筛查) | 用 Python、SciPy、Decimal 和公开 CO₂ 周数据核对大数抵消、方差、舍入、余数、异常标记及缺测位置 | 210,405 / 210,405 |
| [统计推断、寿命、分类、量具、过程能力与控制图](docs/research/inference-validation-2026-12-14.md) | 用 SciPy 等工具和独立公式复算，覆盖区间端点、缺失值和判定结果 | 38,481 / 38,481 |
| [多元回归、共线性和分组分类](docs/research/regression-generalization-2026-12-14.md) | 对照 NIST 认证值、statsmodels、NumPy 等，核对系数、残差、VIF 和留出预测 | 95,555 / 95,555 |
| [固定参数的岭回归、Lasso 和弹性网络](docs/research/regularized-regression-2026-12-15.md) | 对齐 scikit-learn 的惩罚参数和数据划分，核对系数与逐行预测 | 54,104 / 54,104 |
| [按批次自动调参和三模型对比](docs/research/editor-and-tuning-2026-12-15.md) | 分开选参和评估，逐项核对分折、选定的模型和预测结果 | 3,968 / 3,968 |

**三个可以复核的结果**

- **过程能力**　[活塞环样例](samples/capability/README.md)的均值为 **74.001176**，总体能力指数 **Pp ≈ 1.6342，Ppk ≈ 1.5957**。核对 Cp、Cpk 时还要统一组内标准差的估计方法。本例参考文件使用平均极差法，程序对多件子组默认使用合并标准差。
- **多元回归**　[NIST Longley](https://www.itl.nist.gov/div898/strd/lls/data/Longley.shtml) 的回归截距认证值为 `−3482258.63459582`，DataLab 算得 `−3482258.634595816`。即使 R² 达到 0.995479，最大 VIF 仍达 1788.51，解释单个系数时要考虑共线性。
- **新批次预测**　[分组调参实验](docs/research/editor-and-tuning-2026-12-15.md)使用 UCI 混凝土和建筑能效数据。DataLab 与独立复算的逐行折外预测最大绝对差约为 **3.19 × 10⁻¹¹**。这个差值衡量两套实现的一致性。用混凝土实测强度评估预测误差时，单独调参的弹性网络均方根误差（RMSE）为 **10.4747 MPa**，三模型自动选择为 **10.4814 MPa**。增加候选模型未降低这组数据的预测误差。

[Windows Release 验证记录](https://github.com/gubai131210-ui/DataLab/actions/runs/52081791136)显示，代码版本 `144d0c3` 的 **123 个 CTest 测试目标全部通过**，分层检查和便携包验证通过。两种监控方法覆盖中英文、三种模板、正常和异常输入，共回读 [84 份 PDF、242 页](docs/research/monitoring-validation.md#界面与报告)。

## 内存泄漏与稳定性测试

### 历史基准监控与均值变点

使用 10 万个新点测试 T²，使用 25 万个观测值测试均值变点。两版分别连续运行 100 轮，T² 全选重绘的中位耗时从 702.5 毫秒降至 17 毫秒。改进版进程峰值工作集为 200.40 MiB。短期采样中的内存和句柄数有所增长，仍需长期观察。详见[分项计时、资源采样与报告对照](docs/research/monitoring-validation.md#release-连续运行与图表响应)。

调整 Qt 日志上限后，另一次 [500 轮大表复测](docs/research/monitoring-desktop-144d0c3.json)完整记录了 1,000 次分析，峰值工作集 217.06 MiB。独立复测学习中心两个监控教程时，遗留的临时数据库从 2 份减至 0 份。详见[延长运行、空闲回落与临时文件验证](docs/research/monitoring-validation.md#延长运行和临时文件)。

### MES 批量读取与数据处理

本轮用同一台电脑上的模拟服务对照 GitHub 版本 `46f7a83`，两版交替测试 6 轮。以下为耗时中位数，网络延迟由测试程序设置。

| 任务 | 旧版 → 本轮 | 核对内容 |
| --- | ---: | --- |
| 400 次读取，设置 10 路并发，每次延迟 30 ms | 2.142 → 1.329 秒 | 实际并发峰值从 6 路提高到 10 路 |
| 3,000 行，每个测项重复 4 次，每次延迟 1 ms | 1.795 → 0.461 秒 | 实发请求从 3,000 次降至 750 次，所有结果位置完整 |
| 10 万行导入，过站时间变化 | 765 → 121 毫秒 | 逐行核对 SN、时间、测量值及列类型 |
| 5 万行、8 列 XLSX 导出 | 2.068 → 0.350 秒 | 工作集峰值约 300 → 15.7 MiB，样本文件增大约 33% |

**桌面与容量测试。** 在实际窗口查询并导入 10 万行，另存项目并回读，整表核对通过。独立测试分别完成单批 100 万行直接读取、100 万行跨站读取、100 万行导入和 100 万行 XLSX 导出。连续 3,000 批共发出 60 万次请求，首尾各 600 批的私有内存中位数均为 5,732 KiB，批次结束时的句柄数保持在 244。单批百万行跨站测试曾出现 1.317 秒的定时器回调间隔，需要及时交互时建议分批。

[对照图、逐轮数据和复现步骤](docs/research/mes-and-worksheet-validation-2026-12-26.md)列出了各项的计时范围、并发和容量限制。测试未连接工厂 MES，实际吞吐量和可用并发需在现场验证。另在公开版[学习中心测试](docs/research/mes-and-worksheet-validation-2026-12-26.md#构建和回归)中观察到磁盘上残留临时数据库。

### 桌面分析流程的历史长测

在 Windows 11、Qt 6.11.1 的 Debug 离屏环境中，每轮用 **10 万行合成数据** 执行导入、统计、保存、重开、桌面交互和 PDF 导出等 9 个阶段，约每 5 分钟启动一轮。下表时长包含轮间等待。

| 版本 | 运行时长 | 完整轮次 | 轮末私有内存中位数，首段 → 尾段 | 工作集峰值 |
| --- | --- | ---: | ---: | ---: |
| 基线 `20454c9` | 24 小时，正常结束 | 288 | 66.20 → 73.29 MiB | 131.21 MiB |
| 新版 `70db41c` | 约 22 小时 55 分，主动停止 | 275 | 71.07 → 91.38 MiB | 146.30 MiB |

**两次运行均未观察到崩溃。新版未跑满 24 小时，仍不能排除内存泄漏。** 表格比较首尾各五分之一轮次。新版每轮还用另一份 1,200 行、120 批的数据验证自动调参、三模型比较和图形编辑，两版的工作量不同。

![桌面长测私有内存折线图，基线在后半段约为 73 MiB，新版最后一组约为 93 MiB](docs/images/desktop-private-memory.svg)

*内存趋势折线图 · 每 12 轮取一次中位数，新版最后一组为 11 轮。图中末点和表格尾段的统计窗口不同。*

- **泄漏排查**　另用 1,000 行主表连续运行 1,000 轮，每轮清理后保留 28 个 Qt 控件，关闭会话后归零。控件数量稳定，进程私有内存增长的原因仍需跟踪。详见[句柄、堆内存和长测记录](docs/research/editor-and-tuning-2026-12-15.md#桌面稳定性验证)。
- **大数据重复性**　对 10 万行、8 个预测变量、1 万个批次的数据连续做 3 次三模型对比，完整数值输出的 SHA-256 相同。详见[分组验证记录](docs/research/editor-and-tuning-2026-12-15.md#公开数据独立复算)。

## 图表参考

以下图表来自公开数据或模拟样例。图名下标明了图表来源和读图方法。

### 1. 均值控制图 · 轴径随生产顺序的变化

**程序截图**　蓝点代表每组 5 件的平均轴径，绿线是中心线，红线是上下控制限。图中没有点越过控制限，仍需结合判异规则检查连续变化。判断尺寸是否符合图纸要求还要查看规格限。

![轴径均值控制图与控制线编辑面板，中心线为 10 mm，控制限为 9.98 和 10.02 mm](docs/images/chart-control-lines.png)

### 2. 频数直方图 · 活塞环直径与规格范围

**[样例数据绘图](samples/capability/README.md)**　每根柱子表示落在该直径区间的件数。125 件的平均直径略偏向规格上限，因此考虑了偏移的 Ppk 略低于 Pp。

![活塞环直径频数直方图，组距 0.005，规格下限 73.95，目标 74.00，规格上限 74.05](docs/images/piston-ring.svg)

### 3. 交互作用图 · 不同压力下升温对强度的影响

**[模拟试验数据绘图](samples/doe_response/README.md)**　温度从 180 升到 220 时，压力为 20 的组平均强度从 40 升到 52，压力为 40 的组从 50 降到 46。两条线交叉，说明这组试验中升温的效果随压力而改变。

![温度与压力交互作用图，两个压力组的平均强度随温度变化的方向相反](docs/images/doe-interaction.svg)

### 4. 带参考趋势线的散点图 · 温度与强度

**程序截图**　每个点代表一个样本。36 个模拟样本整体呈上升趋势，同一温度附近的强度也有差异。右侧面板可调整标题、网格和图例，或将样式复用到下一批数据。

![温度与强度散点图，橙色虚线标出参考趋势，右侧为图形编辑面板](docs/images/chart-quick-edit.png)

### 5. 实测值与预测值散点图 · 混凝土抗压强度

**程序截图**　使用 [UCI 混凝土数据的固定参数弹性网络模型](docs/research/regularized-regression-2026-12-15.md)。横轴是实测值，纵轴是模型在未参与训练的批次上给出的预测值。虚线上方表示高估，下方表示低估。图中 RMSE 为 10.5967 MPa，自动调参的结果另见上文。

![1,030 条混凝土抗压强度记录的折外预测散点图，橙色虚线表示预测值等于实测值](docs/images/regularized-predictions.png)

### 6. 固定历史基准 T² 控制图 · 新批次的联合偏移

**程序截图**　学习中心示例用前 30 件的长度和宽度建立基准，后 20 件逐件计算。红色虚线是单侧控制上限。第 **38、45、47、48** 行超限，可用右上角的序号和定位按钮回到对应记录。红点提示需要排查，产品合格性还要核对规格。

![历史基准 T² 控制图。第 31 至 50 行中有四件超过历史上限](docs/images/monitoring/historical-t2.png)

### 7. 均值变点阶梯图 · 锡膏高度从何时开始上升

**程序截图**　蓝线为逐件观测，橙线为各段均值。最短段长设为 15 时，均值从第 **41** 行起由 **119.9425** 升至 **124.53**。第 55 行有一次尖峰，算法没有把它单独分成一段。

![均值变点检测阶梯图。第 40 行与第 41 行之间出现一次持续上移](docs/images/monitoring/mean-shift.png)
