# P5 随机森林

2026-12-14 更新。DataLab 使用自研 CART，在每棵树上有放回抽行，在每个可分裂节点上随机抽取候选特征。下列设置用于复核算法，尚未进行 TreeNet 或 Minitab 的逐项数值对照。

## 默认设置

默认运行分类任务，训练 50 棵树，最大深度为 5，叶节点最少 5 行。p 为预测变量总数，每个节点的候选数按 [R randomForest 的 mtry 约定](https://search.r-project.org/CRAN/refmans/randomForest/html/randomForest.html) 取值。分类取平方根向下取整，回归取三分之一向下取整且至少为 1。独立运行 CART 时使用全部特征。

## Primary Sources

| URL | 访问 |
|---|---|
| https://support.minitab.com/en-us/minitab/help-and-how-to/statistical-modeling/predictive-analytics/how-to/random-forests-regression/methods-and-formulas/methods/ | 2026-08-23 |
| https://scikit-learn.org/stable/modules/generated/sklearn.ensemble.RandomForestClassifier.html | 2026-08-23 |

## Minitab 表形参考（非 golden）

### Model Summary

| 列 | 含义 |
|---|---|
| N / Trees / Features per split / Train metric / OOB | 样本量、成功树数、每节点候选特征数、训练指标、袋外指标与覆盖行数 |

### Variable Importance

| 列 | 含义 |
|---|---|
| Variable / Mean Impurity Decrease | 平均不纯度下降 |

### Confusion Matrix（分类）

| 列 | 含义 |
|---|---|
| Actual \\ Predicted | 训练集混淆计数 |

## 计算和解读

1. 先去除排除行和输入不完整的行，保留行号。分类在有效记录上建立类别编码，票数相同时按类别名称顺序选择。
2. 每棵树从 N 条有效记录中有放回抽取 N 次。节点以 Gini 或误差平方和的下降选择分裂。样本量达到叶节点下限但不足以分成两叶时，允许只含根节点的树。
3. 分类按多数票预测，回归取树预测均值。训练结果来自全部成功树。第 i 行的袋外预测仅使用从未抽到该行的树。缺少袋外预测的记录不进入袋外准确率或 RMSE 的分母，逐行结果显示 `*`。袋外覆盖率等于有袋外预测的有效行数除以 N。
4. 分类按节点样本量加权 Gini 下降，回归使用误差平方和下降。每棵有分裂的树先把变量贡献归一化，再对这些树等权平均。全部树都未分裂时不指定主导变量。
5. 行级袋外评估可能同时包含同一批次的训练和验证记录。上线前应保留独立批次，检查误差是否达到实际要求。候选特征抽样会改变过去只做整列自助聚合时的结果，即使随机种子相同。
