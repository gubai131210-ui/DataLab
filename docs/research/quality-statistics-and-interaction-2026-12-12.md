# DataLab 统计计算与交互对比

2026-12-12 · 适用范围为描述统计、箱线图、相关分析、相关热图、通用分析设置与统计结果表。

## 从现场问题出发

假设同一张工作表中有线别、工位、温度、转速和尺寸。工程师要先看各线尺寸波动，再找温度或转速与尺寸的关联，最后把可疑工位的结果交给同事复核。期间有三个容易判断错误的地方。

1. 不同组的出现顺序与名称顺序可能相反。表格和箱线图共用分组顺序及四分位数，个体值图保留原始行号。
2. “未定义”和“相关系数等于零”的含义不同。常量列、有效配对不足时显示星号或空白，真实的零相关保留数值 0。
3. 工程师在结果表里只想找某个工位。筛选仅改变当前表的显示和复制、导出范围，完整报告和计算样本保持原样。

## 参考项目与取舍

以下对比基于公开文档与当前源码。没有安装其他统计软件做性能测试，也没有使用商业软件导出文件做逐项验收。

| 参考资料 | 可借鉴之处 | DataLab 的具体处理 |
|---|---|---|
| [NIST StRD NumAcc4](https://www.itl.nist.gov/div898/strd/univ/certvalues/numacc4.html) 与[原数据](https://www.itl.nist.gov/div898/strd/univ/data/NumAcc4.dat) | 用大基数、小变动样本检验均值和样本标准差 | 引入公开参考值和更极端的二进制边界样例。计算离差时单独保存均值偏移，避免过早舍入 |
| [SciPy pearsonr](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.pearsonr.html) 与 [skew](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.skew.html) | 常量输入的相关系数无定义，偏度可做有限样本修正 | 两列分别缩放，相关系数限制在数学定义域内。偏度、超额峰度沿用项目修正公式。DataLab 仍要求相关分析至少 3 对有效观测 |
| [R stats cor 与 cov](https://stat.ethz.ch/R-manual/R-devel/library/stats/html/cor.html) | 区分完整样本和逐对取样。逐对矩阵可能失去半正定性 | 工作表相关分析及热图共用整行对齐。直接调用底层函数时允许逐对过滤，偏相关单独在完整样本上求解 |
| [Minitab 相关分析公式](https://support.minitab.com/en-us/minitab/help-and-how-to/statistics/basic-statistics/how-to/correlation/methods-and-formulas/methods-and-formulas/) 与 [SciPy spearmanr](https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.spearmanr.html) | 并列值用平均秩，秩相关的渐近 p 值在小样本时需谨慎 | 用公开并列秩算例核对系数和双侧 p 值。保留 t 近似。多列缺失时 DataLab 分析页与逐对取样软件的 N 可能不同 |
| [jamovi 界面设计规范](https://dev.jamovi.org/ui/basic-design/) | 选列优先、相关选项分组、高级项折叠 | 让左右栏可拖动，显示当前目标和还需要的列数。高级项报错时自动展开并滚到出错字段 |
| [Orange Correlations](https://orangedatamining.com/widget-catalog/unsupervised/correlations/) | 通过变量筛选在大量组合中查找感兴趣的配对 | 选列支持多个关键词。相关明细与其他结果表共用单表筛选，保留排序、行号联动和每张表的筛选状态 |

## 计算与资源开销

- 描述统计复用同一份提取结果和分组索引。三处分位数在副本上用顺序选择计算，箱线图只对离群点排序。工作表顺序保持不变。
- 对 n 行、p 列的完整数据，Spearman 排秩从逐对重复排序改为每列一次，排序工作量为 O(p n log n)，相关与协方差共用 O(p² n) 的交叉积计算。缓存中心化列需要 O(p n) 额外空间。含缺失值的底层逐对路径保留逐对排秩。
- 只在隐藏行改变绘图样本时额外计算分析口径。相关矩阵格子是汇总统计，不分配单个观测行号。工程保存、重开时保留缺失格子。
- 以上为代码路径和复杂度分析。耗时、峰值内存、界面流畅度均待实机测量。

## 复核清单

| 场景 | 预期结果 |
|---|---|
| NIST NumAcc4 的 1001 个观测 | 均值 10000000.2、样本标准差 0.1，允许输入从十进制转为双精度时产生的舍入误差 |
| 两列中心化后的值分别为 (−3,−1,1,3) 与 (−3,1,−1,3) | r = 0.8，样本协方差 16/3，双侧 p = 0.2。第一列平移到大基数后结果相同 |
| X = (10²⁰⁰, −10²⁰⁰, 10⁻²⁰⁰, −10⁻²⁰⁰)，Y = (0, 0, 10²⁰⁰, −10²⁰⁰) | 样本协方差为 2/3。非零相关系数约为 10⁻⁴⁰⁰，低于双精度可表示范围，系数与 p 值标为不可用 |
| 线别按 B、A 出现，同时有非法文本、缺失和排除行 | 分组表与图均按 B、A 排列。N* 包含缺失和非法值，排除行不计入。点击个体值图的点可核对源行。解读提示逐行比较，公式代入示例标明变量和组名 |
| 相关热图同时包含常量列和独立变动列 | 无定义的单元格留空，真实的零相关保留。非对角有效单元格悬停可查看配对 N 和 p 值。保存再打开后空白仍然保留 |
| 通用分析设置中按 Ctrl+F 输入多个关键词 | 只显示同时匹配的列。↓ 进入候选列表，回车添加，Esc 优先清空搜索。超出单列或多列限制时保留已有选择。右侧可多选后按 Delete 移除 |
| 统计结果中按 Ctrl+F 筛选并排序 | 复制按选中行或全部可见行的顺序输出。右键 CSV 导出全部可见行。清空筛选后恢复全部行。完整报告不受筛选影响 |
| 1080×680、1440×900，125% 与 150% 缩放 | 拖动分隔条查看长列名，检查按钮区、高级设置定位、表格列宽拖动及长单元格提示 |

已补充的 QtTest 源码位于 `descriptive_statistics_test`、`quality_statistics_test`、`graph_visibility_phase7_test`、`output_serialization_test`、`analysis_setup_dialog_test` 和 `analysis_workspace_regression_test`。本轮只做静态审查，以上预期仍待构建、运行测试与界面验收。
