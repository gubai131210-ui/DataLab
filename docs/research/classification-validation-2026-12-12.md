# 分类验证与线性判别数值对照

2026 年 12 月 12 日

## 在 DataLab 中复核

导入[模拟测量记录](../../samples/statistical_inference/classification_batches.csv)，打开 **统计 → 多变量 → 线性判别与分类验证**，选择 **交叉验证 · 比较两个模型**。类别选 `Outcome`，预测变量选 `Thickness`、`Resistance`、`Temperature`，批次选 `Batch`。保留 5 折、K=5。

100 行样本分属 10 批，其中 OK 70 行、Thin 20 行、HighR 10 行。同批的 10 行同时留出，每折验证 2 批。以下指标汇总每行唯一一次留出预测。

| 模型 | 准确率 | 平衡准确率 | 宏平均 F1 | 误判 | HighR 召回 |
| --- | ---: | ---: | ---: | ---: | ---: |
| K 近邻 | 89.00% | 78.57% | 0.83155 | 11 | 6/10 |
| 高斯朴素贝叶斯 | 86.00% | 73.10% | 0.76819 | 14 | 5/10 |

在混淆矩阵中核对 **HighR 行、OK 列**。K 近邻把第 25、35、55、65 条判为 OK，高斯朴素贝叶斯把第 25、55、65、75 条判为 OK，还把第 35 条判为 Thin。这里按数据从 1 开始计数，不含表头。两个模型都漏掉了 B03、B06、B07 中的高电阻样本。该例中仅看总体准确率会低估少数类的漏判风险。

取消批次列后，K 近邻的准确率仍为 89%，平衡准确率变为 79.76%。这两种划分回答的问题不同。评估新批次时宜按批隔离。若要评估未来工况，还需要使用时间上独立的实际批次。

## 与参考实现对照

| 环节 | 参考 | DataLab 约定 |
| --- | --- | --- |
| 分折 | [StratifiedKFold](https://scikit-learn.org/stable/modules/generated/sklearn.model_selection.StratifiedKFold.html) 和 [GroupKFold](https://scikit-learn.org/stable/modules/generated/sklearn.model_selection.GroupKFold.html) | 无批次时按类分层、不打乱。有批次时保持同批隔离，优先分配大批次，等大时按首次出现顺序分配到当前最小折。独立 Python 实现复算批次折号，不要求与 GroupKFold 折号相同。 |
| 标准化 | [避免数据泄漏](https://scikit-learn.org/stable/common_pitfalls.html) | 每折仅用训练行拟合均值和总体标准差。训练折中无波动的特征不参与计算。两个模型共享划分。 |
| 分类 | [KNeighborsClassifier](https://scikit-learn.org/stable/modules/generated/sklearn.neighbors.KNeighborsClassifier.html) 和 [GaussianNB](https://scikit-learn.org/stable/modules/generated/sklearn.naive_bayes.GaussianNB.html) | 近邻用等权欧氏距离，对照逐点遍历的参考结果。高斯模型用训练集类占比和各类总体方差，标准化后方差加 10⁻⁹。同距、同票另用可手算样本核对。 |
| 指标 | [平衡准确率](https://scikit-learn.org/stable/modules/generated/sklearn.metrics.balanced_accuracy_score.html) 和 [宏平均 F1](https://scikit-learn.org/stable/modules/generated/sklearn.metrics.f1_score.html) | 各类别等权。按实际类别分行、预测类别分列。表格显示计数，热图显示每行百分比。 |
| 线性判别 | [判别分析与马氏距离](https://scikit-learn.org/stable/modules/lda_qda.html) | 普通样本与 LinearDiscriminantAnalysis 的类别均值、逐行分类和训练准确率对照。大数反例按精确距离和变换前结果核算。训练准确率不参与留出模型排名。 |

另外使用 scikit-learn 自带的两组数据做不打乱的分层五折验证，K=5。Iris 的 150 行上，K 近邻准确率为 96.00%，高斯朴素贝叶斯为 95.33%。Wine 的 178 行上，两者分别为 94.94% 和 96.63%。同一套默认参数在不同数据上排序会变化。

## 数值与性能

独立 C++ 数值程序和 Python 参考共核对 75 组输入，包含 26 组线性判别、37 组交叉验证和 12 组预期诊断。15,293 项检查通过，含 8,446 项逐行预测、4,425 项折号，其余为分类指标、类均值、混淆计数和诊断等。工作区和拟提交代码分别取副本对照，输出 CSV 一致，计数只统计一次。

- 随机种子为 20261212。用例包含 1 至 13 个特征、平局、异常值、常量列、共线、缺类、错误 K 值及批次数不足。整数、方法名和诊断码逐项相等。指标绝对误差上限为 2×10⁻¹²。大偏移均值允许 2 个浮点间距，其余均值相对误差上限为 2×10⁻¹¹。
- 线性判别以 2³⁴、2³⁴+4、0 为三类中心，每类取中心及左右各 1。直接比较大数线性得分曾只判对 6/9 行。改用类中心差值和马氏距离后，正序和反序均为 9/9。另一组均值在 10¹⁵ 附近分别偏移 ±1/24，显示时舍入到同一值，计算保留偏移，按平局规则判对 7/9 行。
- 近邻搜索参考 [scikit-learn 邻居搜索](https://scikit-learn.org/stable/modules/neighbors.html)。训练行数至少 128、有效特征不超过 12 且 K 不超过训练行数的四分之一时使用精确 KD 树，其他情况逐行搜索。固定种子 320026、3 个正态特征、五折、K=5，本机独立 C++ 程序以 `-O2` 编译。三次耗时中位数在 2,000 行上从 0.02739 秒降至 0.00598 秒，16,000 行上从 1.13331 秒降至 0.061723 秒。两种搜索的逐行预测相同。计时只包括验证计算，未包括 UI 和读写。

## 复现与验证边界

[计算公式](../statistical-methodology.md) · [数值对照脚本](../../scripts/verify_classification_numeric.py) · [C++ 数值程序](../../tests/numeric/classification_numeric_probe.cpp) · [界面验收清单](../quality-algorithms-acceptance.md)

本次数值环境为 Python 3.13.11、NumPy 2.5.2、SciPy 1.18.1、scikit-learn 1.7.2、MinGW g++ 13.1、C++17。Python 只供对照使用。以下命令会在指定位置创建临时目录，编译独立数值程序并输出明细，可自行选用可写的纯英文路径。

```powershell
python -B scripts/verify_classification_numeric.py --temp-root D:/ --csv D:/classification-validation.csv
```

另在独立副本核对了结果页数据组装，包括排除行、缺失行、原表行号、误判、混淆矩阵、计算过程和训练失败。最后增加的无效判别轴过滤及同均值回归用例已做静态复核，未计入上述数值结果。Qt 工程构建、QtTest、界面操作、保存重开和真实产线验证仍待完成。这里的对照不代表 Minitab 导出验收。分类验证提供数据分析结果，不导出上线推理模型。
