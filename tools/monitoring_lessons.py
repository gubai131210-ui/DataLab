"""DataLab monitoring help and worked examples. Column names come from the lesson database."""

HISTORY = "historical_t2"
SHIFTS = "mean_shift_pelt"


def monitoring_commands() -> list[dict]:
    return [
        dict(id=HISTORY, menu_label="历史基准监控 T²", dialog_title="历史基准监控 T²",
             menu_path="控制图", requires_data=True, roles=[dict(id="variables", label="监控变量")]),
        dict(id=SHIFTS, menu_label="均值变点检测", dialog_title="均值变点检测 · PELT",
             menu_path="统计", requires_data=True,
             roles=[dict(id="value", label="测量列"), dict(id="row_label", label="行标签")]),
    ]


def _formula(title: str, plain: str, math: str, note: str) -> dict:
    return dict(title=title, plain_text=plain, explanation=note, conditions="", note="",
                nodes=[dict(type="text", value=plain)], lines=["$" + math + "$"])


def _source(label: str, url: str, kind: str = "open_source") -> dict:
    return dict(label=label, url=url, kind=kind, accessed="2026-12-27")


def _history() -> dict:
    return dict(
        menu_path="控制图 > 多元 / 稀有事件",
        aliases=[HISTORY, "历史基准监控 T²", "Phase II", "Hotelling"],
        purpose="用确认稳定的历史数据建立固定基准，检查新批次中哪些行的多个测量值联合偏离。",
        method_overview="只用历史完整行估计中心和样本协方差。逐行计算新数据相对该中心的 T²，以单点预测上限判断。",
        input_description="选 2 到 32 个不同的数值列。基准末行是工作表行号，包含这一行。也可载入已保存的基准，监控整张新表。核实列名、顺序和单位。",
        missing_value_policy="两段分别跳过未选、排除或任一测量值无效的行，保留原行号。缺失行不会使分界后移。",
        calculation_steps=["在查看待测结果前确定基准末行。", "用 m 个完整历史观测估计中心和协方差，分母为 m−1。",
                           "用历史尺度标准化，求解三角方程得到每个待测点的距离平方。", "只在 T² 大于上控制限时标记该行。"],
        symbol_definitions=[dict(symbol="m", meaning="有效历史行数"), dict(symbol="p", meaning="测量列数"),
                            dict(symbol="S", meaning="历史样本协方差矩阵"), dict(symbol="α", meaning="单个新观测的上尾概率")],
        decision_rules=["先核对基准编号、历史行数和单点 α，再查看报警行。", "对照测量值、设备与批次记录核查原因。"],
        invalid_input_conditions="m 必须大于 p。常量列、近奇异或线性相关的测量列无法建立可靠基准。需至少一个完整待测点。",
        output_description="固定基准摘要、上控制限、各待测行 T² 与超限标记、趋势图。",
        output_interpretation="查看报警是否集中出现。新点不会并入历史样本。峰值行的有符号贡献按绝对值大小辅助排查，负值可由列间相关性产生。",
        assumptions_and_boundaries="适用于独立、近似多元正态的个体观测。单点 α 不控制整批误报概率。",
        interpretation_limits="超限提示联合偏离，不能据此判废或认定某一列是原因。基准失稳、量纲变化和强自相关都会影响判读。",
        formula_blocks=[
            _formula("相对历史中心的距离", "T² = (x−x̄)ᵀ S⁻¹ (x−x̄)",
                     r"T^2=(x-\bar{x})^T S^{-1}(x-\bar{x})", "x 为新观测，中心和协方差只来自历史段。"),
            _formula("Phase II 单点上控制限", "UCL = p(m+1)(m−1) F₁₋α(p,m−p) / [m(m−p)]",
                     r"UCL=\frac{p(m+1)(m-1)}{m(m-p)}F_{1-\alpha}(p,m-p)", "使用 F 分布的上尾 α 分位点，低 T² 不报警。"),
            _formula("峰值行的单列贡献", "cᵢ = zᵢ (R⁻¹z)ᵢ",
                     r"c_i=z_i(R^{-1}z)_i", "z 按历史均值和标准差计算，R 是历史相关矩阵。各列贡献之和为该行的 T²。")],
        reference_links=[
            _source("NIST · Hotelling T²", "https://www.itl.nist.gov/div898/software/dataplot/refman1/auxillar/hotell.htm", "nist"),
            _source("R qcc · mqcc", "https://luca-scr.github.io/qcc/reference/mqcc.html")],
    )


def _shift() -> dict:
    return dict(
        menu_path="统计 > 时间序列",
        aliases=[SHIFTS, "均值变点检测", "PELT", "change point"],
        purpose="从按时间顺序排列的测量值中，定位平均水平发生持续变化的候选边界。",
        method_overview="PELT 最小化段内平方误差与变点惩罚之和。最短段长约束每一段，含首尾两段。",
        input_description="选一列连续数值，可加时间或批号作行标签。行范围留空使用全表，输入 21-80 则包含第 21 至 80 行。程序按工作表顺序分析，标签不参与排序或加权。",
        missing_value_policy="允许只选连续区间。区间内部的缺失、非数值和被排除的行会中止计算并提示原行号，避免拼接不相邻的样本。",
        calculation_steps=["按采样顺序排列，选择有工艺意义的最短持续点数 L。", "按相邻差估计噪声或输入正的惩罚 β。",
                           "逐个终点计算最小代价，等到替代分段达到 L 后再剪枝。", "回溯分段，报告前段末行、后段首行、段均值与变化量。"],
        symbol_definitions=[dict(symbol="n", meaning="连续观测数"), dict(symbol="L", meaning="每段最少点数"),
                            dict(symbol="K", meaning="内部变点数"), dict(symbol="β", meaning="每增加一个变点的代价，量纲是测量值的平方")],
        decision_rules=["从新段首行回查换料、换刀和校准记录。", "对照相邻惩罚和最短段长，观察边界是否稳定。"],
        invalid_input_conditions="L 至少为 2，且 n 至少为 2L。手动 β 必须有限且大于 0。超出计算预算会停止，不给出截断结果。",
        output_description="分段数、惩罚与目标值、变点两侧行号、分段统计和均值阶梯图。",
        output_interpretation="变化量为新段均值减去前段均值。最后一段的末行不计为变点。惩罚越大，通常保留的边界越少。",
        assumptions_and_boundaries="适用于分段均值稳定的离线数据。自动惩罚按近似独立同方差噪声估计，属于经验选择。趋势、季节性、自相关和离群点可能造成额外分段。",
        interpretation_limits="候选边界需要现场核查。变点不直接给出根因、显著性概率或在线报警时刻。",
        formula_blocks=[
            _formula("最小化分段代价", "J = 各段内离均差平方和 + β × K",
                     r"J=\sum_{j=1}^{K+1}\sum_{i\in I_j}(x_i-\bar{x}_j)^2+\beta K", "每段长度至少为 L，首段不收取惩罚。"),
            _formula("自动惩罚", "β = 2 ln(n) σ²，σ = median(|相邻差|)/0.95387255",
                     r"\beta=2\ln(n)\hat{\sigma}^{2}", "中位数为零时，用最小非零相邻差除以 √12 近似噪声。常量序列保留一段。")],
        reference_links=[
            _source("ruptures · PELT", "https://centre-borelli.github.io/ruptures-docs/user-guide/detection/pelt/"),
            _source("ruptures · CostL2", "https://centre-borelli.github.io/ruptures-docs/user-guide/costs/costl2/")],
    )


def monitoring_entries() -> list[dict]:
    entries = []
    for command in monitoring_commands():
        key = command["id"]
        method, facts = ("historical_t2_page", HISTORY) if key == HISTORY else ("mean_shift_page", "mean_shift")
        entries.append(dict(
            id=key, title=command["menu_label"], category=command["menu_path"], implemented_status="implemented",
            **(_history() if key == HISTORY else _shift()),
            source_documents=[dict(label="公开数据与算法验证", path="docs/research/monitoring-validation.md", section="")],
            wiring=dict(command_id=key, service_method=method, facts_type=facts, primary_test="monitoring_statistics_test"),
        ))
    return entries


def _exercise(history: bool, columns: list[str]) -> dict:
    if history:
        return dict(
            fill={"variables": ",".join(columns[1:3])}, related="hotelling_t2",
            scenario="前 30 件确认处于稳定生产阶段。换批后两项指标仍按同一单位记录，哪些工件需要优先复查？",
            settings="选择工作表前段，基准末行填 30，单点 α 填 0.01。保留后 20 行用于监控。",
            answer="上控制限约 11.671882，第 38、45、47、48 行超限。", rows=[38, 45, 47, 48],
            signal="联合距离超过历史基准上限", why="核对同一件的两列测量及换批记录。",
            mistake="把待测行也纳入历史估计。", question="改变第 45 行的测量值，历史上限会改变吗？",
            good="不会。前 30 行和单点 α 都未改变。", bad="会。所有测量都决定历史中心。",
            terms=[("固定基准", "只从前段估计的中心和协方差"), ("T²", "结合相关性计算的距离平方"), ("UCL", "单点上控制限")],
        )
    return dict(
        fill={"value": columns[1], "row_label": columns[0]}, related="imr",
        scenario="过程记录中既有持续均值改变，也有孤立尖峰。下一步应从哪一件开始核对换料记录？",
        settings="最短段长填 15，惩罚方式选自动估计，保持 60 条记录的采样顺序。",
        answer="第 40 行结束前一段，第 41 行起是新段。第 55 行尖峰没有单独成段。", rows=[41, 55],
        signal="均值变化的起始行", why="对比变动前后的均值及换料时间。",
        mistake="按测量值大小排序，再把分段当成时间变化。", question="单独一个尖峰能构成长为 15 的新段吗？",
        good="不能。每段至少 15 个点，尖峰仍可能影响附近均值。", bad="能。幅度大的点一定单独成段。",
        terms=[("新段首行", "变化后第一条记录"), ("最短段长", "每段允许的最少点数"), ("惩罚", "增加一个变点的代价")],
    )


def monitoring_tutorial(conn, mapping: dict) -> dict:
    key, dataset = mapping["command_id"], mapping["dataset_id"]
    entry = next(item for item in monitoring_entries() if item["id"] == key)
    columns = [row[0] for row in conn.execute(
        "SELECT name FROM dataset_columns WHERE dataset_id=? ORDER BY column_index", (dataset,))]
    e = _exercise(key == HISTORY, columns)
    quiz = dict(q=e["question"], good=e["good"], bad=e["bad"])
    return dict(
        command_id=key, title=entry["title"], category=entry["category"], menu_path=entry["menu_path"],
        implemented_status="implemented", dataset_id=dataset, used_for=entry["purpose"],
        not_for=entry["interpretation_limits"], scenario=e["scenario"],
        click_steps=[f"导入学习中心示例 demo_{dataset}。", f"打开 {entry['menu_path']} > {entry['title']}。",
                     "按列名分配角色，保留原行序。", e["settings"], "运行后在表格中核对原始行号。"],
        dialog_fill=e["fill"],
        output_guide=[dict(name="示例核对", meaning=e["answer"]), dict(name="判读", meaning=entry["output_interpretation"])],
        common_mistakes=[e["mistake"], "把编号作为测量列。", "把统计信号直接写成已确认的根因。"],
        related_ids=[e["related"]], research_sources=entry["reference_links"],
        glossary=[dict(term=term, plain=text, remember=text) for term, text in e["terms"]],
        dialog_fill_detail=[dict(role=k, column=v, why="保留原始观测行与列的对应关系。") for k, v in e["fill"].items()],
        buried_signals=[dict(row=i, signal="孤立尖峰" if i == 55 else e["signal"],
                             why="核对单件测量记录。" if i == 55 else e["why"]) for i in e["rows"]],
        prereq_quiz=[dict(q="分析前先核查什么？", good="行序、变量和单位。", bad="先删除可疑观测。")],
        self_explain=[dict(prompt="写下需要复核的原始行号和理由。", hint=e["why"])],
        fade_levels=[dict(level=i, student=s) for i, s in enumerate([e["settings"], "凭列名和参数重做。", "不看提示重做并核对原行。"])],
        retrieval_quiz=[quiz], misconceptions=[dict(wrong=quiz["bad"], correction=quiz["good"])],
        skill_mission="找出需要复核的观测并说明如何核实。" + e["why"],
    )
