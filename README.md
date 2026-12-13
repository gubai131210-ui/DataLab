# DataLab · 制造业质量分析工作站

[![Windows 构建、测试与打包](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/gubai131210-ui/DataLab/actions/workflows/build.yml)

DataLab 是面向制造业质量工程师的 Windows 桌面软件。导入尺寸、缺陷或量具记录后，可以在同一个项目里检查测量系统、追踪过程波动、评估规格符合性，并把图表和分析依据整理成中文或英文 PDF。

[快速上手](#快速上手) · [界面截图](#界面截图) · [按问题选方法](#按问题选方法) · [样例库](samples/README.md) · [开发与构建](#开发与构建)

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

## 按问题选方法

| 工程问题 | 可用方法 | 跟着样例做 |
| --- | --- | --- |
| 换一位检验员，读数还一致吗？ | 交叉与嵌套量具 R&R、属性一致性分析 | [测量系统分析](samples/measurement_system/README.md) |
| 生产过程是否发生漂移？ | I-MR、Xbar-R/S、EWMA、CUSUM、P/NP/C/U 图 | [分组测量](samples/control_charts/variables_subgroups/README.md) · [小幅漂移](samples/control_charts/time_weighted/README.md) |
| 哪类缺陷最值得优先改善？ | Pareto 图、缺陷频数与累计占比 | [缺陷分类](samples/capability/pareto/README.md) |
| 哪些工艺参数影响尺寸？ | 假设检验、方差分析、回归诊断、试验设计 | [回归诊断](samples/regression_diagnostics/README.md) · [试验设计](samples/doe_response/README.md) |
| 有些零件还没失效，怎样分析寿命？ | Kaplan–Meier 生存分析、Weibull 与对数正态拟合 | [含删失记录的寿命数据](samples/reliability/README.md) |
| 新批次中哪些样本容易误判？ | 线性判别、K 近邻、高斯朴素贝叶斯、按批次交叉验证 | [分类数据](samples/statistical_inference/classification_batches.csv) · [验证记录](docs/research/classification-validation-2026-12-12.md) |

### 升温能提高强度吗？

在这组[模拟试验](samples/doe_response/temperature_pressure.csv)中，升温后平均强度增加了 4。按压力拆开看，低压组增加 12，高压组反而减少 4。看懂这种交互作用，就能解释为什么同一个工艺调整在不同条件下会产生相反的结果。

![模拟试验的交互作用图，压力 20 时强度由 40 增至 52，压力 40 时由 50 降至 46](docs/images/doe-interaction.svg)

[跟着 12 条模拟记录做 DOE 响应分析，核对主效应和交互效应](samples/doe_response/README.md)

### 总体准确率 89%，漏掉了多少高电阻件？

1. 导入 [10 批模拟测量记录](samples/statistical_inference/classification_batches.csv)，打开 **统计 → 多变量 → 线性判别与分类验证**，把分析方法改为 **交叉验证 · K 近邻**。
2. 类别响应选 `Outcome`，数值预测变量选 `Thickness`、`Resistance`、`Temperature`，批次选 `Batch`。保留 5 折和 K = 5，让同一批次的样本一起进入验证集。
3. 对照[样例结果](docs/research/classification-validation-2026-12-12.md)，100 件中有 89 件预测正确，10 件高电阻样本中只识别出 6 件。混淆矩阵的 `HighR` 行、`OK` 列显示 **4 件漏判**。在 **误判记录** 中可以查到对应批次和原表行号。

## 数据与验证

- **导入格式**　支持 CSV、TXT 和 XLSX。旧版 `.xls` 请先另存为 `.xlsx`。工作表中的“隐藏”只影响显示，“排除”会让该行退出分析。复核样本数时请同时检查缺失值和排除标记。
- **方法依据**　[统计方法说明](docs/statistical-methodology.md)记录计算口径与适用条件。[质量分析数值对照](docs/research/quality-numeric-checks-2026-12-12.md)和[模型数值对照](docs/research/model-numeric-checks-2026-12-12.md)列出了具体样例、参考来源和误差。
- **部署范围**　[Windows 自动化流程](.github/workflows/build.yml)覆盖独立分析版构建、分层检查、测试和便携包生成。批量部署前还需按[发布验收清单](docs/release-readiness-2026-12-12.md)和[试用方案](docs/pilot-acceptance.md)核对目标电脑、真实批次及长时间运行表现。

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
