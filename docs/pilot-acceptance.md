# DataLab 批次对照与长时间运行

供内部验收人员使用。先完成[发布前 P0 检查](release-readiness-2026-12-12.md)，再安排小范围试用。工具只读对照样本，不连接现场系统。数据、参考清单和日志请保存在项目目录以外。

## 试用前的自动检查

[78baba8 的 Windows 独立分析版记录](https://github.com/gubai131210-ui/DataLab/actions/runs/48968667879)中，Release 编译和分层检查通过。115 个 CTest 目标中 77 个通过、38 个失败，未跳过目标。验收工具的小样本回归通过，导入、数值基准、报告与界面等仍有失败。该提交不具备批量分发条件。后续以相应提交的实际结果为准。

在 Qt Creator 的 CMake 配置中启用 `DATALAB_QT_TEST_LOGS=ON` 后，通过 CTest 运行的目标会在构建目录写出 `<目标名>.qtlog`。查看 `FAIL!` 或 `QFATAL` 对应的函数，Windows 下的 `failure location` 和其他平台的 `Loc` 会标明源文件与行号。未启用时保留原测试输出方式。不要将含实际数据的日志上传到公开仓库。

数值基准修订采用 [Minitab 表 1](https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/variables-charts-for-subgroups/i-mr-r-s-chart/methods-and-formulas/unbiasing-constants-d2-d3-and-d4/) 的 d₃(2) = 0.8525 和 d₃(5) = 0.8641。由 D₄ = 1 + 3d₃/d₂ 计算，四行 I-MR 样本的 MR 上限为 3.2672872340，CamshaftLength 的 R 上限为 5.7514084265。这是公开常数和公式对照，仍需要独立软件导出验证。

## 在 Qt Creator 中运行

用同一个 MinGW 64 位 Release 配置构建项目。测试面板的 `acceptance_workflow_test` 只做小样本回归。选择运行目标 `DataLabAcceptance`，在“项目 → 运行 → 命令行参数”中填入一组参数。工具单独运行，不随客户端压缩包分发。

| 任务 | 参数 |
|---|---|
| 快速检查 | 留空，默认 1,000 行，单次 |
| 分级负载 | 分别运行 `--rows 100000`、`--rows 500000`、`--rows 1000000` |
| 工作表、绘图与项目切换 | `--desktop --rows 100000` |
| 快速反复切换 | `--desktop --rows 1000 --cycles 100` |
| 8 小时连续运行 | `--desktop --rows 100000 --hours 8` |
| 24 小时稳定性 | `--rows 100000 --hours 24` |
| 72 小时稳定性 | `--rows 100000 --hours 72`，按目标机可承受的规模调整行数 |
| 一批数据的独立对照 | `--csv "D:\验收\测量.csv" --reference "D:\验收\参考.json"` |

任一模式可附加 `--report-dir "D:\验收\日志"`。默认在系统文档目录的 `DataLab验收` 下新建 JSONL，每次运行一个文件。第一行包含验收程序自身的 SHA256、配置、Qt 和系统信息，需另记客户端发布批次号及提交号。程序在应用输出中显示日志位置。

## 工作表与图表验收

右键单击已有数据列的表头，可以选择“按此列升序”“按此列降序”或“恢复导入顺序”。当前方向在菜单中打勾。排序只改变显示顺序，工作表行号和分析输入顺序保留。数值列先显示有效数字，工作表末尾的空白编辑区仍在最后。打开或取消菜单不会主动全选整列。复制按当前可见顺序进行，粘贴按每一行的原始位置写入。筛选后目标行不足时整次粘贴取消。隐藏和排除依照选区映射回原始测量行。

`--desktop` 在同一进程内保留实际工作表、排序代理和结果页控件。每轮先重开主项目，使用后台线程重新计算统计量，再通过表头菜单的操作完成降序、筛选、滚动定位及恢复原序。工具逐张检查图表绘图区域，随后切换到均值为 103 的第二个临时项目。两次关闭均检查旧结果页与图表销毁。最后对主项目生成 PDF。此项检查不含授权、现场系统、系统文件对话框和人工版面验收。绘图区域检查只能发现图表缺失或空白，具体数值和渲染还由专项测试覆盖。

`--cycles` 连续执行 1 至 1000 轮，适合检查资源是否随反复切换而增长。它与 `--hours` 互斥。两种模式都可添加 `--desktop`，均不能与文件对照模式混用。实际时长检查另用 `--hours`。Windows 上用离屏平台手工运行时，可在当前进程设置 `QT_QPA_PLATFORM=offscreen` 和 `QT_QPA_FONTDIR=C:/Windows/Fonts`。若系统不在 C 盘，改用对应的字体目录。

[本次操作与性能验证](research/desktop-workflow-2026-12-14.md)记录了算例、计时范围和验收边界。

## 分级负载与长时间运行

每轮使用独立临时目录，生成两列合成数据。测量序列按 8、9、10、11、12 重复。检查所有行和单元格、连续原始行号、结果页来源、均值 10、样本标准差 `sqrt(2n/(n-1))`。经过 CSV 导入、描述统计、项目保存、释放内存、重开和 PDF 导出后，再确认数据库连接数恢复、临时目录清理成功。PDF 只检查生成状态与文件头尾，图表排版仍需目视核验。

长时间模式在同一进程内每五分钟启动一轮。单轮超出五分钟时紧接下一轮，不并发。保持电脑通电并关闭睡眠。需要正常停止时，在日志旁创建同名加 `.stop` 的空文件，当前轮完成后停止。成功需要进程退出码为 0、日志末尾为 `completed`，且每轮的阶段和完成记录齐全。停止、异常退出、日志缺尾或只完成一轮的长时间运行不能作为通过证据。

Windows 下会对照开机时长与[不计休眠的运行时长](https://learn.microsoft.com/en-us/windows/win32/api/realtimeapiset/nf-realtimeapiset-queryunbiasedinterrupttime)。检测到累计休眠差值超过 1 秒时写入 `suspended_ms` 并标为未完成。其他系统没有这项检查和 Windows 资源计数，不能代替目标机长稳记录。

| 记录 | 解读 |
|---|---|
| `start`、`finish` | 各阶段起点、结束时间及耗时。校验与导入、重开分开记录 |
| `cycle_complete` | 一轮完成并清理临时文件后的采样点 |
| `completed` | 计划结束，`timings` 给出各阶段均值和最大耗时。多轮的 `private_bytes_delta` 和 `handles_delta` 记录首末轮清理后的差值 |
| `working_set_bytes`、`process_peak_bytes` | Windows 当前工作集与本进程累计峰值，单位字节 |
| `private_bytes`、`handles` | Windows 进程私有提交量与当时的句柄数。观察多轮趋势，单次增量不能证明泄漏 |
| `error`、`stopped`、`incomplete` | 异常或中止，结合最后一个 `start` 定位 |

在相同机器和相同规模下对比日志。大样本产生的结果图、项目与 PDF 会消耗额外内存和磁盘空间，按顺序逐级推进。如出现持续增长、卡死、崩溃或数据差异，停止放量并保留日志。这个场景不覆盖 Excel、实际工作簿宽度、交互延迟、网络目录或多窗口运行，需另做现场验证。

## 使用脱敏批次对照

1. 先在独立软件中确定过滤条件、单位、规格和模型，保留同批次全精度结果。把最终有效行按原顺序保存为 UTF-8 逗号分隔 CSV，列名和顺序按下表填写。不要留空行、缺失值或额外列。工具拒绝警告、行数不符或指标不完整的输入。
2. 用 `(Get-FileHash -Algorithm SHA256 -LiteralPath 'D:\验收\测量.csv').Hash` 取得文件指纹，填入对应 JSON。重新保存 CSV 后应先复核参考值，再更新指纹。
3. 每份清单只对应一个方法。`source` 由填写者声明，`minitab` 仅用于真实软件导出，`independent` 用于独立计算，`synthetic` 用于合成或手算样本。工具记录来源及参考文件指纹，无法鉴别来源真实性。
4. 核对 `comparison` 中每项的 `actual`、`expected`、`absolute_error` 和 `allowed_error`。连续数值采用绝对容差 `1e-10 + 1e-8 × |参考值|`，计数和保留标记必须完全相等。方差分析还需在 `P ≤ 0.05` 下作出相同判断。不得使用界面舍入值或通过放宽容差消除偏差。

| `method` | CSV 表头 | `parameters` | `expected` 的完整字段 |
|---|---|---|---|
| `imr` | `value` | `{}`，移动极差长度 2，均值法 | `mean, mrbar, lcl, ucl`，控制限为单值图 |
| `capability` | `value` | `{"lsl":8,"usl":12}`，正态，组内 σ 来自上述 I-MR | `cp, cpk, pp, ppk` |
| `anova` | `value,group` | `{}`，等方差单因素 | `df_between, df_error, f, p, sse` |
| `regression` | `value,predictor` | `{}`，带截距的一元线性回归 | `intercept, slope, r_squared, sse`，R² 用比例 |
| `grr_auto` 或 `grr_full` | `value,part,operator` | `{}`，平衡交叉设计，自动模式仅在交互 P > 0.25 时合并，完整模式始终保留 | `interaction_p, retained, ndc, study_pct, contribution_pct`，保留填 1，合并填 0，百分数按 0–100 |
| `knn` | `value,actual,batch` | `{"folds":3,"neighbors":1}` | `accuracy, macro_f1, tn, fp, fn, tp, fold_sha256` |
| `gaussian_nb` | `value,actual,batch` | `{"folds":3}` | 同 KNN |

分类对照当前覆盖单特征、类别 0 与 1，正类为 1。折数 2–20。按批次大小降序分配到当前行数最少的折，大小相同按首次出现顺序，负载相同选编号较小的折。该流程确定性分折，不使用随机种子。用独立实现按 CSV 行序把每行的折号从 0 开始写为十进制，每个编号后附一个 LF，含最后一行，计算这些 UTF-8 字节的 SHA256 作为 `fold_sha256`。同批次跨折会中止，同样准确率但分折不一致会判为差异。

### 手算示例

`value,predictor` 后依次写四行 `2,1`、`4,2`、`4,3`、`6,4`。把下面的占位符换成该 CSV 的实际指纹。

```json
{
  "source": "synthetic",
  "version": "hand-calculated",
  "unit": "mm",
  "sha256": "替换为实际文件的SHA256",
  "method": "regression",
  "rows": 4,
  "parameters": {},
  "expected": {"intercept": 1, "slope": 1.2, "r_squared": 0.9, "sse": 0.8}
}
```

退出码 0 表示指定对照吻合或合成流程执行完成，1 表示指标有差异，2 表示输入、运行异常或中止。超过支持范围或无法估计的指标需要人工确认。任何单次输出都不能代替真实批次、目标机和整套发布验收。
